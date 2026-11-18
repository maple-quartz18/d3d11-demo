# opcode 25：D3D11 transition barrier

**2026-11-17：已接入保守、真实的 MPL 全阶段屏障。独立原版／实验回读通过，BeastSaga 开启 API Validation 运行 45 秒未遇到未适配 opcode 或 Metal 校验错误，随后由测试时限主动结束。**

不是完整资源状态优化器，也不是游戏所有场景兼容性的证明。

## 命令 ABI

原 decoder `0x1475B7` 及其反汇编确认命令为 48 字节：

| 偏移 | 字段 |
| --- | --- |
| `+8` | D3DMResourceType，当前支持 1 texture、2 buffer |
| `+0x10` | native MTLTexture／MTLBuffer |
| `+0x18` | Subresource.index，或 `UINT32_MAX` |
| `+0x20` | packed ResourceState before |
| `+0x24` | packed ResourceState after |
| `+0x28` | 旧 recorder 的 producer 命令位置提示 |

原调用把 `BarrierOption` 固定传 0；不是 begin/end split barrier。ResourceState 为 stage byte、16-bit access mask、usage byte；不能当作 D3D12_RESOURCE_STATES，更不能直接 memcpy 到 3 字节的 MPLBarrierScope。

实测出现的 before→after 原生状态字包括：

- `02000202 → 01000102`：颜色写入→采样。
- `01000102 → 02000202`：采样→再次颜色写入。
- `02000402 → 01000102`：深度／模板写入→采样。
- `02000104 → 01000104`：buffer compute 写入→compute 读取。

## 当前转换策略

1. 校验命令大小、资源类型、stage／usage／access 编码和子资源范围。
2. 保留 native 资源直到原提交完成；不创建额外 Metal 3 encoder。
3. 在**当前命令位置**调用 MDE `barrierAfterStages:0x1F beforeStages:0x1F`。这是实际 MPL 依赖，不是忽略命令。
4. `StageBarrier`（`0x24524`）在 source 含 fragment 时先 flush pending clears，再进入原 `GlobalBarrierImpl`（`0x147FC`）；encoder 与跨提交依赖继续由 MPL／原队列生成。
5. 不使用 producer 位置提示把屏障向前移动。该字段是旧编码器的调度优化坐标，不是 GPU fence 值；在当前位置发更强的屏障保留顺序，但会降低并行度。

### 2026-11-18 code-level lowering 说明

只读审计补充见 [synchronization-audit-20261118.md](synchronization-audit-20261118.md)。`compute.m` 记录的是 MDE/MPL **内部 stage groups**，`AllStages=0x1f` 不是公开 `MTLStages` 原生值。私有 MDE wrapper 转发到 `MPLCommandList::StageBarrier`，MPL 累积全局 stage dependencies，经过 encoder/resource dependency 与 backward-barrier resolve 后再由 replayer 生成 Metal 4 queue/intra-encoder barrier。因而一处源码调用不等于一条独立原生 barrier 或固定 encoder split。

该审计仅解释调用点、测试 workload 与已知 lowering；没有缩窄 barrier，也没有重新跑原有回读测试或 GPU capture。

当前不是逐资源／逐 plane 的精确屏障：子资源信息用于验证和日志，实际同步扩大到全部资源／阶段。depth/stencil 日志的 `planes=6` 是保守包含两平面的元数据，不是声称已建立精确 plane 访问表。已有每次 draw／copy 的保守屏障也继续存在。

原 D3D11 tracker 对测试的 3 mip × 3 slice 深度资源记录 `sub=4`，对应 mip 1／slice 1。不能套用原 encoder **API=2 附件优化分支**的 D32S8 index 右移；本 hook 消费的是 API=1 的 D3D11 命令。

opcode 26 同样校验 stage mask，source stage 为 0 时遵循原 decoder 的无操作语义，其余仍使用保守屏障。没有引入跳过 25 的开关，也没有 Metal 3 回退。

## 独立验证

在 `d3d11-demo/`：

```sh
./build.sh
./run.sh --seconds 4 --synchronization-only --output bridge/synchronization-baseline
MTL_DEBUG_LAYER=1 sh bridge/run-synchronization.sh
```

`synchronization-tests.h` 使用真实 D3D11 hazard tracker，不注入伪造 opcode：

| 测试 | 检查 |
| --- | --- |
| render→SRV→render ping-pong | 每组 24 轮，全部排队后才 Map，验证连续写／读／回写及快照不被后来写入破坏 |
| mip／slice | 分别选 mip 0/slice 0 与 mip 1/slice 2，检查其他所有子资源仍保持初始值 |
| depth/stencil→SRV | 单独清 depth 后 stencil 仍为 173，并由 shader 读取两平面 |
| buffer UAV→SRV→UAV | 两个 kernel 连续执行，回读全部 256 项 |

原版与实验版均退出 0：**388,096 次像素检查 + 256 个 buffer 值全部正确**。实验版触发 179 次 opcode 25（178 texture、1 buffer），包含 2 次深度资源转换；53 次提交全部回收，确认 API Validation 已启用且无报错。

由于原适配器在 draw／copy 周围也有保守屏障，这些结果证明转换分支被真实执行并产生正确 GPU 输出，**不证明已找到最少必要屏障，或已验证精确的逐 plane 屏障映射**。

回归全部通过：

- 四模块图形：16 次提交全部回收。
- 深度 clear：15 次。
- 上传：12 次。
- 复制：9 次。
- compute-only：3 次，两轮各 256/256 正确。
- 完整呈现／resize：484 帧、492 次提交全部回收，退出 0。

日志：`synchronization-baseline.log`、`synchronization.log`、`synchronization-console.log`、`synchronization-translation.log`；回归前缀 `synchronization-{graphics,depth,upload,copy,compute,presentation}-regression`。

## BeastSaga 与边界

最新游戏日志前缀 `beastsaga-synchronization-`。45 秒内记录 4,454 次 transition、98,581 次 draw、13,561 次 MPL 编码成功，无 bridge FAIL 或 Metal API 校验错误。到时主动终止，存在 3 个尚未完成的批次，不能称为正常退出／全部回收，也不把这些数字当 FPS。

未做游戏画面回读或菜单／实际场景交互验证。Unity 的 `ArgumentNullException`、`DontDestroyOnLoad` 和日期解析消息仍存在；未跑原版游戏对照，原因未确定。

当前限同队列普通 texture／buffer、已知编码及单样本纹理；其他资源类型、未知状态、MSAA 明确拒绝。尚未优化屏障范围／producer 移动、完整别名与跨队列协议、所有 plane／view 组合、间接资源追踪。

REA 证据：`rea-synchronization-evidence-20261117.json`，包括原 25/26 decoder、旧 transition helper、MPL Stage/GlobalBarrier 机制和跨提交处理。旧 transition helper 的反编译存在坏指令／控制流限制，因此 ABI 同时以小 decoder 的反汇编和运行回读交叉核对。
