# 低帧率：诊断开销已降低，桥接性能仍未解决

**2026-11-17：新版默认关闭逐命令 TRACE，用进程内 `memcpy` 读取命令字段。4096 draws 微基准耗时中位数从 391.046 ms 降至 273.954 ms，减少约 30%；但原版同测仅 2.875 ms，仍有约 95 倍差距。不是“游戏 FPS 提升 30%”，也不是性能优化已经完成。**

## 修改与默认值

| 环境变量 | 默认 | 用途 |
| --- | --- | --- |
| `D3DM_BRIDGE_TRACE` | `0` | 不再逐命令打印／`fflush`，也不生成 RAW／ABI 枚举；设 `1` 恢复完整诊断日志 |
| `D3DM_BRIDGE_SAFE_READ` | `0` | 进程内 `memcpy` 读取 packed 字段；设 `1` 恢复每次读取的 `mach_vm_read_overwrite` 检查 |
| `D3DM_BRIDGE_TIMING` | `0` | 设 `1` 输出每批 decode／replay 的 wall time；不开启时不读时钟 |

布局、尺寸、资源范围和未支持 opcode 的显式失败检查仍保留。直接读取不是内存安全沙箱；若布局或生命周期有错误，可能直接异常，排查时可恢复 checked reads。默认配置只改变诊断与 CPU 读取方式，**所有 GPU 屏障、原 shader／PSO getter、提交／residency／fence 和 allocator pin 均未修改**。

quiet 日志保留 `CONFIG`、首次 native command-buffer 类名、每 1024 批的进度和可用时的 shutdown summary。`FAIL` 始终输出。Wine 的 `_exit` 等结束方式可能跳过析构：没有最终 summary 不能证明全部提交已回收；需要逐批核对时显式启用 TRACE。

## 同 binary 的 2×2 对照

`performance-tests.h`：64×64、轻量 VS／PS、先绘制 32 次并完成 GPU 回读预热，再计时 4096 draws，最后等待 GPU 并验证全部 4096 像素。计时包含 CPU recording、桥接、GPU 完成与回读，不含首次 PSO 编译；不包含 presentation。

每组独立启动三次，轮换测试顺序。全部关闭 API／Shader Validation 和 Metal HUD；四个 bridge 组合都开启相同的批次计时，使用同一 helper／exe，不删除缓存。

| 后端／配置 | SAFE_READ | TRACE | wall_ms 中位数 | 最小–最大 ms | 转换日志字节中位数 |
| --- | --- | --- | --- | --- | --- |
| 默认原版后端 | — | — | 2.875 | 2.432–2.924 | 0 |
| bridge，旧诊断组合 | 1 | 1 | 391.046 | 378.823–429.212 | 733,157 |
| bridge，直接读取＋TRACE | 0 | 1 | 331.902 | 272.650–341.329 | 733,157 |
| bridge，检查读取＋quiet | 1 | 0 | 361.316 | 330.081–371.754 | 541 |
| bridge，新默认读取／日志组合 | 0 | 0 | 273.954 | 261.829–280.510 | 541 |

“旧诊断组合”指**新版同一 binary 的开关组合**，不是把已替换的旧 helper 当作本次实测。541 字节包含显式开启的 TIMING；真正默认还关闭 TIMING。本次 15 次运行均退出 0，GPU 像素检查通过；bridge 非校验运行均记录 `AGXG18GFamilyCommandBuffer_mtlnext`。

原始数据与全部日志路径：`performance-timed-20261117-results.json`。早一轮无分段计时的数据 `performance-20261117-results.json` 另存，其 helper hash 不同，不混入最终表格。

### 分段计时说明

fast／quiet 的测量批次（batch 2）中位数：

- legacy → MDE：`decodeWall_ms=141.384`。
- MDE → native Metal 4：`replayWall_ms=48.500`。
- 合计编码：`totalWall_ms=189.884`。

这是编码函数的 wall time，**不是 CPU 使用时间、compiler service 总时间或 GPU 执行时间**；并发批次相加也不是进程总耗时。总微基准时间与编码时间的差不能直接当作 GPU 时间。现有证据已表明桥接编码本身开销显著，但尚未取得可靠的逐函数 CPU／GPU 成本分解。

## 正确性回归

同一新版 helper，直接读取路径：

| 测试 | 默认 quiet＋API Validation | TRACE＋API Validation |
| --- | --- | --- |
| compute | 两次 256/256；3/3 提交回收 | 同左 |
| 图形四模块 | 14 项断言；16/16 | 同左 |
| 资源同步 | 388,096 次像素检查＋256 buffer 值；53/53 | 同左 |
| 深度／模板 clear | 7,056 像素；15/15 | 同左 |
| 上传 | 79,046 字节；12/12 | 同左 |
| 纹理复制 | 145 子资源、36,585 字节；9/9 | 同左 |
| HS／DS | 176 用例、2,469,300 次像素检查；178/178 | 同左 |
| 呈现／resize | 476 帧、484/484 | 481 帧、489/489 |

另做非校验 TRACE 的 HS／DS：176 用例通过，178/178 提交回收，实际 native mtlnext command buffer。**共 17 次运行全部退出 0**，16 次确认开启 API Validation，未见 Metal 校验错误。帧数只作功能回归，不用于性能比较。

默认 quiet 测试未设置 TRACE／SAFE_READ／TIMING，日志 `CONFIG trace=0 safeReads=0 timing=0` 确认真实默认路径；本次所有 quiet 运行均产生 shutdown summary，计数一致。TRACE 运行另逐批核对 BATCH／COMPLETE ID。

机器可读结果：`performance-regression-20261117-results.json`，其中列出每次命令及独立日志路径。

## 复现微基准

在 `d3d11-demo/` 中，以下命令使用时间戳避免覆盖旧证据：

```sh
STAMP="$(date +%Y%m%d-%H%M%S)-$$"
for SAFE in 1 0; do
  for TRACE in 1 0; do
    OUT="bridge/performance-$STAMP-safe$SAFE-trace$TRACE"
    MTL_DEBUG_LAYER=0 MTL_SHADER_VALIDATION=0 \
    MTL_HUD_ENABLED=0 MTL_HUD_LOG_ENABLED=0 \
    D3DM_BRIDGE_SAFE_READ="$SAFE" D3DM_BRIDGE_TRACE="$TRACE" \
    D3DM_BRIDGE_TIMING=1 D3DM_BRIDGE_TRANSLATE_LOG="$PWD/$OUT-translation.log" \
    sh bridge/run-performance.sh --output "$OUT" > "$OUT-console.log" 2>&1
  done
done
```

## 游戏复测

```sh
sh /Volumes/LexarSSD/Bottles/wined3dmetal/d3d11-demo/bridge/run-beastsaga.sh
```

该脚本固定使用低开销设置、关闭本次进程的 API／Shader Validation，不关闭现有 HUD；无自动退出时限，不设 demo 专用 compiler override。工作目录为游戏 exe 所在目录，日志使用 `beastsaga-fast-时间戳-PID-*`，不覆盖此前约 302 MB 的 `beastsaga-manual-translation.log`。脚本已做 shell 语法检查，**本轮未重新运行游戏**。

仍需相同存档／视角／画质／分辨率的原版与新版 FPS、帧时间对照。当前不能从微基准推断真实游戏提升。下一步应剖析重复状态／中间命令记录和屏障成本；精确同步改动必须另做 GPU 正确性验证，不能直接删除全阶段屏障。

## 产物

helper：`libinspect.dylib`，编译仍为 `-O1 -g -Wall -Wextra -Werror`，签名后原子替换，仅供后续实验进程加载。

SHA-256：`a881c3453740d8af4d1bc9d128cdfda98003811e80b435dd413c010ab112bdd6`。
CrossOver 共用原框架未改，SHA-256：`a64950e8324cec32c9a442daa1fafd03823bd199fdd84fee5c73679b5fe86660`。
