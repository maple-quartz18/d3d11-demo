# `D3DM_MTL4` 开关前后：D3D11 实验桥与原生 D3D12 路径对照

**结论先行：`D3DM_MTL4=1` 不是通用的“D3D11 切到 Metal 4”开关。**

在未修改的 D3DMetal 4.0b3 中，D3D11 设备 API 值为 `1`，D3D12 为 `2`。开关为 `0` 时 MTL4/MPL 关闭；开关为 `1` 时，设备构造还要求 API 值为 `2` 才开启 MPL。故原版 D3D11 下单独把环境变量从 `0` 改成 `1`，不会改走 Metal 4 D3D11 命令路径。

当前可工作的 **D3D11→MPL/Metal 4 实验路径**另含 API gate 实验副本和 replay hook：hook 保留 D3D11 recorder 的旧命令链，将有限子集转成 MDE/MPL commands，再交给原 Metal 4 command buffer／队列。这不是单靠 `D3DM_MTL4` 完成的切换，也不是通用游戏后端。

## 模式矩阵

| 原版框架／额外实验 | API | `D3DM_MTL4` | 实际含义／证据 |
|---|---:|---:|---|
| 未修改 CrossOver 共用框架 | D3D11=`1` | `0` | 构造函数关闭 `isMPLEnabled`；D3D11 使用原旧命令编码路径。 |
| 未修改 CrossOver 共用框架 | D3D11=`1` | `1` | 开关为真仍受 API gate 限制：`isMPLEnabled = (API == 2)`，所以仍是原 D3D11 路径；环境变量被读取不等于 Metal 4 生效。|
| 未修改 CrossOver 共用框架 | D3D12=`2` | `0` | MPL／MTL4 分支关闭，走旧 Metal 编码路径。|
| 未修改 CrossOver 共用框架 | D3D12=`2` | `1` | 满足 API gate 时启用 MPL/Metal 4 command submission（还受系统版本／设备条件影响）。本次没有做同一 DX12 workload 的 `0/1` 对照，表内是静态控制流结论，不是该游戏运行结果。|
| 早期 `experimental/` API-gate-only 副本 | D3D11=`1` | `1` | 只放开 API gate；设备创建成功，但原 D3D11 旧 command-list 与 MPL replay ABI 不兼容，首次交换链之前的 compute 卡住，watchdog 退出 `124`。不是可用后端。|
| `experimental-bridge/`＋demo 专用环境 | D3D11=`1` | `1` | gate copy＋hook 在 `0x170768` 拦截旧 list，解码后生成有限 MDE/MPL 命令，replayer 编入原 `MTL4CommandBuffer`，最后交原队列。支持子集有 GPU 回读和原有功能回归；不支持的 opcode 明确失败。|

最后一行测试脚本显式设 `D3DMETAL_FRAMEWORK_PATH`、`D3DM_BRIDGE_EXECUTE=1`、`D3DM_MTL4=1`；`inspect.c` 只在实验副本安装 hook。最终 helper 并不修改 CrossOver 共用框架。

## 代码／调用链依据

### 未修改框架的 gate

原框架 SHA-256：`a64950e8324cec32c9a442daa1fafd03823bd199fdd84fee5c73679b5fe86660`。

- `MTL4OptionEnabled` `0x60D4B`：静态检查系统版本、persistent defaults 和 `getenv("D3DM_MTL4")`；若变量存在则覆盖配置值。
- `D3DMDevice` 构造函数 `0x5DB1C`：API 参数保存至 `+0x58`；已核实 D3D11 构造点传 `1`，D3D12 传 `2`。
- 紧接着的 MTL4 gate（约 `0x5F666`）：环境开关关时清除 MTL4 字段；开时将 `isMPLEnabled` 赋为 `API == 2`。MTL4 present 及 compiler 选择另有字段／条件，不能与 `D3DM_MTL4` 混为一个开关。
- D3D11 command-list 构造 `0x1B245E` 内部直接建旧 `D3DMCommandListMTL`；没有只因开关变为真就创建兼容 MPL list 的分支。

这些事实来自原工程第 7 节静态反汇编记录；本次 REA 重新反编译确认 `0x5DB1C`／`0x60D4B`，但没有在原版上逐环境变量运行 D3D11/D3D12 对照。

### 早期 gate-only 失败与桥接版

- API-gate-only manifest：`experimental/manifest.json`，由 `787acf7965b678a606575265ea6307009292841ff0a2ff538b2851361b61298d` 副本改 3 个 gate 字节产生。
- 测试 `experimental-split.log` 停在 `BEGIN compute before swapchain`；记录的 exit `124` 是 watchdog。设备创建成功不等于命令编码成功。
- `bridge/build-inspect.py` 从 gate-only 副本创建独立 `experimental-bridge/`，添加 helper dylib load command；demo 运行脚本仅对本次进程选该路径。
- 最终 helper SHA-256：`a881c3453740d8af4d1bc9d128cdfda98003811e80b435dd413c010ab112bdd6`。非校验细分 bridge log 确认 hook 已装、pixel tests 通过；translation log 实际记录 `AGXG18GFamilyCommandBuffer_mtlnext`。默认／TRACE/API Validation 回归结果见 `performance.md`。
- 记录的原 CrossOver 安装框架始终未被替换。实验 hook 支持的 D3D11 子集见 `command-table.md`／`README.md`，不能外推为完整 D3D11 或游戏通用支持。

## 运行证据的边界

现存普通 baseline 和 bridge demo 日志均打印 `D3DM_MTL4=1`，但 demo 程序明确警告这只是环境值、不是 backend 证明。原版 D3D11 路径的 Metal 3/Metal 4 区别依赖静态 gate；bridge 的真实 MTL4 command-buffer 证据则来自 hook translation 类名和实际 GPU readback。两种证据不可互换。

**本次是已存在源码、REA 证据和历史日志的比较，没有启动游戏、切改环境变量、改框架、重跑性能或正确性测试，也没有证明 DX12 游戏下切 `0/1` 的表现。** Windows/D3D API 仍是 D3D12；变化是 D3DMetal 后端选旧 Metal 编码还是 MTL4/MPL 路径，不会把 D3D12 API “改成 D3D11”。

## 复现参考（均会启动进程，本次未运行）

```sh
# 原版 D3D11 demo；注意即使 MTL4=1，原版 D3D11 gate 仍不启用 MPL
D3DM_MTL4=0 ./run.sh --seconds 4 --output bridge/native-d3d11-mtl4-off
D3DM_MTL4=1 ./run.sh --seconds 4 --output bridge/native-d3d11-mtl4-on

# 实际 D3D11 实验 bridge：不是只换变量，还加载 gate-copy+hook
D3DM_MTL4=1 sh bridge/run-graphics.sh --output bridge/bridge-d3d11-mtl4
```

如需对实际 DX12 游戏验证 `D3DM_MTL4=0/1`，必须用相同游戏／场景／进程参数分别启动，核对加载的 framework、实际 command-buffer/encoder 路径和输出；不要从该 D3D11 demo 推断 DX12 的帧数或所有 180 个 opcode 均执行。
