# 图形路径分组适配

**2026-11-17：已成组实现普通单样本 VS／PS 图形路径，原版对照与实验版的 14 项回读断言全部通过。不是完整 D3D11 后端。**

完整槽位清单见 [command-table.md](command-table.md)，机器可读版为 `command-table.json`。180 个槽位全部有原地址、符号、类别和 bridge 状态；已解析的命令另列大小。未知 payload ABI 不猜测。

## 四个模块

| 模块 | opcode | 实现 |
| --- | --- | --- |
| 渲染目标 | 6 / 8 / 9 | 0–8 个 color attachment、空槽、depth/stencil attachment、解绑、depth-only；RTV clear 和已有 DSV clear |
| 深度及光栅状态 | 1 / 2 / 3 / 4 / 5 / 11 / 14 / 133 / 134 | viewport/scissor 数组、stencil reference、blend factors、清状态、普通拓扑、原 PSO、光栅和 native depth/stencil state |
| 顶点与索引 | 12 / 13 / 132 | 16/32-bit index、buffer offset／完整可访问长度、D3D11 sparse vertex-slot 更新、地址／长度／步长表 |
| 直接绘制 | 20 / 21，配合 131 | 普通 VS/PS 参数、非索引／索引直接绘制及实例化，保留 startVertex/startIndex/startInstance 和 signed baseVertex |

该次四模块实现不含曲面细分，后续已补基础 HS／DS → object/mesh 模拟，见 [tessellation.md](tessellation.md)。GS、原生 mesh 的其他入口、间接命令、MSAA／resolve、非空 SO 等仍未完成。

## 关键 ABI 与实现

- `GraphicsBindings` 只保存本列表的附件尺寸、样本数和索引绑定。原 `RenderState` 继续通过**只解析状态**的 native decoder 更新，不调用旧 Metal 3 encoder。
- opcode 6 的大小为 `align8(56+18*colorCount)`；颜色描述位于 `+0x38`、步长 18；depth 描述位于 `+0x20`，存在标志 `+0x32`，colorCount `+0x34`。从解析后的 `RenderState` 构造 MDE color/depth/stencil 附件，load=`Load`；不把清除硬塞成每次绑定都清屏。
- 颜色记录 `RenderState+0x0C`，depth `+0xA0`，count `+0x9C`。depth/stencil 格式决定是否绑定两个 plane；视图的 mip／slice 偏移交给原 native view 和 MPL 处理。
- 图形 PSO 仍用原 getter `0x1288D4`；depth state 使用 D3D11 native state，非动态模式取原 getter `0x1288F2`。颜色写掩码／混合方式保留在原 PSO 中。
- opcode 12 为 32 字节：native MTLBuffer `+8`，DXGI index format `+24`，byte offset `+28`。MDE 设置 GPU 地址和 `buffer.length-offset`，不是只传当前 draw 的 indexCount 字节。
- opcode 132 为 `16+24*popcount(mask)`，mask `+8`，紧凑 slot 记录从 `+16` 开始；原 decoder `0x10F1B3` 将其展开为 32 个 slot。
- **这个版本用手动顶点 fetch**：原 `SetRenderVertexBuffers`（`0x19599A`）把每个 slot 编成 16 字节 `{uint64 address; uint32 length; uint32 stride;}`，整个表绑定 VS `buffer(6)`。适配器按原 PSO 的 `+0x28C` slot 数和原 RenderState 的 `+0xC8/+0xE8/+0xE0` 字段生成表，通过 MDE `setBytes` 交给其自身暂存机制。不是将每个 D3D VB 直接绑定到同编号 Metal slot。
- opcode 21 为 32 字节：count `+8`，instances `+12`，startIndex `+16`，signed baseVertex `+20`，startInstance `+24`。opcode 20 对应 24 字节的非索引版本。
- viewport/scissor 命令分别为 `align8(12+24*count)` / `align8(12+16*count)`。scissor 在调用 MDE 前按有符号源矩形裁剪到附件边界，避免负坐标变成巨大 unsigned 数。
- 继续保留每提交 native 对象／旧 allocator，使用原队列 residency 和版本退休机制；同步仍为保守全阶段屏障。顶点表的间接 GPU 地址并不等于已实现完整 shader 资源访问追踪。

REA 依据见 `rea-graphics-batch-evidence-20261117.json`。反编译仅作为布局依据，行为由下述 GPU 回读核对。

## 独立测试

在 `d3d11-demo/`：

```sh
./build.sh
./run.sh --seconds 4 --graphics-batch-only --output bridge/graphics-batch-baseline
MTL_DEBUG_LAYER=1 sh bridge/run-graphics-batch.sh
python3 bridge/export-command-table.py
```

测试 `graphics-batch-tests.h` 不依赖游戏，使用真实输入布局及 vertex/index buffers，绑定位置故意选 0、2、5，并包含 prefix、padding、非零 buffer offsets、dummy vertices。

| 已验证项目 | GPU 回读检查 |
| --- | --- |
| R16/R32 index，非零 index offset / startIndex，负 baseVertex | 正确覆盖全屏，不读取 sentinel 索引 |
| 双 color target + depth/stencil | 深度遮挡、scissor 覆盖和第二目标的不同输出 |
| 模板 replace / equal / reference | 比较通过／失败区域正确 |
| 模板写掩码 | 保留原高位，防止只用完整值替换 |
| depth-only pass | 先无颜色写深度，再用 depth-equal 读回颜色 |
| 深度写入关闭 | 近片元不改深度，后续较远但仍通过的片元覆盖正确 |
| 非索引／索引实例化 | 每实例输入及 startInstance，连同 startVertex / startIndex / baseVertex |
| 混合状态 | blend factors 对颜色产生正确结果 |
| viewport / scissor 数组 | 默认 viewport index 0 的输出区域 |
| 有符号 scissor | 负起点及超出附件的边界正确裁剪 |
| MRT 空槽 | slot 0 为空时，SV_Target1 仍写正确的 slot |
| RGBA8 / BGRA8 数组及 mip RTV | 只修改指定 slice/mip，其余子资源保持清除值 |

最终原版与实验版均 `RESULT=PASS`，14 项断言、119,232 次像素检查。实验版确认开启 Metal API Validation，未出现 API 校验错误，16 次提交全部完成回收。

回归也通过：

- 深度／模板 clear：15 次提交全部回收。
- 上传：12 次提交全部回收。
- 纹理复制：9 次提交全部回收。
- compute-only：两轮各 256/256 正确，3 次提交全部回收。
- 完整呈现／resize：475 帧、483 次提交全部回收，退出 0。

证据：`graphics-batch-baseline.log`、`graphics-batch.log`、`graphics-batch-console.log`、`graphics-batch-translation.log`；各回归日志前缀为 `graphics-batch-{depth,upload,copy,compute,presentation}-regression`。

## 当前边界与下一组

- 当前 attachment 仅接受单样本 2D／2DArray，同一绑定的尺寸一致。8 个槽位是实现上限，运行验证到双 MRT／空槽；layered rendering 没有独立覆盖。
- 真实 VB 路径用 opcode 132 验证；通用 opcode 13 已按原 decoder 实现，但本套 D3D11 recorder 未触发它。
- 普通 point/line/triangle 拓扑有分支，测试覆盖 triangle list/strip。多 viewport 的非零 index 输出通常需要额外 shader stage，本轮未覆盖。
- RTV clear 扩展了 slice、浮点／整数格式与 rect 分支；运行测试覆盖 RGBA8／BGRA8、数组／mip，整数 clear／rect 未逐项验证。
- read-only DSV 的写保护组合、所有 cull/fill/depth-bias 组合及其他颜色格式未做穷举。没有宣称整套光栅规范已符合 D3D11。
- 后续 HS／DS 使用 draw 时的 stage 参数重绑定和 object vertex table，未迁移 PSO 编译策略；普通路径的本套回归再次通过。
- 所有 180 槽位只是清单完整；当前含后续 opcode 25 在内的 28 个有限支持 handler，也不表示 28 个完整 API 实现。

**后续同步组已接入：** opcode 25 transition 采用真实、保守的全阶段 MPL 屏障，与 26 一起经过写→读／回写测试。详细范围见 [synchronization.md](synchronization.md)。精确资源／plane 追踪及屏障最小化尚未实现；其他待做模块为 buffer↔texture／resolve、间接命令和查询。

四模块初次测试时 BeastSaga 停在 opcode 25；同步适配后已开启 API Validation 运行 45 秒，无未适配 opcode／Metal 校验错误，由时限主动结束。游戏没有像素回读验证，仍不能声称所有菜单／场景正确或已完全兼容。
