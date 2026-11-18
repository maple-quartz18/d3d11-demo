# BeastSaga 游戏兼容性验证

**2026-11-17：opcode 25 适配后完成 45 秒观察；加入基础 HS／DS 后又完成 25 秒普通路径回归。两轮均开启 API Validation，无未适配 opcode 或 Metal 校验错误，到时主动结束。尚未完成游戏内细分／画面／交互／全部场景验证，不能宣称完全兼容。**

后续加入基础 HS／DS 支持后，又用新版 helper 做了 25 秒 API Validation 回归，无 opcode／Metal 错误；该游戏测试未触发曲面细分，不作为游戏内 HS／DS 验证。版本与日志见下方补充。

**性能状态：用户手动运行反馈低 FPS，诊断日志约 302 MB，游戏已退出，未取得同场景 FPS 对照。** 后续 fast／quiet helper 已编译并通过独立回归，但本轮没有重新运行游戏，不能声称已解决。微基准及低开销启动命令见 [performance.md](performance.md)。

## 测试对象（45 秒同步测试）

新版 helper 另见下方“HS／DS 适配后的普通路径回归”。

- 游戏：`/Volumes/LexarSSD/Bottles/WINE11/drive_c/Beast Saga/Beast Saga/BeastSaga.exe`
- 游戏 exe SHA-256：`a9ae5a0f42333610713a7488357324c84d256aad3901477eeb9323490c95cc01`
- 引擎：Unity `2021.3.1f1 (3b70a0754835)`。
- CrossOver Preview，bottle `WINE11`，工作目录为游戏 exe 所在目录。
- 启动参数：`-force-d3d11 -logFile Z:\Volumes\LexarSSD\Bottles\wined3dmetal\d3d11-demo\bridge\beastsaga-synchronization-player.log`
- 实验框架：`d3d11-demo/experimental-bridge/D3DMetal.framework/Versions/A/D3DMetal`。
- helper SHA-256：`ec4552a6ce369c584620a8db1a5f365cba51ffd81e771f4c7e8607099ee558e4`。
- 进程环境：`D3DMETAL_FRAMEWORK_PATH` 指向上述实验二进制，`D3DM_BRIDGE_EXECUTE=1`、`D3DM_MTL4=1`，`D3DM_BRIDGE_TRANSLATE_LOG` 指向独立游戏测试日志；最新运行另启用 `MTL_DEBUG_LAYER=1`。

## 实测结果（opcode 25 阶段，45 秒）

| 项目 | 结果 |
| --- | --- |
| 实验 hook | 已安装，PID `14481`，slide `0x217DF7000` |
| 图形设备 | Direct3D 11.0，feature level 11.1 |
| Unity 报告 | NVIDIA GeForce RTX 5060，16384 MB |
| 资源上传 | opcode 135：RGBA8 3D `1×1×1`、A8 3D `4×4×16` 已转换 |
| 子资源复制 | 启动批次的 7 次 opcode 17 区域／slice 复制已转换，包含目标层 0–5 |
| Metal 4 编码 | 最新运行记录 13,561 次 MPL 编码成功；缓冲区为 `MTL4DebugCommandBuffer`。此前非校验运行记录原生 `AGXG18GFamilyCommandBuffer_mtlnext` |
| 深度／模板清除 | `CLEAR9 format=260 planes=6 slices=0+1 size=1600x900 depth=0 stencil=0 rects=0` |
| 图形模块 | 带 color+depth+stencil 的 1600×900 附件持续绘制；记录 98,581 次 draw |
| opcode 25 | 4,454 次 transition 已转换为保守 MPL 全阶段屏障 |
| bridge 失败 | 无 FAIL／未适配 opcode |
| API Validation | 日志确认启用，观察期内无 Metal API 校验错误 |
| 结束方式 | 45 秒观察时限后由测试主动终止，不是游戏正常退出，也不是 watchdog／opcode 失败 |
| 游戏画面 | 已编码实际 draw，但未做游戏像素回读或菜单／场景正确性验证 |

opcode 135 的 88 字节命令已适配，复用原 recorder 的暂存 Metal buffer。Unity 使用的 A8 格式原先不在白名单内，现已补入并在独立 2D／3D 上传回读中验证。

独立上传测试的 11 组、79,046 字节全部匹配，Metal API Validation 通过。游戏本轮不是像素回读测试，日志中的 Metal 4 编码成功不能泛化成画面正确。

Unity 记录视频解码设备 multithread protection 查询失败（`0x80004002`）并使用软件视频解码；还记录 `ArgumentNullException: Collection cannot be null`、`DontDestroyOnLoad` 和日期解析消息，随后仍有“初始化框架完成”及持续编码。未做原版游戏对照，不能确定这些消息的来源或影响，更不能把“Metal 无错误”写成“所有游戏逻辑无异常”。

## 后续适配入口

渲染目标／深度状态／顶点与索引／直接绘制及保守 transition 同步均已验证。同步独立测试触发 179 次真实 opcode 25，388,096 次像素检查及 256 个 buffer 值通过，见 `synchronization.md`。没有跳过命令或回退 Metal 3。

下一步应验证菜单／实际场景与交互、对照原版游戏日志，再根据真实覆盖扩展 buffer↔texture、MSAA／resolve、间接命令、查询及精确同步优化。本轮无新的 opcode 停点，不凭猜测继续修改游戏。

当前结果不说明游戏在原版 D3DMetal 上是否兼容；本轮未做游戏原版对照运行。

## HS／DS 适配后的普通路径回归

- helper SHA-256：`b33663ac526a38da242e17f9fe825f80da544bcac97a8ac31858de935fec6394`。
- 同一游戏、工作目录和 `-force-d3d11` 参数，日志路径前缀改为 `beastsaga-tessellation-regression-`；未给游戏设置测试专用的 d3dcompiler_43 override。
- API Validation 确认启用，观察 25 秒后主动终止，进程已退出。
- 记录 5,681 次 MPL 编码成功、93,952 次普通 draw，未出现 bridge FAIL／Metal 校验错误。
- tessellation draw 为 0；独立曲面细分测试的 176 个用例通过不等于此游戏已验证 HS／DS 场景，也不等于所有游戏兼容。详见 `tessellation.md`。

## 当前正常启动

```sh
sh /Volumes/LexarSSD/Bottles/wined3dmetal/d3d11-demo/bridge/run-beastsaga.sh
```

固定 TRACE／SAFE_READ／TIMING 为 0，关闭本次进程的 API／Shader Validation，不改变 bottle 设置／共用框架，不设自动退出时限。日志用 `beastsaga-fast-时间戳-PID-*`，保留旧手动运行证据。该脚本仅检查语法，当前新版的真实游戏 FPS 仍待同场景复测。

## 证据

- `beastsaga-synchronization-console.log`：45 秒同步测试的实验 hook 和 API Validation 启用信息。
- `beastsaga-synchronization-player.log`：Unity 初始化及托管异常／日期解析消息。
- `beastsaga-synchronization-translation.log`：transition、draw 及 MPL 编码证据。记录 13,558 次提交完成；主动终止时仍有 3 个批次待完成，不能声称游戏所有提交均已回收。这些计数不是帧数／FPS。
- `beastsaga-tessellation-regression-{console,player,translation}.log`：新版 helper 的普通路径回归，不是游戏曲面细分证明。
- `beastsaga-graphics-batch-*.log` 保留此前 opcode 25 停点。
- `beastsaga-depth-clear-*.log` 保留此前 opcode 6 停点。
- `beastsaga-upload-*.log` 保留此前 opcode 9 停点。
- 较早的 `beastsaga-console.log`、`beastsaga-player.log`、`beastsaga-translation.log` 保留首次 opcode 135 停点，不是当前支持范围。

测试后未发现 `BeastSaga.exe` 残留进程。安装目录原框架 SHA-256 再次核对为：
`a64950e8324cec32c9a442daa1fafd03823bd199fdd84fee5c73679b5fe86660`。
