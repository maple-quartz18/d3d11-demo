# 独立 D3D11 测试 Demo

> **D3D11→Metal 4 实验桥已于 2026-11-18 封存暂停。** 目录内证据和产物保留，默认不再运行实验桥。详见 [bridge/ARCHIVED.md](bridge/ARCHIVED.md)。

用途：为 D3DMetal 原版／实验版提供可重复的功能测试。纯 Win32 + D3D11，不需要游戏或素材包。

**最新状态：普通图形、资源同步和基础 HS／DS 曲面细分已适配并通过回读。** 默认完整 demo 回归 476 帧成功。范围及证据见 [bridge/graphics-batch.md](bridge/graphics-batch.md)、[bridge/synchronization.md](bridge/synchronization.md)、[bridge/tessellation.md](bridge/tessellation.md)，完整清单见 [bridge/command-table.md](bridge/command-table.md)。

新版默认 fast／quiet 已通过 17 轮回归：默认呈现 476 帧／484 次提交回收，TRACE 为 481 帧／489 次。**只是降低诊断开销，尚未解决游戏性能差距。** 量化对照、诊断开关与游戏启动脚本见 [bridge/performance.md](bridge/performance.md)。

`D3DM_MTL4=0/1` 与 D3D11 实验桥的区别：原版 D3DMetal 的 MTL4 gate 只让 API=2 的 D3D12 启用 MPL；D3D11 API=1 不会因单独设 `D3DM_MTL4=1` 自动切换。当前实验桥另外加载 gate 副本和旧命令 hook／MDE 转译。对照矩阵及证据见 [bridge/d3dm-mtl4-switch-analysis-20261118.md](bridge/d3dm-mtl4-switch-analysis-20261118.md)。

`--graphics-batch-only` 包含真实 VB、16/32-bit IB、MRT、深度／模板、实例化、混合和数组／mip RTV。运行 `MTL_DEBUG_LAYER=1 sh bridge/run-graphics-batch.sh`；原版对照使用同一参数启动 `./run.sh`。

`--tessellation-only` 包含 HS／DS 三角形／四边形、四种分区、索引／非索引、实例化和多线程组 patch 批次：176 个用例、2,469,300 次像素检查通过。运行 `MTL_DEBUG_LAYER=1 sh bridge/run-tessellation.sh`，使用 bottle 已有 native SM5 compiler，不替换共享 DLL。GS 组合、isoline 等未覆盖，详见其说明。

`--texture-copy-only`：8 组子资源／区域复制测试，145 个子资源逐字节回读通过。实验适配路径使用 `MTL_DEBUG_LAYER=1 sh bridge/run-texture-copy.sh`；原版对照使用 `./run.sh --seconds 4 --texture-copy-only --output bridge/texture-copy-baseline`。

`--upload-only` 验证 opcode 135：11 组、79,046 字节回读全部正确，含 A8 3D、带 pitch 的区域上传及 buffer 更新。运行 `MTL_DEBUG_LAYER=1 sh bridge/run-upload.sh`。

`--depth-clear-only` 验证 opcode 9：D16／D32／D32S8／D24S8 的 7,056 像素检查全部通过。运行 `MTL_DEBUG_LAYER=1 sh bridge/run-depth-clear.sh`。

`--synchronization-only` 验证真实 D3D11 hazard tracker 触发的 opcode 25：388,096 次像素检查和 256 个 buffer 值通过。运行 `MTL_DEBUG_LAYER=1 sh bridge/run-synchronization.sh`。BeastSaga 已开启 API Validation 运行 45 秒，无未适配 opcode／Metal 校验错误，到时主动结束；未完成全部场景验证。

`--performance-only`：预热后计时 4096 次 64×64 绘制并等待／验证 GPU 回读。运行 `sh bridge/run-performance.sh`；它是命令桥微基准，不是游戏 FPS，也不用于比较冷 PSO 编译。

## 启动

```sh
cd /Volumes/LexarSSD/Bottles/wined3dmetal/d3d11-demo
./run.sh
```

显示旋转的青色／橙色棋盘格三角形。可调整窗口大小、最小化和恢复，按 Esc 或关闭窗口退出。

自动测试：

```sh
./run.sh --seconds 8 --test-resize --output test
```

- 8 秒后退出；第 2 秒自动将客户区从 960×600 改为 800×500。
- 输出 `test.log`、`test.bmp` 和 `test-resized.bmp`；同名文件会覆盖。
- 成功退出码 0，失败退出码 1；参数错误为 2。
- 不加 `--seconds` 则一直运行。
- `run.sh` 使用当前 CrossOver Preview 的 WINE11。程序本身独立，但这里的运行环境仍是现有 bottle，并非隔离的实验框架。

## 测什么

| 项目 | 检查 |
| --- | --- |
| D3D11 设备与 DXGI | 硬件设备，功能级别 11.1 或 11.0；记录显卡名称、报告显存 |
| 着色器 | 用 `D3DCompile` 编译内嵌 VS / PS / CS，Shader Model 5 |
| 计算 | 4×64 线程向结构化 UAV 写入结果，复制到 staging buffer，CPU 校验全部 256 项；绘制前后各跑一次 |
| 渲染 | 清屏、三角形、常量缓冲区、64×64 棋盘格纹理及点采样 |
| GPU 回读 | 检查青色、橙色和背景像素均存在，保存 BMP |
| 窗口 | `ResizeBuffers` 后重建 RTV，再次验证像素 |
| 呈现 | 循环 `Present`，退出前检查设备丢失状态 |

默认三角形模式不是性能基准，也不覆盖复杂路径；额外测试覆盖了部分深度／模板、索引／实例化、同步和 HS／DS。只有独立 `--performance-only` 做上述有限微基准，仍不是完整 D3D11 一致性测试。MSAA、间接绘制、GS 组合和完整延迟上下文等仍未覆盖。

## 已完成的基线

2026-11-17，未修改的 D3DMetal 4.0b3：

- 框架 SHA-256：`a64950e8324cec32c9a442daa1fafd03823bd199fdd84fee5c73679b5fe86660`。
- `FeatureLevel=11.1`，`NVIDIA GeForce RTX 5060`，报告显存 16384 MiB。
- 计算两次均 256/256 正确，首次绘制与缩放后回读均通过。
- 8 秒测试提交 957 帧，`RESULT=PASS`，正常退出。
- 结果文件：`baseline.log`、`baseline.bmp`、`baseline-resized.bmp`；预览 `baseline.png`。
- `D3DM_MTL4=1` 能读到，但原版 D3DMetal 仍有 D3D12 专用后端判断。因此这次通过不代表 D3D11 已走 Metal 4。
- `CX_ACTIVE_GRAPHICS_BACKEND` 在该 Win32 环境查询中为空；不能据此否定 Unix 侧设置，后端需结合实际加载模块判断。

## 编译

```sh
./build.sh
```

需要 `x86_64-w64-mingw32-g++`。C++ 运行库静态链接，图形部分使用系统提供的 D3D11、DXGI、D3DCompiler DLL。

后续实验版必须用不同输出前缀，先比功能正确性，再另外确认 Metal 4 队列和命令缓冲区确实被使用；仅见到 Metal 4 对象、环境变量或更高 FPS 不算完成验证。

## 早期实验：仅放开 API 门槛，失败

`make-experimental.py` 将原框架复制到 `experimental/D3DMetal.framework`，仅放开设备构造时的 API 门槛，并 ad-hoc 签名。没有修改 CrossOver 安装目录。

`run-experimental.sh` 通过 CrossOver 的 `D3DMETAL_FRAMEWORK_PATH` 进程环境变量加载实验副本；`lsof` 已确认生效。该变量接收框架二进制文件的路径，不是目录。

```sh
./run-experimental.sh --seconds 4 --test-resize --output experimental-split
```

结果：D3D11 设备创建成功，交换链创建前的计算测试卡住，自动测试的 watchdog 以退出码 124 结束进程。原版相同测试为 `RESULT=PASS`。

当前 demo 已把设备创建、计算测试、交换链创建拆开记录。自动运行模式设有 `--seconds + 40` 秒的超时保护；手动常驻模式不设超时。因此不要用无超时方式运行这份失败的实验框架。

证据：

- `experimental-split.log` / `baseline-split.log`：拆分后的阶段对照。
- `experimental-modules-7624.txt`：确认实际加载实验框架。
- `experimental-sample-7624.txt`：编码线程位于 MPL 路径的调用点，随后出现信号异常处理；其他线程等待命令提交。
- `experimental/manifest.json`：原版与实验版哈希、三个改动字节和失败状态。

该失败副本仍与后续通过的 `experimental-bridge/` 分开保存。后续命令列表适配及结果见 [bridge/README.md](bridge/README.md)；通过 demo 不代表已支持所有 D3D11 功能或实际游戏。
