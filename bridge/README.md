# D3D11 旧命令流 → MPL / Metal 4 适配原型

> **封存状态（2026-11-18）：本实验桥已暂停。** 现有源码、实验框架、helper、日志和证据均保留；除非用户明确恢复，不再自动运行、构建或修改。详见 [ARCHIVED.md](ARCHIVED.md)。

**2026-11-17：普通图形、资源复制／上传／同步和基础 HS／DS 曲面细分已通过独立 GPU 回读。仅覆盖下述子集，尚不是完整的游戏 D3D11 后端。**

普通单样本图形模块及 opcode 25 的保守同步均已适配。BeastSaga 开启 API Validation 运行 45 秒，未再遇到未适配 opcode 或 Metal 校验错误，到时主动结束；尚未完成游戏画面／实际场景验证。

完整 180 槽位清单：[command-table.md](command-table.md) / `command-table.json`。分组实现、测试矩阵及后续模块见 [graphics-batch.md](graphics-batch.md)。
opcode 25 的 ABI、保守范围和验证见 [synchronization.md](synchronization.md)。
曲面细分的实现、176 个用例及未覆盖项见 [tessellation.md](tessellation.md)。
**当前默认 fast／quiet 已编译并通过回归，但游戏低帧率尚未解决。** 微基准比旧诊断组合减少约 30% 耗时，仍显著慢于原版；开关、原始数据与游戏复测见 [performance.md](performance.md)。

## 使用

在 `d3d11-demo/` 下运行：

```sh
# 先退出使用实验 helper 的游戏／测试，再原地重编；框架不需要重建
clang -arch x86_64 -dynamiclib -O1 -g -Wall -Wextra -Werror \
  bridge/inspect.c bridge/compute.m -framework Foundation -framework Metal \
  -install_name "$PWD/bridge/libinspect.dylib" \
  -o bridge/libinspect.dylib
codesign --force --sign - bridge/libinspect.dylib

sh bridge/run-compute.sh
sh bridge/run-graphics.sh
# 重编 demo 以加入纹理复制测试
./build.sh
MTL_DEBUG_LAYER=1 sh bridge/run-texture-copy.sh
MTL_DEBUG_LAYER=1 sh bridge/run-upload.sh
MTL_DEBUG_LAYER=1 sh bridge/run-depth-clear.sh
MTL_DEBUG_LAYER=1 sh bridge/run-graphics-batch.sh
MTL_DEBUG_LAYER=1 sh bridge/run-synchronization.sh
# 使用 bottle 已有的 native d3dcompiler_43，override 仅在该测试进程生效
MTL_DEBUG_LAYER=1 sh bridge/run-tessellation.sh

# 单独保存 Metal API Validation 结果
MTL_DEBUG_LAYER=1 \
D3DM_BRIDGE_TRANSLATE_LOG="$PWD/bridge/validation-translation.log" \
sh bridge/run-graphics.sh --output bridge/validation

# 需要完整 OP／RAW／BATCH／COMPLETE 时才启用，正常默认不打印
D3DM_BRIDGE_TRACE=1 MTL_DEBUG_LAYER=1 sh bridge/run-graphics-batch.sh

# 游戏正常启动：低开销配置，时间戳日志，无自动退出
sh bridge/run-beastsaga.sh
```

`build-inspect.py` 用于首次从 API 门槛实验副本创建 `experimental-bridge/D3DMetal.framework`，目标已存在时会拒绝覆盖。`D3DMETAL_FRAMEWORK_PATH` 只在测试进程环境中设置。
`D3DM_BRIDGE_TRACE=0`、`D3DM_BRIDGE_SAFE_READ=0`、`D3DM_BRIDGE_TIMING=0` 为新版默认；错误始终输出。需要检查读取时设 `SAFE_READ=1`，批次 wall-time 诊断设 `TIMING=1`。同名输出仍会覆盖；新游戏脚本使用独立时间戳。

## 最新实测

| 检查 | 结果 |
| --- | --- |
| compute-only | 两轮均 256/256 正确，3 次提交全部回收，退出 0 |
| 完整 demo 回归 | 默认 fast／quiet：两轮计算、两次图形回读通过，960×600 → 800×500，476 帧，退出 0 |
| 提交生命周期 | quiet shutdown summary 为 484/484；另一次 TRACE 回归 481 帧、489 次提交全部出现 `COMPLETE` |
| Metal API Validation | 默认与 TRACE 各 8 套测试均确认启用、退出 0，无 API 校验错误；另做非校验细分验证 |
| 真实命令缓冲区 | 普通运行记录 `AGXG18GFamilyCommandBuffer_mtlnext`；编码后交回原 Metal 4 队列提交 |
| 纹理子资源复制 | 8 组测试、145 个子资源、36,585 字节全部匹配；原版对照与实验版均退出 0 |
| 复制 API Validation | 确认启用，61 次区域复制及 16 次整纹理复制通过，9 次提交全部回收，无 API 校验错误 |
| 资源上传 | 11 组，175 次纹理上传及 3 次 buffer 区域上传；310 次纹理子资源回读与两次 buffer 回读共 79,046 字节全部匹配；原版对照与实验版均退出 0 |
| 上传 API Validation | 确认启用，12 次提交全部回收，无 API 校验错误 |
| 深度／模板清除 | D16、D32、D32S8、D24S8 的 50 次清除、7,056 像素回读全部通过；原版与实验版均退出 0 |
| 清除 API Validation | 确认启用，15 次提交全部回收，无 API 校验错误 |
| 分组图形测试 | 14 项断言、119,232 次像素检查；原版与实验版通过，16 次提交全部回收，API Validation 无报错 |
| 资源转换同步 | 179 次 opcode 25，388,096 次像素检查及 256 个 buffer 值通过；53 次提交全部回收，API Validation 无报错 |
| HS／DS 曲面细分 | triangle／quad、4 种分区、176 个用例、2,469,300 次像素检查通过，原版／实验版一致通过 |
| 细分 API Validation | 确认启用，无 Metal 校验错误，178 次提交全部回收；另一次非校验运行确认 native mtlnext 编码 |
| 桥接微基准 | 同 binary 的旧诊断组合 391.046 ms → fast／quiet 273.954 ms，原版 2.875 ms；不是游戏 FPS |

证据：`compute-console.log`、`graphics.log`、`graphics-console.log`、`graphics-translation.log`、`validation-console.log`、`validation-translation.log`。GPU 回读图像为 `graphics.bmp`、`graphics-resized.bmp`；`graphics.png` 是首次回读的预览。

复制测试证据：`texture-copy-baseline.log`、`texture-copy.log`、`texture-copy-console.log`、`texture-copy-translation.log`。

上传测试证据：`upload-baseline.log`、`upload.log`、`upload-console.log`、`upload-translation.log`。

清除测试：`depth-clear-baseline.log`、`depth-clear.log`、`depth-clear-console.log`、`depth-clear-translation.log`。分组测试为 `graphics-batch*.log`；最新回归前缀见 `graphics-batch.md`。
最新同步测试与全套回归日志前缀见 `synchronization.md`。
首次细分版的日志前缀见 `tessellation.md`。当时 BeastSaga 做了 25 秒普通路径回归，无 Metal／opcode 错误，未触发曲面细分，不作为游戏内细分证明。
本次性能修改没有重新启动游戏。**新版 helper 的最新 17 轮独立回归**及文件路径以 `performance.md`／`performance-regression-20261117-results.json` 为准。

未开启 Shader Validation；上述帧数不用于性能比较。

## 实现边界

- 保留原 D3D11 recorder，解析 `D3DMCommandListMTL` 的 chunk 链表；命令头低 48 位为字节长度，高 8 位为 opcode。
- `inspect.c` 只对实验框架安装回放 hook。`compute.m` 创建 MDE command allocator / list，再由原 MDE replayer 编码到原生 Metal 4 command buffer。
- 用原 `D3D11CommandEncoder` **仅解析状态**，通过原 PSO getter 获取图形管线；不调用旧 `EncodeToMTL3CommandBuffer`。
- 资源由 `BridgeSubmission` 保留，挂到原 `ExecuteCommandListsCommand+0x30` 的对象数组；原 Metal 4 feedback 完成路径释放该数组。旧命令 allocator 的内部引用也固定到本次提交完成，替代早期进程级永久保留方案。
- 原队列的提交、residency、fence 和 D3D11 资源版本退休机制继续工作。编码使用保守的全阶段屏障；未实现按 shader 精确追踪间接资源。测试中全局资源注册表为空，不能用其枚举结果声称已覆盖所有绑定资源。
- 只针对当前 `4.0b3` 二进制布局；函数地址和字段偏移不是稳定公开 ABI。

支持的命令：

| opcode | 支持范围 |
| --- | --- |
| 0 / 3 / 4 / 5 / 7 / 26 | 空命令、stencil reference、blend factor、清状态、空 SO 绑定、保守屏障 |
| 10 / 15 / 22 | 同值通道的 buffer UAV clear、普通 compute PSO、直接 dispatch；要求同列表内已有跟踪的 UAV buffer |
| 16 | buffer 区域复制 |
| 8 | 单样本颜色 RTV clear，含 slice 范围、格式转换和 rect 列表分支 |
| 9 | 单样本 2D／2DArray 深度／模板清除，支持独立 plane、目标视图的 mip／slice 范围、有限深度值钳制及 rect 列表 |
| 6 | 0–8 个颜色目标、空槽、depth/stencil、depth-only 及解绑；单样本 2D／2DArray |
| 1 / 2 / 11 / 14 / 133 / 134 | viewport/scissor 数组、普通／patch 拓扑、普通或无 GS 的 HS／DS PSO、光栅及深度模板状态 |
| 131 | VS／HS／DS／PS／CS 参数；图形参数在 draw 时按普通／object／mesh stage 映射 |
| 12 / 13 / 132 | 16/32-bit index 绑定、vertex 描述及 sparse vertex-table 更新 |
| 20 / 21 | 普通或 HS／DS 非索引／索引直接实例化，保留起始位置、signed baseVertex 和实例数据 |
| 17 | 同格式、单样本的整纹理／子资源／区域复制；支持 mip、数组层、立方体面、3D xyz 及 BC 块对齐 |
| 135 | 原 recorder 暂存 buffer → 普通颜色／BC 纹理或 buffer；支持 mip、slice、区域及源 row/image pitch，包含 Unity 的 A8 3D 纹理 |
| 25 | texture／buffer transition，校验状态／子资源后发保守 MPL 全阶段屏障 |

未知 opcode 或超出已支持范围的变体明确失败。尚未覆盖精确逐资源／plane 同步优化、深度／模板上传、MSAA／resolve、间接绘制、GS、HS／DS＋GS、非空 SO、查询和完整 deferred-context 行为。HS／DS 仅承诺 `tessellation.md` 中已验证的子集，不表示所有细分场景完成。

### 纹理复制范围与验证

- 源、目标分别按自身 mip 数解码：`mip = subresource % mipCount`，`slice = subresource / mipCount`。D3D11 立方体的每个面是一个 slice。
- 支持空 source box、非零源／目标坐标、同资源不同子资源复制；校验边界和 BC 块对齐，MPL 颜色 plane mask 使用 `1`。
- 同格式复制白名单包含常用 R/RG/RGBA 8/16/32 位格式、BGRA8、若干 packed color 格式及 BC1–BC7，详见 `copyBlockSize`。为清除回读新增整纹理 depth/stencil 复制及 D16／D32 → 原生 R16／R32 staging 格式的窄范围路径，复用 MPL 自身的复制转换。区域深度／模板、多平面、其他跨格式和 MSAA 仍拒绝。
- 实际逐字节回读覆盖：RGBA8 数组（源／目标 mip 数不同）、12 面 cube array、R8 1D 数组、RGBA8 3D、BGRA8 sRGB、RGBA16 float、BC1 数组、6 面 BC3 cube。检查复制区与未覆盖区、连续复制依赖、2×2／1×1 压缩 mip 尾部。
- 本机 D3D11 recorder 将测试中的 1D／cube 资源表现为 Metal 2D／2DArray；原生 Metal 1D／Cube 类型分支尚无独立运行覆盖。其余白名单格式也未逐个测试。
- 空 box 的 D3D11 调用已验证为无操作，但本轮由 recorder 提前滤除，未触发 bridge 的空 box 分支。

### 资源上传范围与验证

- 88 字节的 opcode 135 已包含原 recorder 的 Metal 暂存 buffer、源偏移及 pitch，不读取原游戏的 CPU 数据指针，也不创建额外的上传资源或 Metal 3 encoder。
- 纹理路径使用 MDE 的 buffer→texture 接口，颜色 plane=`1`；buffer 路径使用 MDE buffer 区域复制。保留源／目标 native 对象，配合现有 allocator pin，直到原 Metal 4 提交完成。原资源 residency 机制不变。
- 检查目标 subresource／区域、BC 块边界、像素对齐、row/image pitch、源 buffer 的实际跨度及算术溢出；深度／模板、多平面和 MSAA 上传明确拒绝。
- 实测 10 组纹理：RGBA8 2D 数组、12 面 cube array、R8 1D 数组、RGBA8 3D、BGRA8 sRGB、A8 2D、A8 3D、RGBA16 float、BC1 数组和 BC3 cube；另测 buffer 部分覆盖。
- 每次 API 调用后立即覆盖 CPU 源数组；对重叠更新前后分别排队回读，验证 recorder 数据快照、GPU 顺序及未修改区域。纹理测试包含所有 mip／slice、非零 xyz、padding pitch 和压缩 mip 尾部。
- 整 buffer 更新可能由原 recorder 的 Map／重命名快路径处理；本轮实际 opcode 135 buffer 验证为三次区域上传。空 box 仍由原 recorder 提前滤除。其余格式白名单与原生 Metal 1D／Cube 分支未逐项覆盖。

### 深度／模板清除范围与验证

- opcode 9 的固定部分为 40 字节：texture `+8`、起始 slice／数量 `+0x14/+0x16`、flags `+0x1A`、depth `+0x1C`、stencil `+0x20`、rect count `+0x24`、rects `+0x28`。
- MDE view 的 depth plane=`2`、stencil plane=`4`。只清请求且格式包含的 plane；有限深度值钳制至 `[0,1]`。MPL 处理原生 texture view 对父资源的 mip／slice 偏移，适配器不重复叠加。
- 支持 native Depth16Unorm、Depth32Float、Depth32Float_Stencil8、Stencil8、X32_Stencil8；单样本 2D／2DArray。非有限 depth、MSAA、其他类型／格式明确失败。
- 独立测试每种 D3D 格式均覆盖 3 mip × 3 slice：初始化、仅清深度并保留模板、仅清模板并保留深度、其他 mip／slice 不变及范围外深度钳制。D24S8 在本机原生映射为 Depth32Float_Stencil8；不表示已支持 native Depth24Unorm_Stencil8。
- 实测 50 次 clear、126 次子资源回读、7,056 像素检查，15 次提交全部回收。Standalone Stencil8／X32 及 rect 列表目前只有实现分支，未独立运行覆盖。绘制用深度目标绑定已在后续分组测试中验证。
- RAW 十六进制日志已加 stdio 记录锁，避免并发完成行混入数据。

## 二进制依据

`rea-evidence-20261117.json` 保存本轮 REA 反编译证据，原始二进制未被 REA 修改。
`rea-texture-copy-evidence-20261117.json` 保存 `0x374C` 的 MDE 区域复制 ABI 和 `0x38BE84` 的 MPL 纹理复制实现证据。
`rea-upload-evidence-20261117.json` 保存 `0x10F33B` 的 opcode 135 原 decoder、`0xD1164` 的 recorder 及 `0x382A` 的 MDE 上传 ABI 证据。
`rea-depth-clear-evidence-20261117.json` 保存 `0x14BB13` 原 decoder、`0xDDB8A` recorder、`0xE86BC` MPL D3D12 清除及 `0x38AED6` MDE clear 实现的反编译证据；`0x1F814` 整纹理复制的反编译存在重叠指令／错误指令限制，不能单独作为正确性证明。
`rea-graphics-batch-evidence-20261117.json` 保存本次四模块的原 decoder／绑定／绘制布局证据。
`rea-synchronization-evidence-20261117.json` 保存 opcode 25/26 和原 MPL 同步机制证据。
`rea-tessellation-evidence-20261117.json` 保存原 HS／DS mesh 模拟、绘制参数及反射辅助函数证据。

关键位置（未加 ASLR 的 Mach-O 地址）：

- `0x170768`：替换的编码闭包入口。
- `0x52D980`：旧命令的 `EncodeCommandMap`。
- `0x16F95C` / `0x16F38C`：scratch encoder 的获取／归还。
- `0x1288D4`：根据 render state 获取原生 graphics PSO。
- `0x63F54`：获取原 Metal 4 allocator / command buffer 池对象。
- `0x16C210`：原 Metal 4 提交及 feedback 注册。
- `0x16F0D0` → `0x16CB7E`：完成后回池并释放提交对象及 `+0x30` 数组。

最新 helper SHA-256：`a881c3453740d8af4d1bc9d128cdfda98003811e80b435dd413c010ab112bdd6`。
测试结束再次核对 CrossOver 安装目录原框架 SHA-256：
`a64950e8324cec32c9a442daa1fafd03823bd199fdd84fee5c73679b5fe86660`。
