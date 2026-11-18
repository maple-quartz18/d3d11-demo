# D3DMetal 4.0b3：运行路径与 D3D11 → Metal 4 适配

2026-11-17。第 1–7 节为最初只读调查；第 8 节为独立 demo 基线；第 9 节是仅放开 API 门槛的失败实验；第 10 节为已通过 demo 的命令适配原型。当前《原神》仍使用安装目录的原框架。

**最新结论：普通图形、保守同步及基础 HS／DS 曲面细分均已适配并通过回读。细分测试 176 个用例、2,469,300 次像素检查通过；GS 组合等仍未完成。BeastSaga 有限时长普通路径回归无 opcode／Metal 错误，但未触发曲面细分，不能泛化成游戏细分场景兼容。**

**性能补充：fast／quiet 降低诊断成本，微基准耗时减少约 30%，但仍显著慢于原版，不能称为已完成的性能优化。** 新版 17 轮独立回归通过；真实游戏 FPS 尚待同场景复测，详见第 19 节。

## 1. 当前版本和路径

```text
/Applications/CrossOver Preview.app/Contents/SharedSupport/CrossOver/lib/apple_gptk/external/D3DMetal.framework/Versions/A/D3DMetal
```

| 项目 | 结果 |
| --- | --- |
| Info.plist / version.plist | `4.0b3` |
| 项目 / 源版本 | `D3DRendererMetal` / `33039000000000` |
| 架构 | x86_64 Mach-O 动态库，7,973,168 字节 |
| SHA-256 | `a64950e8324cec32c9a442daa1fafd03823bd199fdd84fee5c73679b5fe86660` |
| 最低系统版本（元数据） | macOS 14.0；不表示所有功能在 14.0 都可用 |
| 确认方式 | `lsof` 核对进程映射，`plutil` 读版本，`file` / `shasum` 核对文件 |

《原神》加载的是 `apple_gptk` 这套库；不是仅凭 bottle 的后端设置推断。框架内保留了大量函数符号，可以直接定位 DXGI 实现。

## 2. 《原神》的实际渲染路径

```text
YuanShen.exe
  → CrossOver apple_gptk 的 d3d11.dll / dxgi.dll
  → D3DMetal.framework
  → macOS Metal / Apple M6
```

- 游戏日志：`Direct3D 11.0 [level 11.1]`、`NVIDIA GeForce RTX 5060`、`VRAM: 16384 MB`。
- 进程映射确认 `d3d11.dll`、`dxgi.dll`、D3DMetal，以及 `libdxilconv.dylib`、`libdxccontainer.dylib`、`libmetalirconverter.dylib` 已加载。
- 框架链接 Metal、MetalKit、MetalFX 等；这些依赖存在不等于每个功能都在当前游戏中启用。
- 框架本身是 x86_64；进程映射中有 D3DMetal 的 Rosetta AOT 文件。着色器交给 GPU 执行，不能把 CPU 转译与 GPU 着色器执行混为一谈。
- 当前 HUD 标识 `D3D11`、`Game Porting Toolkit 4.0b3`。虽然 bottle 配置 `D3DM_MTL4=1`，本次没有证明 D3D11 的命令提交路径启用了 Metal 4；不能照搬《巫师 3》的 `D3D12 (Metal 4)` 结论。
- BeyondEditor 的 WPF 界面另走 Wine 的 D3D9/wined3d，已用 WPF 软件渲染解决，与这里的游戏 D3D11 路径分开。

## 3. 16 GiB 显存从哪里来

### 实测

| 查询 | 结果 |
| --- | --- |
| macOS `hw.memsize` | 17,179,869,184 字节（16 GiB） |
| 原生 Metal：`hasUnifiedMemory` | true |
| 原生 Metal：`recommendedMaxWorkingSetSize` | 17,179,869,184 字节 |
| 同 bottle DXGI：`DedicatedVideoMemory` | 16 GiB |
| 同 bottle DXGI：`DedicatedSystemMemory` | 0 |
| 同 bottle DXGI：`SharedSystemMemory` | 16 GiB |
| DXGI LOCAL / NON_LOCAL `Budget` | 都是 16 GiB |
| 《原神》自己的日志 | `VRAM: 16384 MB` |

### 二进制依据

地址均为当前 Mach-O 的未加 ASLR 地址，不是 Windows exe 偏移。

- `DXGIAdapter` 构造函数 `0x1690F6`：
  - 专用显存默认填 Metal 设备的 `recommendedMaxWorkingSetSize`（`0x169769` 起的分支）。
  - 专用系统内存默认填 0。
  - 共享系统内存同样默认填 `recommendedMaxWorkingSetSize`（`0x16979A` 起）。
- `GetDesc1`（`0x16773E`）把构造时存下的描述复制给调用者。
- `QueryVideoMemoryInfo`（`0x1678AE`）：
  - 仅接受 node 0 和 LOCAL / NON_LOCAL 两类。
  - `Budget` 取描述中的专用或共享显存值。
  - 两类的 `CurrentUsage` 都调用 Metal 设备的 `currentAllocatedSize`。
  - `AvailableForReservation` 填预算的一半，`CurrentReservation` 取内部记录。

**结论：这些不是两块独立的 16 GiB，也不是查询当下系统剩余可用内存。** LOCAL 和 NON_LOCAL 的占用在这个实现里也不能相加。

独立 DXGI 查询工具的 `CurrentUsage` 约 1 MiB，属于探测进程，不是《原神》。同期《原神》菜单 HUD 显示 Metal 约 1.26GB、App 约 6.82GB、约 60 FPS；这只是该画面的瞬时读数，不是游戏性能基准。

## 4. 显卡描述覆盖文件

发现框架会读取：

```text
$WINEPREFIX/gpuinfo
# WINEPREFIX 未设置时：
$HOME/.wine/gpuinfo
```

`get_gpuinfo_path` 位于 `0x169874`。构造函数用 Foundation 读取并解析文件，支持键包括 `DedicatedVideoMemory`、`DedicatedSystemMemory`、`SharedSystemMemory`。

本机 `WINE11/gpuinfo` 和 `~/.wine/gpuinfo` 均未找到。没有创建覆盖文件，也没有验证文件的完整格式和覆盖测试；当前 16 GiB 已能由原生 Metal 查询解释。

## 5. 已核对的参数

| 参数 | 当前配置 / 代码依据 |
| --- | --- |
| `CX_GRAPHICS_BACKEND=d3dmetal` | CrossOver 的后端选择设置，当前进程映射也确认是 D3DMetal |
| `D3DM_VENDOR_ID=4318`、`D3DM_DEVICE_ID=11525`、`D3DM_DEVICE_DESCRIPTION` | 当前游戏报告 NVIDIA / RTX 5060，与配置一致 |
| `D3DM_MTL4=1` | `MTL4OptionEnabled` 初始化代码 `0x60D4B` 含系统版本门槛、配置读取及环境变量覆盖；配置开不等于所有 API 路径都用 Metal 4 |
| `D3DM_MAX_FPS=120` | 环境变量读取位于 `0x12B6AA`，缺省返回 0；属于呈现路径中的限帧设置，不会解除游戏自己的 60 帧限制 |
| `D3DM_ENABLE_METALFX=1` | 读取位于 `nvngxDLLLocation` 初始化路径（`0x169D53`）；开关存在、NGX 加载不等于游戏已经调用 DLSS 或帧生成 |
| `MTL_HUD_ENABLED=1` | 当前游戏 HUD 正在显示 |
| `D3DM_SUPPORT_DXR=1` | bottle 已配置；不能据此宣称当前 D3D11 游戏启用了光追 |

另找到以下参数字符串，未逐项验证行为、默认值或性能收益：

```text
D3DM_BOUNDS_CHECK
D3DM_DXIL_PROCESS_DEBUG_INFORMATION
D3DM_EXE_OVERRIDE
D3DM_FLUSH_POS_INF_TO_NAN
D3DM_FORCE_RTZ_TEXWRITE
D3DM_IGNORE_D3D11_RENDER_BARRIERS
D3DM_LOD_BIAS
D3DM_MIN_LOD_CLAMP
D3DM_NOT_IMPLEMENTED
D3DM_NO_WINDOW
D3DM_NVNGX_PATH
D3DM_POSITION_INVARIANCE
D3DM_SAMPLE_NAN_TO_ZERO
D3DM_SHOW_HUD_STATS
```

其中 `D3DM_IGNORE_D3D11_RENDER_BARRIERS` 的环境读取已定位到 `0x600D0`，影响内部 `D3D11RenderToRenderUAVBarriersIgnored` 标志；本次没有修改。不能把这类兼容性开关当作已经验证的通用提速方案。

## 6. 当前结论

- 《原神》用 D3DMetal 4.0b3 的 D3D11 路径，报告 16 GiB 显存。
- 容量来自 Metal 推荐工作集大小；NVIDIA 型号伪装不代表有真实 NVIDIA 显存、驱动或硬件特性。
- 没有证据需要把显存数字改大。改报告值不会增加物理内存。
- 当前尚未测定：游戏场景中的显存峰值、长时间内存压力、D3D11 的 Metal 4 提交路径及各调优参数的收益。

## 7. `D3DM_MTL4` 能否强制 D3D11 使用 Metal 4

**当前 4.0b3 不能仅靠 `D3DM_MTL4=1` 开启 D3D11 的 Metal 4 后端。存在明确的 API 类型限制，而且 D3D11 命令列表仍固定使用旧路径。**

以下为静态反汇编证据，未打补丁，未给运行中的《原神》注入或修改内存。

### 7.1 环境开关之后还有 D3D12 专用判断

`D3DMDevice` 构造函数 `0x5DB1C`：

- `0x5DB9B`：把 API 参数 `r8d` 存入对象 `+0x58`。
- D3D11 构造函数在 `0x1C43C5`、`0x1C4CBA` 传入 **1**。
- D3D12 构造函数在 `0x7C679`、`0x7D634` 传入 **2**。
- `0x5F666` 检查 `MTL4OptionEnabled`。
- `0x5F673` 随后要求 `[device+0x58] == 2`；只有 D3D12 才满足。

关键逻辑：

```text
MTL4OptionEnabled 为假：
    isMPLEnabled = false
    presentOnMetal4 = false
    useMTL4Compiler = false

MTL4OptionEnabled 为真：
    isMPLEnabled = (API == 2)
    API != 2 时，同样清除呈现/编译器开关
    API == 2 时，继续创建 MPL context 和相关资源
```

对应字段与函数：

| 字段 | 含义 / 证据 |
| --- | --- |
| `+0xC4A` | `isMPLEnabled()`（`0x612E4`） |
| `+0xC48` | `presentOnMetal4()`（`0x63F44`） |
| `+0xC49` | `useMTL4Compiler()`（`0x63F4C`），所读构造路径明确写 0 |

所以环境开关未失效，而是 D3D11 在下一道判断被排除；“使用 Metal 4 提交”与“使用 Metal 4 编译器”也是独立条件。

### 7.2 只去掉 API 判断还不够

- `D3D11DeviceContext::GetNextCommandList`（`0xD0DBC`）创建 `D3D11CommandList`。
- `D3D11CommandList` 构造函数 `0x1B245E` 在 `0x1B251E` **直接调用 `D3DMCommandListMTL` 构造函数**（`0x5C6C0`），没有按开关选择 `D3DMCommandListMPL`。
- RTTI/虚表也确认 `D3D11CommandList` 内嵌 `D3DMCommandListMTL` 基类。
- 框架另有 `D3DMCommandListMPL`（构造函数 `0x5D83A`）和 `D3D12GraphicsCommandListMTL4`。不能只把构造调用的地址换掉：两种对象的布局、编码接口和生命周期需要匹配。
- D3D11 的 `ExecuteCommandList`（`0xD03C0`）确实进入共用的 `D3DMCommandQueue`；队列的 `DoExecute`（`0x16C210`）也有 Metal 4 提交分支。但这不证明 D3D11 生成的旧式命令列表可以送进该分支。

`[INFERENCE]` 强行修改 API 判断可能造成设备/呈现路径和 D3D11 命令编码不匹配。没有实测，不能宣称一定崩溃，也不能把“创建了 Metal 4 对象”当作成功完成 D3D11 转译。

### 7.3 强制实验需要验证什么

1. 在独立测试环境用最小 D3D11 程序验证，不直接替换当前所有游戏共用的框架。
2. 对照原版与放开 API 判断的实验版，验证设备创建、清屏、三角形、纹理采样、计算及呈现。
3. 必须确认实际命令进入 `MTL4CommandQueue` / `MTL4CommandBuffer`，而不是只创建了相关对象或改变 HUD 文案。
4. 若命令仍走 `D3DMCommandListMTL`，需要移植 D3D11 命令编码；这已超出环境变量或单点补丁。
5. 功能正确后再测性能，不能假设 Metal 4 必然更快。

本轮结论：找到了限制位置和后续结构障碍，尚没有经过验证的“D3D11 强制 Metal 4”补丁。

## 8. 独立 D3D11 Demo 基线

已创建 `d3d11-demo/`：源码 `main.cpp`、编译脚本、启动脚本和 `d3d11-demo.exe`。具体用法见其中 `README.md`。

2026-11-17 在现有 WINE11 / 原版 D3DMetal 上运行：

```sh
./run.sh --seconds 8 --test-resize --output baseline
```

- D3D11 功能级别 11.1。
- 计算着色器两次回读均 256/256 正确。
- 纹理三角形绘制、GPU 像素回读通过，960×600 → 800×500 的窗口缩放后再次通过。
- 呈现 957 帧，`RESULT=PASS`，程序自动退出。
- 保留基线日志、BMP 和 PNG 预览。
- 此次只验证原版路径，尚未部署或测试强制 Metal 4 的实验框架。

## 9. 早期实验：仅放开 API 门槛，未通过

2026-11-17，按用户要求实际修改并测试。实验框架放在 `d3d11-demo/experimental/`，CrossOver 安装目录的框架保持原版。

### 修改

保留系统版本与 `D3DM_MTL4` 开关判断，把后续 API 条件由 `API == 2` 改为 `API >= 1`，允许 D3D11（1）和 D3D12（2）进入：

| 文件偏移 | 原字节 → 新字节 | 指令变化 |
| --- | --- | --- |
| `0x5F676` | `02` → `01` | `cmp [rbx+0x58],2` → 比较 1 |
| `0x5F678` | `94` → `93` | `sete` → `setae` |
| `0x5F67F` | `85` → `82` | `jne` → `jb` |

实验副本重签名后 SHA-256：
`787acf7965b678a606575265ea6307009292841ff0a2ff538b2851361b61298d`。

### 隔离加载

`libd3dshared.dylib` 的 `D3DRMDispatch_Init`（块函数 `0x3E00`）读取 `D3DMETAL_FRAMEWORK_PATH`，有值时把该路径直接传给 `dlopen`。只给 demo 设置此变量即可选择实验副本，不必替换共用框架。

`lsof` 已确认测试进程映射实验目录里的 D3DMetal 和配套编译库。

### 实测

| 检查 | 原版 | 放开 API 门槛后 |
| --- | --- | --- |
| `D3D11CreateDevice` | 成功，11.1 | 成功，11.1 |
| 交换链创建前的计算测试 | 256/256 正确 | 卡住，watchdog 退出 124 |
| 绘制与缩放 | 通过 | 未到达 |
| 呈现 | 4 秒 481 帧，正常退出 | 未到达 |

首次使用合并 API `D3D11CreateDeviceAndSwapChain` 时，只看到调用不返回。拆开设备与交换链创建后确认：设备本身可以创建，但在尚未创建交换链时就无法完成计算测试，不能归因于窗口或主菜单。

线程采样（PID 7624）：

- `D3DMetal.ConcurrentExecuteCommandLists` 编码线程栈涉及 `EncodeExecute` 的闭包，在未加 ASLR 地址 `0x17087A` 附近。
- 静态反汇编对应上一条 `0x170877` 的 Objective-C 调用，位于 `AcquireMPLCommandReplayer` 后的 MPL 编码分支；栈中同时出现信号异常处理。
- 另一线程在 `D3DMCommandQueue::WaitUntilSubmission` 等待，执行线程在 semaphore 上等待。
- `[INFERENCE]` 与第 7 节发现的 D3D11 旧式 `D3DMCommandListMTL` 和 MPL 编码路径不匹配一致；尚未读取故障对象字段，不能把具体损坏对象定死。

**结论：已成功加载修改版并放开门槛，但没有得到可用的 D3D11 Metal 4 后端。** 后续需要适配命令列表、编码与提交协议，不能把这三个字节当成可发布补丁。实验版未用于《原神》或其他游戏。

## 10. 命令适配原型：计算和图形 demo 已通过

实现位于 `d3d11-demo/bridge/compute.m` 和 `bridge/inspect.c`，加载独立的 `experimental-bridge/D3DMetal.framework`。

### 已解决的结构差异

旧 `D3DMCommandListMTL+0x58` 是 libc++ 命令块链表，而 MPL 原回放入口把同一字段当成 `MDECommandList` 对象。现保留 D3D11 recorder，在编码闭包 `0x170768` 处解析旧命令，转换为 MDE/MPL 指令，再交回原 Metal 4 队列。

图形状态复用原 decoder 的状态解析部分及原 PSO getter；不执行旧 Metal 3 command encoder。实际记录的 command buffer 类为 `AGXG18GFamilyCommandBuffer_mtlnext`，并通过 GPU 回读验证其输出。

### 最新实测结果

| 测试 | 结果 |
| --- | --- |
| compute-only | 两轮各 256/256 正确，退出 0 |
| 完整 demo | 清屏、纹理三角形、两次 GPU 像素回读、960×600 → 800×500、绘制前后计算均通过 |
| 呈现 | 353 帧，`RESULT=PASS`，退出 0 |
| 资源回收 | 361 次提交全部完成并回收 |
| Metal API Validation | 已确认启用，另一次运行 351 帧、359 次提交全部回收，退出 0，无 API 校验错误 |

适配资源改为按提交持有，挂入原提交对象 `+0x30` 的对象数组；`0x16F0D0` 的原 Metal 4 完成路径最终释放该数组。旧命令 allocator 同样保持内部引用直到 GPU 完成。已移除早期静态保留数组和 128 批次上限，并修正并发编码时的计数／日志初始化。

同步仍采用保守的全阶段屏障，原队列的 residency、fence 和 D3D11 资源版本退休机制继续工作。没有实现 shader 级间接资源精确追踪；不能将本次回收验证泛化成完整的游戏资源生命周期支持。

### 范围与复现

```sh
cd /Volumes/LexarSSD/Bottles/wined3dmetal/d3d11-demo
sh bridge/run-compute.sh
sh bridge/run-graphics.sh
```

- 支持 demo 使用的计算、单 RGBA8 2D color target、普通 VS/PS、参数缓冲区、非索引三角形绘制和整纹理回读。
- 尚未覆盖实际顶点缓冲区、索引绘制、深度目标、MSAA、间接绘制及其他完整 D3D11 功能；未支持的变体明确失败。
- 详细命令表、重编方法、实测日志和 REA 证据索引见 `d3d11-demo/bridge/README.md`。
- 此处验证的是 Metal 4 编码／提交，不表示已迁移到 `MTL4Compiler`，也不构成性能提升结论。
- 测试后再次核对安装目录框架 SHA-256 仍为 `a64950e8324cec32c9a442daa1fafd03823bd199fdd84fee5c73679b5fe86660`。

## 11. BeastSaga 游戏验证：已越过 transition，45 秒观察期无 bridge／Metal 错误

使用用户指定的 `C:\Beast Saga\Beast Saga\BeastSaga.exe`，在 WINE11 中单独指定实验框架和 `-force-d3d11`。

- Unity `2021.3.1f1` 成功创建 D3D11 level 11.1 设备，实验 hook 已加载。
- 最初在 opcode 135 停止；现已完成上传及子资源复制适配，最新启动已越过该阶段。
- RGBA8／A8 3D 上传和启动时的具体纹理层复制已转换，多次编码到 `AGXG18GFamilyCommandBuffer_mtlnext` 并交回原队列。
- opcode 6、12、20、21、132 等已成组适配，1600×900 的颜色／深度／模板目标、真实 VB／IB 和索引绘制已转换。
- opcode 25 已接入保守 MPL 全阶段屏障。最新开启 Metal API Validation，45 秒内记录 4,454 次 transition、98,581 次 draw、13,561 次 MPL 编码成功，无 bridge FAIL 或 Metal API 校验错误。
- 观察时限到后主动结束，不是正常退出／全部提交回收；游戏进程已退出。
- 未验证游戏像素、菜单或实际场景。Unity 托管异常和日期解析消息仍存在，未做原版游戏对照，原因未确定。

未做游戏原版对照运行。完整记录见 `d3d11-demo/bridge/BeastSaga-compatibility.md`，最新日志前缀为 `bridge/beastsaga-synchronization-`。

## 12. 纹理子资源／区域复制：已实现并验证

`bridge/compute.m` 的 opcode 17 现支持按源／目标各自的 mip 数解析子资源，转换为 MDE 的带 slice、level、origin、size 的纹理复制接口。支持数组层、立方体面、3D 区域、空 box 语义、同资源不同子资源及 BC 块对齐；保留整纹理复制路径、提交级资源保留和保守屏障。

同格式、单样本的常用颜色格式与 BC1–BC7 在支持白名单内。深度／模板、多平面、跨格式和 MSAA 复制仍明确拒绝。MDE ABI 由 `0x374C` 确认，颜色 plane mask 必须为 `1`；传零会让 MPL 丢弃复制。反编译证据保存在 `bridge/rea-texture-copy-evidence-20261117.json`。

独立测试 `texture-copy-tests.h` 的原版对照和实验版均通过：

- 8 组：RGBA8 数组（不同 mip 数）、12 面 cube array、R8 1D 数组、RGBA8 3D、BGRA8 sRGB、RGBA16 float、BC1 数组、6 面 BC3 cube。
- 共 145 个子资源、36,585 字节，复制区和未覆盖区全部匹配。
- 实验版开启 Metal API Validation，无 API 校验错误；实际转换 61 次区域复制、16 次整纹理复制，9 次提交全部回收。
- 完整绘制回归两轮计算及缩放回读通过，482 帧、490 次提交全部回收，退出 0。
- D3D11 测试中的 1D／cube 在本机以 Metal 2D／2DArray 表现；原生 Metal 1D／Cube 类型分支、白名单其余格式尚未逐项覆盖。

复现：在 `d3d11-demo/` 执行 `./build.sh`，然后 `MTL_DEBUG_LAYER=1 sh bridge/run-texture-copy.sh`。详细日志、范围及 helper 哈希见 `bridge/README.md`。

该次纹理复制适配时未修改 opcode 135；资源上传的后续适配及复测见下节。

## 13. opcode 135 资源上传：已实现并验证

`D3D11::UpdateSubresourceCommand` 为 88 字节。`0x10F33B` 的原 decoder 读取已由 recorder 填好的 Metal 暂存 buffer，而不是裸 CPU 指针：

| 字段 | 内容 |
| --- | --- |
| `+8` / `+0x10` | 目标 native 对象／已解析子资源编号 |
| `+0x14` / `+0x18` | 类型（1 texture、2 buffer）／资源描述指针 |
| `+0x20` / `+0x38` | D3D11_BOX／是否有 box |
| `+0x40` / `+0x48` | 源 MTLBuffer／源偏移 |
| `+0x50` / `+0x54` | row pitch／image pitch |

适配器将纹理上传转成 MDE buffer→texture，颜色 plane=`1`；buffer 上传转成 MDE buffer 区域复制。源／目标对象与旧 allocator 按原提交完成路径保留，不新建 Metal 3 encoder 或额外的上传资源。

检查 subresource、box、pitch、源范围、BC 块／像素对齐及溢出。深度／模板、多平面、MSAA 上传仍拒绝。新增 Unity 启动所需的 A8 颜色格式。

### 实测

- 11 组：175 次纹理上传、3 次 buffer 区域上传，310 次纹理子资源回读加两次 buffer 回读，79,046 字节全部匹配；原版对照与实验版均退出 0。
- 包含 mip／数组／cube、RGBA8／R8／BGRA8 sRGB／A8 2D／A8 3D／RGBA16 float／BC1／BC3、非零 xyz、带 padding 的 row/image pitch 及压缩 mip 尾部。
- API 调用后立即覆盖 CPU 源数据；更新前后分别排队回读，验证数据快照、GPU 顺序及未修改部分。
- Metal API Validation 已启用，无 API 校验错误；12 次提交全部回收。
- 纹理复制回归再次通过；完整绘制回归 482 帧、490 次提交全部回收。
- BeastSaga 已越过 opcode 135 和启动纹理复制，新的实际停点是 opcode 9，见第 11 节。

复现：在 `d3d11-demo/` 执行 `./build.sh`，然后 `MTL_DEBUG_LAYER=1 sh bridge/run-upload.sh`。证据为 `bridge/upload*.log`、`bridge/beastsaga-upload-*.log` 及 `bridge/rea-upload-evidence-20261117.json`。安装目录原框架 SHA-256 再次核对未变。

## 14. opcode 9 深度／模板清除：已实现并验证

根据原 decoder `0x14BB13`、D3D11 recorder `0xDDB8A`、D3D12 MPL 清除 `0xE86BC` 和 MDE clear `0x38AED6` 确认结构与 plane 语义：

- 固定命令 40 字节；texture `+8`，firstSlice／sliceCount `+0x14/+0x16`，flags `+0x1A`，depth `+0x1C`，stencil `+0x20`，rectCount `+0x24`，rects `+0x28`。
- MDE 深度 plane=`2`，模板 plane=`4`；用显式 mask 保留未请求清除的平面。使用原生视图的坐标，由 MPL 处理 parent-relative mip／slice，不重复叠加。
- 当前支持单样本 2D／2DArray，native D16、D32、D32S8 及 stencil-only 视图。有限深度值钳制到 `[0,1]`，非有限值、MSAA 和未知格式明确拒绝。
- 为独立回读，opcode 17 增加 depth/stencil 整纹理复制及 D16／D32 的窄范围 staging 格式转换，复用 MPL 原实现；不支持通用的区域深度／模板复制或上传。

测试 `depth-clear-tests.h` 的原版对照与实验版均通过：

- D16、D32、D32S8、D24S8，每组 3 mip × 3 slice，累计 50 次 clear、126 次子资源回读、7,056 像素检查。
- 验证 depth-only 保留 stencil、stencil-only 保留 depth、其他 mip／slice 不变及超范围有限深度钳制。
- D24S8 在本机映射为 native D32S8；standalone stencil-only 与 rect 列表分支尚未独立覆盖。
- Metal API Validation 确认启用，无校验错误；15 次提交全部回收。
- 上传与纹理复制回归均通过；完整绘制回归 473 帧、481 次提交全部回收，退出 0。
- BeastSaga 已越过 opcode 9，新停点为 opcode 6 的深度目标绑定，尚未验证游戏画面。

复现：`MTL_DEBUG_LAYER=1 sh bridge/run-depth-clear.sh`。证据为 `bridge/depth-clear*.log`、`bridge/beastsaga-depth-clear-*.log` 和 `bridge/rea-depth-clear-evidence-20261117.json`。原框架哈希再次核对未变。

## 15. 完整命令清单与四模块分组实现

`bridge/export-command-table.py` 只读核对原框架 SHA-256 并导出 `EncodeCommandMap` 全部 180 个槽位：

- `bridge/command-table.md`：原 decoder 地址、符号、类别、bridge 状态、已解析大小及支持范围。
- `bridge/command-table.json`：相同信息的机器可读版。
- 0–39 是共用 native 命令，40–62 是 D3D12 native，63–130 是 D3D12 bundle recorder，131–136 是 D3D11 native，137–179 是 D3D11 deferred recorder。不能把后三类混作 180 条 D3D11 GPU 命令。
- 清单完整不等于所有 payload ABI 已解析；未知字段和大小明确保留未解析。四模块完成时为 27 个有限范围 handler，后续接入 opcode 25 后为 28 个，并非完整 API 数量。

本轮成组实现：

1. **渲染目标：** 0–8 颜色 MRT、空槽、depth/stencil、depth-only、解绑和颜色 clear／view 范围；当前限单样本 2D／2DArray。
2. **深度与光栅：** 原 native depth/stencil state、reference、写掩码／混合 PSO、viewport/scissor 数组、原 native 光栅状态；scissor 做有符号边界裁剪。
3. **顶点与索引：** 稀疏 VB slot、stride／offset、R16/R32 index；这个二进制通过 VS `buffer(6)` 的 `{GPU address,uint32 length,uint32 stride}` 数组手动 fetch 顶点，不能简单逐槽绑定。
4. **直接绘制：** 非索引／索引及实例化，保留 startVertex、startIndex、startInstance 和 signed baseVertex。GS/HS/DS/mesh、间接命令仍拒绝。

复用原状态 decoder／PSO getter，不调用旧 Metal 3 encoder。每提交所有权及保守屏障继续保留；完整的 shader 间接资源追踪尚未实现。opcode 25 的后续保守适配见第 16 节。

### 验证

- 新增 `graphics-batch-tests.h`：原版与实验版 14 项断言、119,232 次像素检查全部通过；实验版 API Validation 无错误、16 次提交全部回收。
- 验证真实 VB／IB、负 baseVertex、索引与非索引实例化、双 MRT／空槽、depth-only、深度比较与写关闭、模板 replace/equal/reference／写掩码、blend factor、viewport/scissor 数组／负坐标、RGBA8／BGRA8 数组 mip RTV 及未覆盖子资源。
- 深度 clear、上传、复制、计算回归分别 15／12／9／3 次提交全部回收；完整呈现回归 475 帧、483 次提交全部回收。
- BeastSaga 最新结果见第 11 节，不等同游戏画面验证通过。

使用：`MTL_DEBUG_LAYER=1 sh bridge/run-graphics-batch.sh`。完整实现与覆盖限制见 `bridge/graphics-batch.md`，原生布局依据在 `bridge/rea-graphics-batch-evidence-20261117.json`。

后续按模块推进：先资源状态／同步（25、26、subresource/plane、encoder 切换），再 buffer↔texture／resolve、间接命令和查询。原 CrossOver 框架未改动。

## 16. opcode 25：保守资源转换同步已接入

原 decoder `0x1475B7` 确认命令 48 字节：type `+8`、native resource `+0x10`、Subresource.index `+0x18`、packed before/after `+0x20/+0x24`、旧 producer 位置提示 `+0x28`。原 decoder 的 BarrierOption 固定为 0，不是 split barrier。

当前支持普通 native texture／buffer，验证已知状态编码和子资源范围、保留资源，然后在当前位置调用真实 MDE/MPL `barrierAfterStages:0x1F beforeStages:0x1F`。原 `StageBarrier` 会先 flush pending fragment clears，再由 MPL／原队列生成 encoder 和跨提交依赖。不跳过 opcode、不调用旧 Metal 3 encoder，也不使用旧命令坐标向前移动屏障。

这是**扩大同步范围的正确性原型**：记录 mip／slice／plane 元数据，但不依赖精确的逐资源／plane 范围。原 D3D11 深度 tracker 实测 `sub=4` 对应 3 mip 资源的 mip 1／slice 1；不能套用旧 encoder API=2 分支的平面交错算法。opcode 26 也补充了 stage 校验。

独立 `synchronization-tests.h` 的原版／实验版均通过：

- 两组各 24 轮 render→SRV→render 回写，全部排队后回读；分别覆盖 mip 0/slice 0、mip 1/slice 2 和所有未覆盖子资源。
- depth/stencil clear→shader 读取，验证只清 depth 时保留 stencil；buffer UAV→SRV→UAV 连续 kernel 后验证。
- 总计 388,096 次像素检查及 256 个 buffer 值正确。
- 179 次真实 opcode 25（178 texture／1 buffer），53 次提交全部回收；API Validation 明确启用且无错误。
- 图形／深度／上传／复制／compute 回归分别 16／15／12／9／3 次提交全部回收；完整呈现回归 484 帧、492 次提交全部回收。
- 现有每 draw／copy 的保守屏障仍在，因此该测试不是屏障必要性／最小范围的证明；尚未实现精确 access／plane 优化。

BeastSaga 已观察运行 45 秒，无新 opcode 停点；详见第 11 节。复现：`MTL_DEBUG_LAYER=1 sh bridge/run-synchronization.sh`。ABI、范围与证据见 `bridge/synchronization.md` 和 `bridge/rea-synchronization-evidence-20261117.json`。完整命令表现为 28 个有限支持 handler，原安装框架哈希未变。

## 17. 原 PSO 创建：后台并发预编译，但底层 Metal API 为同步调用

静态核对当前原框架，无代码／配置修改：

- Graphics 构造 `0x123EE8`：完成 stage cache、函数和静态状态初始化后，API=1（D3D11）通过 `dispatch_async` 提交初始动态状态的 `GetRenderPipelineState`；API=2 分支直接调用 getter。
- `GetDispatchQueue` 的初始化 block `0x123D90`：创建 **concurrent** `D3DMetal.PSOCompilationQueue`，QoS 数值 `0x15`。构造函数还设置 `setShouldMaximizeConcurrentCompilation:YES`。
- 初始异步 block `0x127D8C` 调用 getter 并更新完成计数；不是异步 Metal completion-handler API。
- `GetRenderPipelineState`（`0x126576`）：按 DynamicGraphicsState 查缓存。命中且未完成时执行 atomic wait；未见过的变体由调用线程创建。存在“后台预热没有赶上／新变体首次使用仍阻塞”的路径。
- `PrecompileDynamicStateVariants`（`0x63E5A`）当前构建返回 0，反汇编确认；不能因函数名字存在就声称会批量预编译全部格式／样本数／动态状态组合。
- 普通 Metal render helper `0x184353` 调用同步 `newRenderPipelineStateWithDescriptor:options:reflection:error:`；MTL4 helper `0x1842B9` 也调用同步 `newRenderPipelineStateWithDescriptor:compilerTaskOptions:error:`，没有 completion handler。
- 具体选择由 device `+0xC49` 的 compiler 标志决定。当前 bridge 沿用原标志和 PSO getter，Metal 4 command submission 不等于 MTL4Compiler completion-handler 编译。
- Compute 构造 `0x1236CC` 同样在 API=1 时向上述队列提交；`CompilePipeline(bool)`（`0x123A50`）通过同步 Metal compute helper `0x1844A5` 编译，重复请求会等待完成。
- bridge 在 draw（`bridge/compute.m` 的 `0x1288D4` 调用）与 dispatch 前的 compute PSO 取用点会等待可用对象，没有新增独立的批量异步编译调度。

**结论：已经有 D3D11 后台并发 PSO 预热＋缓存＋按需等待，不是所有 PSO 都同步串行；但也不是 MTL4Compiler completionHandler 的全程非阻塞批量预编译。** 仅凭另一个“异步 vs 同步串行”的原生基准，不能推断再改此路径必有同等加速。

上述是静态控制流结论；未测游戏实际预热命中率、等待时间、最大在飞编译数或冷编译性能。REA 证据：`d3d11-demo/bridge/rea-pso-compilation-evidence-20261117.json`。

## 18. HS／DS 基础曲面细分：已接通并验证

此前 bridge 明确拒绝 patch／HS／DS mesh 模拟，本轮在保留原 recorder／shader 转换／PSO 创建策略的前提下补完：

- 允许 patch-list 记录，核对 HS 输入控制点数。
- VS／HS 参数分别映射 object buffer 2／3，DS 参数映射 mesh buffer 3，PS 仍为 fragment buffer 2；图形参数在 draw 时按实际 pipeline 选择 stage。
- 原 vertex table 绑定 object buffer 6；原 device 细分查找表绑定 object+mesh buffer 7，保留生命周期。
- 使用原 `CreateUniformsForGeometryPipeline`（`0x146E71`）和 `CalculateThreadgroupSizeForTessellationAndGeometry`（`0x147194`）读取 pipeline／反射生成 uniforms 与线程组，不硬编码工作组或重写细分算法。
- MDE mesh PSO + `drawMeshThreadgroups:` 真正进入原 Metal 4 编码，保留 index／baseVertex／startInstance。每 draw 的 20 字节参数、24 字节 uniforms 由 MDE 自身暂存，避免在飞覆盖。
- 原 PSO 缓存／后台预热、residency、queue／fence、每提交回收和保守屏障不变；未迁移到 MTL4Compiler completionHandler。

### 测试

`tessellation-tests.h` 在原版与实验版上均通过：

- tri／quad，3／4 控制点，integer／fractional_even／fractional_odd／pow2。
- 因子 0 必须剔除；因子 1／8 通过平方域坐标颜色产生可解析区分，避免“忽略细分”假阳性。
- 直接非索引、R16／R32 索引、非零 offsets／startVertex／startIndex、负 baseVertex、每实例 VB 与非零 startInstance。
- 单／双 patch、两实例及 40 patch 网格；44 个 draw 跨两个 object 线程组。
- **176 个用例、2,469,300 次像素检查**，原版／实验 API Validation／实验非校验三次均退出 0。
- 每次实验运行 178 次提交全部回收，无 Metal API 校验错误。非校验运行确认 `AGXG18GFamilyCommandBuffer_mtlnext`。
- 普通图形、同步、深度 clear、上传、复制、compute 回归均通过；完整呈现回归 481 帧、489 次提交全部回收。
- BeastSaga 另用新版 helper 开启 API Validation 观察 25 秒，无 opcode／Metal 错误，到时主动终止；该次 tessellation draw=0，只能作为普通路径回归。

独立测试只给 demo 设置 `d3dcompiler_43=n`，使用 bottle 已安装的 native SM5 compiler，不替换 DLL／注册表。最初 Wine builtin 编译的 HS 测试曾使原版 `libdxilconv` 异常，确切根因未定位；不能据此判断原版不支持曲面细分。最终 native compiler 基线及实验均无编译 warning。

尚未完成／未覆盖：GS、HS／DS＋GS、SO、isoline／point／line 输出、其余控制点数和 HS 输入／输出数不同、复杂位移资源、间接 patch、MSAA、最大因子及完整边界／绕序规则，不能宣称整个 D3D11 细分规范已解决。

复现：`MTL_DEBUG_LAYER=1 sh bridge/run-tessellation.sh`。详细范围、hash 和日志见 `d3d11-demo/bridge/tessellation.md`，REA 依据在 `bridge/rea-tessellation-evidence-20261117.json`。安装目录原框架 SHA-256 未变。

## 19. 低帧率：先移除诊断成本，性能差距仍显著

用户手动启动 BeastSaga 反馈低 FPS；检查时游戏已退出，没有现场采样或同场景原版 FPS。现有 `beastsaga-manual-translation.log` 约 302 MB，保留未删除。此前每个标量字段均走 `mach_vm_read_overwrite`，逐命令记录并刷新日志，属于正确性原型的诊断成本。

当前 `bridge/compute.m` 默认 `TRACE=0`、`SAFE_READ=0`、`TIMING=0`：不逐命令写日志，packed 字段用进程内 `memcpy`；检查读取与完整日志可显式恢复。错误、命令／资源校验及所有 GPU 屏障仍保留，未改变原 PSO／residency／queue／fence／提交回收机制。可选批次计时区分 legacy→MDE 与 MDE→native 编码，其 wall time 不能当作 CPU 使用时间或 GPU 执行时间。

### 最终 helper 对照

`--performance-only`：32 draws＋GPU 回读预热，计时 4096 次 64×64 轻 shader draw、等待与像素验证。相同 binary 四组开关各运行三次，另跑三次默认原版后端；均关闭校验／HUD，不清理缓存。中位数：

| 配置 | wall_ms |
| --- | --- |
| 原版 | 2.875 |
| bridge 检查读取＋TRACE | 391.046 |
| bridge 直接读取＋TRACE | 331.902 |
| bridge 检查读取＋quiet | 361.316 |
| bridge 直接读取＋quiet | 273.954 |

新默认组合比旧诊断组合耗时减少约 30%，但仍为原版约 95 倍；**不是游戏 FPS 加速比**。fast／quiet 测量批次的 legacy→MDE 编码中位数 141.384 ms、MDE→native 48.500 ms，合计 189.884 ms。桥接编码本身仍很重；重复状态／中间命令和保守屏障均待进一步剖析，尚无精确 GPU 成本归因。不得以此未经验证删除同步。

### 新版正确性

默认 quiet 与显式 TRACE 各跑 compute／普通图形／同步／depth clear／upload／copy／HSDS／presentation 共 16 次，均确认 API Validation 启用且无错误，回读通过、提交全部回收。另跑非校验 HSDS：176 用例、2,469,300 次像素检查通过，178 次提交全部回收，实际 `AGXG18GFamilyCommandBuffer_mtlnext`。总计 17 次退出 0。默认呈现为 476 帧／484 次提交，TRACE 为 481 帧／489 次，只作功能回归。

当前 helper SHA-256：`a881c3453740d8af4d1bc9d128cdfda98003811e80b435dd413c010ab112bdd6`，保持 `-O1 -g -Wall -Wextra -Werror`，先输出临时文件并签名，再原子替换独立 helper。CrossOver 原框架哈希未变。没有替换共用框架、修改 bottle 或重新启动游戏。

证据及命令：`d3d11-demo/bridge/performance.md`、`performance-timed-20261117-results.json`、`performance-regression-20261117-results.json`。新 `bridge/run-beastsaga.sh` 使用低开销配置和时间戳日志，不自动退出、不覆盖原手动日志；仅做 shell 语法检查，真实场景 FPS 改善未验证。

## 20. `D3DM_MTL4=0/1` 与 D3D11→Metal 4 bridge 是不同开关层

**核心结论：原版框架中，仅把 `D3DM_MTL4` 从 0 切到 1，不会使 D3D11 自动走 Metal 4。** 本节是静态控制流与既有隔离实验／日志比较；没有重新启动不同环境的真实游戏，也没有原生 DX12 `0/1` 运行对照。

| 框架／配置 | 结果 |
|---|---|
| 原版 D3DMetal，D3D11 API=1，MTL4=0 | 构造分支关闭 MTL4/MPL，使用旧 D3D11 命令编码 |
| 原版 D3DMetal，D3D11 API=1，MTL4=1 | `isMPLEnabled = (API == 2)`，仍关闭 D3D11 MPL；变量被读取不是启用证明 |
| 原版 D3DMetal，D3D12 API=2，MTL4=1 | 通过系统／设备 gate 后可选 MPL/MTL4；实际 DX12 游戏的 toggle 结果本次未测 |
| `experimental/` gate-only 副本，D3D11 API=1，MTL4=1 | 只放开 gate，compute 在创建 swapchain 前卡住，watchdog exit `124` |
| `experimental-bridge/` + hook，D3D11 API=1，MTL4=1 | hook 将旧 D3D11 list 转写为受限 MDE/MPL 子集；GPU 回读成功，记录 native `AGXG18GFamilyCommandBuffer_mtlnext` |

### 证据

- `D3DMDevice` ctor `0x5DB1C` 保存 API enum；D3D11 构造调用传 `1`，D3D12 传 `2`。`MTL4OptionEnabled` `0x60D4B` 读取系统版本、defaults 与环境变量；随后 MTL4 gate 要求 API `==2` 才设置 `isMPLEnabled`。`presentOnMetal4` 和 `useMTL4Compiler` 是独立字段／条件；D3D11 适配不能声称使用 MTL4Compiler。
- D3D11 command list ctor `0x1B245E` 原始固定创建 `D3DMCommandListMTL`。队列有 D3D12 MPL/MTL4 提交路径不表示旧 D3D11 command chunks 可直接喂给它。
- gate-only 的三个 patch bytes、运行停点与退出码见 `d3d11-demo/experimental/manifest.json`、`experimental-split.log`；失败路径不是普通 D3D11 MTL4 后端。
- 最终 hook/bridge 测试证据见 `d3d11-demo/bridge/compute.m`、`inspect.c`、`performance.md` 与对应回读日志。
- 对照摘要及复现命令：`d3d11-demo/bridge/d3dm-mtl4-switch-analysis-20261118.md`。

### 正确解释方式

`D3DM_MTL4` 控制 D3DMetal 原版 **D3D12 的后端选择条件**；它不替换 D3D API，也不是 bridge 是否加载的完整条件。D3D11 实验 bridge 还需要独立 `D3DMETAL_FRAMEWORK_PATH` 选择 gate-copy 框架、`inspect.c` hook 和 `compute.m` 的旧命令转译。关闭／开启环境值不能用来推断 hook 是否安装、原生命令缓冲类型、实际支持 opcode、性能或画面正确性。

`.md` 中建议的原版 D3D11 `0/1` demo 复现尚未在本节执行；日志程序显示环境值属于提示信息，原版 `D3D11 API=1` 路径“不因环境值而启用 MPL”是反编译结论。桥接版既有 API Validation 与回读属于另一组配置，不是严格同 binary 的单变量 toggle 对照。
