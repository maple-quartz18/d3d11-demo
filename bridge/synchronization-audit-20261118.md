# `compute.m` 屏障与 opcode 25 静态审计

**日期：2026-11-18。范围：只读核对 `compute.m` 显式屏障、D3D11 测试 hazard、当前 SDK stage 定义及 D3DMetal 4.0b3 MDE/MPL 降低路径。没有改代码、重新构建、运行 GPU 测试或 GPU capture。本报告不批准删除／收窄任何屏障。**

## 结论摘要

1. `compute.m` 的 `AllStages=0x1f` 是 **MDE/MPL 自定义的 5-bit stage group mask**，不是 Metal `MTLStages` 原生位掩码。把它照抄成公开 Metal 4 API 参数、或将每一处调用等同于一条立即执行的原生 barrier，都是错误的。
2. MDE 私有 `-[MDECommandList barrierAfterStages:beforeStages:]` 转发到 `MPLCommandList::StageBarrier`，再写入 MPL 的全局 stage-dependency 图。MPL 在 encoder/resource dependency 解析及 replayer backward-barrier pass 中决定实际 encoder 边界；replay 里可生成同队列 queue consumer barrier，条件满足时也生成 encoder-local barrier。此处不是 `compute.m` 每次调用就固定结束一个 encoder。
3. opcode 25 把已解析、已校验的资源状态和 subresource **全部降为**当前位置的 MDE/MPL `0x1f → 0x1f`；其 resource pointer 只做校验、保留和日志，不作为 barrier scope。阶段、access、usage、plane 与旧 producer offset 都没有参与选取更窄的 MPL dependency。
4. `synchronization.md` 记录的 179 个 opcode 25、GPU 回读及 API Validation 通过，证明该保守路径在对应测试中正确；没有证明屏障已最小化或 barrier 的实际 encoder 数量／GPU cost。测试日志同时存在 draw/copy 周围的额外屏障，不能独立归因某一处屏障的必要性。

## 1. 两套 stage mask，不能混用

### D3D11 tracker 的源状态

本 bridge 按 `compute.m:816-823` 读取 `ResourceState`：低 8 位 stage mask，随后 16 位 access mask，最高 8 位 usage。`before`／`after` 用于格式校验和 trace；不是 D3D12 state，也不是 3 字节 MPLBarrierScope。

同步测试的原始转换日志有 179 条：

| 次数 | before → after | 测试中的资源用途 | tracker stage byte |
|---:|---|---|---:|
| 128 | `02000202 → 01000102` | color RT write → SRV sampling | Fragment (`0x02`) → Fragment (`0x02`) |
| 48 | `01000102 → 02000202` | SRV sampling → color RT write | Fragment (`0x02`) → Fragment (`0x02`) |
| 2 | `02000402 → 01000102` | depth/stencil write → SRV sampling | Fragment (`0x02`) → Fragment (`0x02`) |
| 1 | `02000104 → 01000104` | buffer UAV write → SRV read in compute test | Dispatch (`0x04`) → Dispatch (`0x04`) |

同阶段的读写仍是不同 access/usage transition。测试真实路径见 `synchronization-tests.h:81-130,132-175,177-214`；转换矩阵见 `synchronization.md:22-27`。

### MDE/MPL 自定义 stage group → Metal SDK `MTLStages`

本二进制 `ReplayBackwardStageBarrier`（`0x414c8`）将命令中的 5 个内部 group bit 通过静态表 `0x397b28` 转成原生 Metal stage mask。本机 SDK `MTLCommandEncoder.h:42-69` 定义下表右栏：

| `MDE/MPL` 内部位 | 此 4.0b3 replay 映射值 | SDK 对应 |
|---:|---:|---|
| `0x01` | `0x19` | `MTLStageVertex \| MTLStageObject \| MTLStageMesh` |
| `0x02` | `0x06` | `MTLStageFragment \| MTLStageTile` |
| `0x04` | `0x08000000` | `MTLStageDispatch` |
| `0x08` | `0x10000000` | `MTLStageBlit` |
| `0x10` | `0x20000000` | `MTLStageAccelerationStructure` |
| `0x1f` | `0x3800001f` | 上述五组的并集 |

对应证据：原框架 `MDECommandList barrierAfterStages:beforeStages:` `0x3bec` 仅把两个 byte 转发给 `StageBarrier`；`compute.m:183-187` 注明 Compute=`4`、Blit=`8`、All=`0x1f`；replay 映射表 `0x397b28`；当前 SDK enum。Metal SDK 还有 bit 26 ResourceState、bit 30 MachineLearning；当前 MDE/MPL 这个 `AllStages` 并不表示这些阶段。

## 2. MDE/MPL 的 lowering 与编码器／提交边界

反编译链（地址为原框架未加 ASLR 地址）：

```text
compute.m: [MDECommandList barrierAfterStages:beforeStages:]
  → MDE wrapper 0x3bec
  → MPLCommandList::StageBarrier 0x24524
      若 after/source 含内部 Fragment 位 0x02，先 FlushClears
  → MPLCommandList::GlobalBarrierImpl 0x147fc
      将 after/source group 累加到对应 before/consumer group 的依赖状态
  → encoder/resource dependency checks + EmitBarrierDependencies 0x29958
  → MPLCommandReplayer::ResolveBackwardBarriers 0x38476
  → ReplayBackwardStageBarrier 0x414c8
```

- `StageBarrier` 本身没有直接调用原生 Metal encoder 的 barrier selector；`GlobalBarrierImpl` 记录全局 stage 对依赖和 encoder index。MPL 在建立／结束实际 encoder 时分析资源和 barrier 依赖，replayer 另有 backward-barrier / submission-placement pass。故**源码调用点是旧命令流中的逻辑依赖位置，不必然对应一对独立、紧邻的原生 barrier 命令或 encoder split**。
- replay 选中编码器后调用 Metal 4 的 `barrierAfterQueueStages:beforeStages:visibilityOptions:`，visibility argument 为 `1`（本机 `MTL4VisibilityOptionDevice=1`）；条件满足时还编码 `barrierAfterEncoderStages:beforeEncoderStages:visibilityOptions:`。这与当前 SDK `MTL4CommandEncoder.h:48-115` 的 queue-consumer / intra-pass 合约相符。MDE/MPL 还记录并解析 cross-submission stage dependencies（`EmitCrossSubmissionBarriers` `0x3875e`）。没有在本次审计中量过实际 native barrier 数或捕获 GPU trace。
- `StageBarrier` 发现 after/source 中 Fragment 位时调用 `FlushClears`。MDE `clearTexture` 转发 MPL 的 pending-clear 路径；因此 clear 周围 barrier 同时关系到延迟 clear 的 materialization，不能仅按应用层 draw/copy 次数估算。
- 每次 `bridgeEncode` 为旧 D3D11 command-list entry 建一个 MDE list（`compute.m:915-924`），顺序解码并 close（`:1123-1126`）；同一 bridge submission 的 lists 一起交给原 replayer，编码进一个从原队列池 acquire 的 `MTL4CommandBuffer`（`:1129-1149`），随后交还原 worker/queue。这不是每条 opcode 建一个 MTL4 command buffer，也不是独立跨队列协议。
- 几类指令有 MPL 自动资源依赖，和显式 global stage barrier 并存：`beginUsingBuffer` → `BeginUseSubresource`；MPL `CopyBuffer`／`CopyBufferToTexture` 建 blit-stage 资源访问；`Dispatch` 注册 compute 资源访问；render attachment 和 draw 也参与 MPL dependency graph。buffer 自拷贝重叠分支还会在 MPL 内记录 Blit→Blit dependency。自动 tracking 只覆盖 MPL 实际收到的 access declarations；不等同于完整解析所有 shader 间接资源。

## 3. `compute.m` 全局／阶段屏障逐处核对

这里“producer/consumer”描述源 API 命令相邻工作的逻辑角色；All→All 不代表适配器已知道该资源真实访问阶段。

| 源位置 | 调用 | 逻辑 producer → consumer | 本地操作／encoder 关系 | 精度与审计结论 |
|---|---|---|---|---|
| `compute.m:295,310` | clear DSV 前后各 `0x1f→0x1f` | 先前任意 stage → clear；clear → 后续任意 stage | `clearTexture` 是 MPL clear/pending-clear 路径；后 barrier source 含 Fragment，触发 `FlushClears` | 不区分 depth/stencil plane、shader stage 或 subresource access |
| `:352,396` | opcode 17 full texture copy 前后 `0x1f→0x1f` | 任意 prior use → full copy；copy → 后续任意 use | MDE/MPL texture-copy；MPL 管理 copy encoder/resource deps | 整资源同步，不按 source/destination mip/slice 细化 |
| `:386,396` | opcode 17 region copy 前及共用 post barrier `0x1f→0x1f` | 同上 | 区域、mip/slice/plane 参数给 copy operation；barrier 本身未携带这些范围 | region validation 不等于 range-scoped barrier |
| `:472,516` | opcode 135 buffer update 前；所有成功 upload 共用 post barrier | prior use → buffer copy；copy/write → later use | staging-buffer → destination，经 MPL blit/copy 资源登记 | buffer range 经边界校验，但 barrier 仍 All→All |
| `:507,516` | opcode 135 texture update 前；共用 post barrier | prior use → buffer-to-texture copy；copy/write → later use | MDE `copyFromBuffer...toTexture:`，MPL 按 blit access 处理 | mip/slice/box/pitch 校验，不映射到窄 stage/plane barrier |
| `:620` | opcode 8 RTV clear 前 `0x1f→0x1f` | 任意 prior use → RTV clear | MPL `clearTexture` 可延迟 materialize；本函数没有紧随的显式 after barrier | 测试场景随后绘制，draw 前 `:774` 再 barrier/flush；本次未单测“单独 RTV clear 后 close” |
| `:774` | 每个非零 draw 前 `0x1f→0x1f` | 任意 prior use → draw 的附件、索引及 shader resource consumers | MDE render/mesh 命令；MPL 自动登记 attachment/显式 `beginUsingBuffer`；stage mask 比实际 draw 更宽 | 高覆盖面；不是从该 draw reflection 算出的最小 consumer set |
| `:802` | 每个 draw 后 `0x03→0x1f` | render producer groups（内部 vertex/object/mesh 与 fragment/tile）→任意后续 stage | MPL 记录 global stage dependency；可能跨 MPL encoder 边界 materialize | 比 `:774` 的 producer 面窄，但仍是所有内部 consumers；非资源特定 |
| `:854` | opcode 25 `0x1f→0x1f` | payload `before` state → `after` state 的逻辑转换 | 位于当前旧命令流位置；保留 resource；MDE/MPL 只收到 global stage masks | payload 资源、subresource、access/usage 未传入 MPL barrier scope；全队列 group 依赖 |
| `:1032` | opcode 26：仅源 `before` byte 非零时 `0x1f→0x1f` | 声明的 internal before/after → internal work | decoder 验证两 mask，但降低时使用固定 All→All；源为 0 遵循 no-op | `after` mask 未用于收窄实际 stage scope |
| `:1095` | dispatch 后 `0x04→0x1f` | compute/Dispatch 写入 → 后续任意 stage | 前面 `:1093` 将 tracked buffers 以 compute+Write 登记，`:1094` dispatch；MPL 同时有资源依赖 | 全表中最明确的 producer stage；consumer 仍过宽 |

符号定义：`compute.m:185-187` 的 `ComputeStage=4`、`AllStages=0x1f`、read/write access constants；graphics shader-argument buffers 和 index buffers 当前用内部 mask `3`（`:657,691,781,1082`）。

### 并非显式全局 barrier 的 MDE/MPL 路径

- opcode 16 buffer copy（`:1098-1106`）周围没有 `barrierAfterStages`；REA 对 `MDECommandList copyFromBuffer`／`MPLCommandList::CopyBuffer` 的反编译显示它自行登记 source/read、destination/write 及 Blit encoder 资源依赖，并仅在同一 source buffer 区域重叠时加 Blit→Blit internal dependency。
- opcode 10 UAV buffer clear（`:1035-1048`）经 MDE `fillBuffer`→MPL `ClearBuffer`；现有代码没有单独的 All→All 调用。Dispatch 测试的具体写资源另经 `beginUsingBuffer` 登记。不能把所有 GPU 命令笼统地称为“外面包了两个全屏 barrier”。
- MDE `beginUsingBuffer`、attachments、copy 和 dispatch 的 tracked access 与 StageBarrier 是两套互补输入。Resource registry 不保证能枚举 shader 中所有间接资源；这是未实现全资源追踪的限制。

## 4. Opcode 25：实际 state 与当前降级的差别

`transitionBarrier()` (`compute.m:805-857`) 对 type、48-byte ABI、state encoding 和 texture subresource 做检查；texture 读取 mip/slice 并保留原资源至提交完成。然后只调用一次：

```objc
[list barrierAfterStages:AllStages beforeStages:AllStages];
```

REA 对原 decoder `EncodeTransitionBarrier` `0x1475b7` 确认 `BarrierOption=0`（非 begin/end split）；D3D11 recorder 中 producer-position 是旧 encoder 的 scheduling hint。bridge 将它保留到日志，不据此把屏障反向移动。传给 MDE 的 stage mask 不含 resource ID、subresource 或 plane；before/after state bytes只用于校验／日志，MPL 不会从这四个 state 字自动求出 precision stage/access mapping。

旧同步测试 179 条 transition 的 state 频数（详见 `synchronization-translation.log`）：

| before→after | count | 逻辑 hazard |
|---|---:|---|
| `02000202 → 01000102` | 128 | color RT write→SRV read |
| `01000102 → 02000202` | 48 | SRV read→color RT write |
| `02000402 → 01000102` | 2 | depth/stencil write→SRV read |
| `02000104 → 01000104` | 1 | compute buffer write→compute SRV read |

stage byte 表明以上前三类在 D3DM tracker 中归 Fragment (`0x02`)，最后一类归 Compute (`0x04`)。这些阶段来自已触发测试，不代表尚未运行的所有游戏 shader／resource combinations。最终每次 transition 实际都抬升到 MPL `AllStages`。

## 5. 原测试能证明什么、不能证明什么

- 已有运行证据：真实 D3D11 hazard tracker 触发 179 条 opcode 25（178 texture、1 buffer），388,096 pixel checks + 256 buffer values 通过；API Validation 开启且无报错；53 次提交在那轮测试中全部回收。原始说明见 `synchronization.md:43-64`，对应 `synchronization-translation.log`。
- workload：24 轮 render-write → SRV-read → render-write，Map 延迟到回读阶段；mip0/slice0 与 mip1/slice2；depth/stencil clear→SRV read；compute UAV-write→SRV-read，再 GPU 回读。
- 上述是之前保守同步版本的结果，本审计未重新运行测试。额外的 draw/copy barriers、MPL自动资源依赖及相同 encoder 的 pass 结构都可能影响结果；PASS 不能证明 opcode25 单独必要、可删、可收窄，或最小 barrier set。
- TBDR 约束（本机 Apple M6）：tile 内 fragment 无全屏跨 tile 次序。`MTL4CommandEncoder.h:48-115` 区分 queue-level producer/consumer 与 encoder-local barrier；不应将 render fragment 的读写依赖机械替换成 encoder-local Fragment barrier。当前 MPL 会按其 encoder graph lowering；本审计无 GPU capture 来核对具体 pass/load-store 行为。
- **未验证：**真实游戏全资源／shader reflection trace、所有 alias/view/plane、跨队列生产者、MSAA、多个并发 D3D11 contexts、实际 MTL4 barrier 数量和 GPU duration、删除任何单点屏障后的 output correctness。

## 6. 审计判断与安全下一步

1. 优先调查 `:774/:802` 每 draw global barriers 和 opcode25 global transition 是否在特定真实 hazard 下被 MPL resource tracking / encoder graph 覆盖；不能同时假定覆盖或重复。
2. 每次候选优化只改变一个 barrier family；保留 producer/consumer encoder 位置、visibility/clear semantics 和资源 retirement；用同一个 GPU 回读矩阵＋API Validation，再加差异前后的 native GPU frame trace / encoder counts。
3. opcode25 精确化前，建立 resource/subresource → last-writer stage/access → next-reader stage/access 状态表，确认 D3D11 tracker state packing 以及 MPL access/encoder indices；`before/after` state 不可直接当作公开 `MTLStages`。
4. 除非有证据，不将当前 MDE/MPL global stage barrier 降级为 Metal 3 `MTLCommandEncoder` barrier；两者编码模型、位置与同步 scope 不同。

证据：

- 原码：`bridge/compute.m:185-187,295-310,352-396,472-516,620-635,657-663,774-802,805-857,1029-1033,1090-1106,1120-1169`。
- SDK：`MTLCommandEncoder.h:42-69`（native `MTLStages`），`MTL4CommandEncoder.h:48-115`（queue/intra barriers、visibility）。
- REA：`rea-sync-audit-20261118.json`、`rea-sync-audit-20261118-followup.json`；原安装框架 SHA-256 `a64950e8324cec32c9a442daa1fafd03823bd199fdd84fee5c73679b5fe86660`。
- 旧运行回读：`synchronization.md` 和 `synchronization-translation.log`；未在本审计中重跑。
