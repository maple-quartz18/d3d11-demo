# D3DMetal 4.0b3 完整旧命令表

由 `export-command-table.py` 从安装目录原框架只读导出。SHA-256：`a64950e8324cec32c9a442daa1fafd03823bd199fdd84fee5c73679b5fe86660`。

`EncodeCommandMap` 位于 `0x52D980`，共 **180 个槽位**。包含共用 native 命令、D3D12/bundle 和 D3D11 deferred recorder，不能将其误称为 180 条待适配的 D3D11 GPU 命令。

“有限支持”仅表示 bridge 有对应分支；参数、格式及功能边界见 `README.md` 和 `graphics-batch.md`。未适配命令不跳过、不回退。
本表的完整性是全部槽位的地址／符号清单；不是宣称已解析所有 180 个命令的 payload ABI。未知大小明确记为“未解析”。

| opcode | 原 decoder 地址 | 符号 | 类别 | bridge | 命令字节数 | 范围 |
| --- | --- | --- | --- | --- | --- | --- |
| 0 | `0x141A07` | `EncodeEmpty(void*, void*)` | 共用 native 命令 | 有限支持 | 8 | 空命令 |
| 1 | `0x141A08` | `EncodeRSSetViewports(void*, void*)` | 共用 native 命令 | 有限支持 | align8(12+24*count) | viewport 数组 |
| 2 | `0x141A0D` | `EncodeRSSetScissorRects(void*, void*)` | 共用 native 命令 | 有限支持 | align8(12+16*count) | scissor 数组 |
| 3 | `0x141A12` | `EncodeOMSetStencilRef(void*, void*)` | 共用 native 命令 | 有限支持 | 16 | stencil reference |
| 4 | `0x141A24` | `EncodeOMSetBlendFactor(void*, void*)` | 共用 native 命令 | 有限支持 | 24 | blend factors |
| 5 | `0x141A3F` | `EncodeClearState(void*, void*)` | 共用 native 命令 | 有限支持 | 24 | 状态重置／保留附件 |
| 6 | `0x141A44` | `EncodeOMSetRenderTargets(void*, void*)` | 共用 native 命令 | 有限支持 | align8(56+18*colorCount) | 颜色 MRT／深度／模板附件 |
| 7 | `0x141A49` | `EncodeSOSetTargets(void*, void*)` | 共用 native 命令 | 有限支持 | 16+32*count；bridge 仅 count=4 | 仅空 SO 绑定 |
| 8 | `0x141A4E` | `EncodeClearRenderTargetView(void*, void*)` | 共用 native 命令 | 有限支持 | 48+16*rectCount | 颜色 RTV clear |
| 9 | `0x141A53` | `EncodeClearDepthStencilView(void*, void*)` | 共用 native 命令 | 有限支持 | 40+16*rectCount | 单样本深度／模板 clear |
| 10 | `0x141A58` | `EncodeClearUnorderedAccessView(void*, void*)` | 共用 native 命令 | 有限支持 | 64 | 同值 buffer UAV clear |
| 11 | `0x141A5D` | `EncodeIASetPrimitiveTopology(void*, void*)` | 共用 native 命令 | 有限支持 | 16 | 普通拓扑／HS-DS patch list（细分验证至3/4控制点） |
| 12 | `0x141A75` | `EncodeIASetIndexBuffer(void*, void*)` | 共用 native 命令 | 有限支持 | 32 | 16/32-bit index buffer |
| 13 | `0x141A7A` | `EncodeIASetVertexBuffers(void*, void*)` | 共用 native 命令 | 有限支持 | 16+24*count | 通用 vertex 描述记录 |
| 14 | `0x141A7F` | `EncodeSetGraphicsPipelineState(void*, void*)` | 共用 native 命令 | 有限支持 | 24 | 普通 VS/PS 或无GS的HS/DS mesh模拟PSO |
| 15 | `0x141A84` | `EncodeSetComputePipelineState(void*, void*)` | 共用 native 命令 | 有限支持 | 24 | 普通 compute PSO |
| 16 | `0x141AAE` | `EncodeCopyBufferRegion(void*, void*)` | 共用 native 命令 | 有限支持 | 48 | buffer copy |
| 17 | `0x141AB3` | `EncodeCopyTextureRegion(void*, void*)` | 共用 native 命令 | 有限支持 | 104 | 纹理复制及窄范围深度整纹理回读 |
| 18 | `0x141AB8` | `EncodeCopyBufferTextureRegion(void*, void*)` | 共用 native 命令 | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 19 | `0x141ABD` | `EncodeCopyD24BufferTexture(void*, void*)` | 共用 native 命令 | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 20 | `0x141AC2` | `EncodeDrawInstanced(void*, void*)` | 共用 native 命令 | 有限支持 | 24 | 普通／HS-DS 非索引直接实例化 |
| 21 | `0x141AC7` | `EncodeDrawIndexedInstanced(void*, void*)` | 共用 native 命令 | 有限支持 | 32 | 普通／HS-DS 索引直接实例化，含 signed baseVertex |
| 22 | `0x141ACC` | `EncodeDispatch(void*, void*)` | 共用 native 命令 | 有限支持 | 24 | 已跟踪 UAV 的直接 dispatch |
| 23 | `0x141AD1` | `EncodeResolveSubresource(void*, void*)` | 共用 native 命令 | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 24 | `0x141AD6` | `EncodeOcclusionQuery(void*, void*)` | 共用 native 命令 | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 25 | `0x141ADB` | `EncodeTransitionBarrier(void*, void*)` | 共用 native 命令 | 有限支持 | 48 | texture/buffer transition → 保守 MPL 全阶段屏障 |
| 26 | `0x141AE0` | `EncodeInternalBarrier(void*, void*)` | 共用 native 命令 | 有限支持 | 16 | 保守内部屏障 |
| 27 | `0x141AF4` | `EncodePatchIndirectCommands(void*, void*)` | 共用 native 命令 | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 28 | `0x141AF9` | `EncodeDrawInstancedIndirect(void*, void*)` | 共用 native 命令 | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 29 | `0x141AFE` | `EncodeDrawIndexedInstancedIndirect(void*, void*)` | 共用 native 命令 | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 30 | `0x141B03` | `EncodeDispatchIndirect(void*, void*)` | 共用 native 命令 | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 31 | `0x141B08` | `EncodeFillTexture(void*, void*)` | 共用 native 命令 | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 32 | `0x141B0D` | `EncodeFillBuffer(void*, void*)` | 共用 native 命令 | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 33 | `0x141B12` | `EncodeResolveOcclusionQuery(void*, void*)` | 共用 native 命令 | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 34 | `0x141B41` | `EncodeBreadcrumb(void*, void*)` | 共用 native 命令 | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 35 | `0x141B42` | `EncodeOMSetDepthBounds(void*, void*)` | 共用 native 命令 | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 36 | `0x141B58` | `EncodeTemporallyScaleMTLFX(void*, void*)` | 共用 native 命令 | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 37 | `0x141B5D` | `EncodeSpatiallyScaleMTLFX(void*, void*)` | 共用 native 命令 | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 38 | `0x141B62` | `EncodeInterpolateFrameMTLFX(void*, void*)` | 共用 native 命令 | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 39 | `0x141B67` | `EncodeDenoiseMTLFX(void*, void*)` | 共用 native 命令 | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 40 | `0x17303D` | `EncodeSetDescriptorHeaps(void*, void*)` | D3D12 native 命令 | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 41 | `0x172FCD` | `EncodeSetGraphicsRootSignature(void*, void*)` | D3D12 native 命令 | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 42 | `0x17300B` | `EncodeSetComputeRootSignature(void*, void*)` | D3D12 native 命令 | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 43 | `0x1730CF` | `EncodeResourceBarrier(void*, void*)` | D3D12 native 命令 | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 44 | `0x173CE0` | `EncodeResolveSubresourceRegion(void*, void*)` | D3D12 native 命令 | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 45 | `0x174761` | `EncodeSetPipelineStateRaytracingStateObject(void*, void*)` | D3D12 native 命令 | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 46 | `0x17477B` | `EncodeBuildRaytracingAccelerationStructureInitialiseBVH(void*, void*)` | D3D12 native 命令 | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 47 | `0x174ACC` | `EncodeBuildRaytracingAccelerationStructureInstanceContributionMapping(void*, void*)` | D3D12 native 命令 | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 48 | `0x174DC2` | `EncodeBuildRaytracingAccelerationStructureInstanceDescriptorMapping(void*, void*)` | D3D12 native 命令 | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 49 | `0x175541` | `EncodeBuildRaytracingAccelerationStructureGeometryTransform(void*, void*)` | D3D12 native 命令 | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 50 | `0x17581B` | `EncodeBuildRaytracingAccelerationStructureBuild(void*, void*)` | D3D12 native 命令 | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 51 | `0x175E26` | `EncodeBuildRaytracingAccelerationStructureCopySizes(void*, void*)` | D3D12 native 命令 | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 52 | `0x176318` | `EncodeEmitRaytracingAccelerationStructurePostbuildInfo(void*, void*)` | D3D12 native 命令 | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 53 | `0x1767B8` | `EncodeSerializeRaytracingAccelerationStructure(void*, void*)` | D3D12 native 命令 | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 54 | `0x1773AF` | `EncodeCopyRaytracingAccelerationStructure(void*, void*)` | D3D12 native 命令 | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 55 | `0x1778DE` | `EncodeDispatchMesh(void*, void*)` | D3D12 native 命令 | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 56 | `0x177A55` | `EncodeDispatchRays(void*, void*)` | D3D12 native 命令 | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 57 | `0x17856D` | `EncodeSetSamplePositions(void*, void*)` | D3D12 native 命令 | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 58 | `0x1785FD` | `EncodeWriteBufferImmediate(void*, void*)` | D3D12 native 命令 | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 59 | `0x1787C8` | `EncodeExecuteIndirectSetup(void*, void*)` | D3D12 native 命令 | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 60 | `0x179AB0` | `EncodeExecuteIndirect(void*, void*)` | D3D12 native 命令 | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 61 | `0x17AE5E` | `EncodeDispatchRaysExecuteIndirect(void*, void*)` | D3D12 native 命令 | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 62 | `0x178507` | `EncodeDispatchGraph(void*, void*)` | D3D12 native 命令 | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 63 | `0x5BEFB` | `EncodeBundledBeginEvent(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 64 | `0x5BE47` | `EncodeBundledBeginQuery(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 65 | `0x5BD45` | `EncodeBundledClearDepthStencilView(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 66 | `0x5BD7F` | `EncodeBundledClearRenderTargetView(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 67 | `0x5B8C3` | `EncodeBundledClearState(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 68 | `0x5BDE4` | `EncodeBundledClearUnorderedAccessViewFloat(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 69 | `0x5BDA9` | `EncodeBundledClearUnorderedAccessViewUint(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 70 | `0x5B945` | `EncodeBundledCopyBufferRegion(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 71 | `0x5B9B1` | `EncodeBundledCopyResource(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 72 | `0x5B96C` | `EncodeBundledCopyTextureRegion(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 73 | `0x5B9CB` | `EncodeBundledCopyTiles(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 74 | `0x5BE1F` | `EncodeBundledDiscardResource(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 75 | `0x5B928` | `EncodeBundledDispatch(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 76 | `0x5B8FD` | `EncodeBundledDrawIndexedInstanced(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 77 | `0x5B8D9` | `EncodeBundledDrawInstanced(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 78 | `0x5BF1B` | `EncodeBundledEndEvent(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 79 | `0x5BE68` | `EncodeBundledEndQuery(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 80 | `0x5BF30` | `EncodeBundledExecuteIndirect(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 81 | `0x5BC91` | `EncodeBundledIASetIndexBuffer(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 82 | `0x5BA25` | `EncodeBundledIASetPrimitiveTopology(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 83 | `0x5BCB4` | `EncodeBundledIASetVertexBuffers(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 84 | `0x5BA6F` | `EncodeBundledOMSetBlendFactor(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 85 | `0x5BD0A` | `EncodeBundledOMSetRenderTargets(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 86 | `0x5BA88` | `EncodeBundledOMSetStencilRef(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 87 | `0x5BE89` | `EncodeBundledResolveQueryData(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 88 | `0x5B9F9` | `EncodeBundledResolveSubresource(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 89 | `0x5BAB9` | `EncodeBundledResourceBarrier(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 90 | `0x5BA53` | `EncodeBundledRSSetScissorRects(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 91 | `0x5BA3A` | `EncodeBundledRSSetViewports(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 92 | `0x5BB5B` | `EncodeBundledSetComputeRoot32BitConstant(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 93 | `0x5BB9B` | `EncodeBundledSetComputeRoot32BitConstants(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 94 | `0x5BBE9` | `EncodeBundledSetComputeRootConstantBufferView(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 95 | `0x5BB23` | `EncodeBundledSetComputeRootDescriptorTable(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 96 | `0x5BC21` | `EncodeBundledSetComputeRootShaderResourceView(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 97 | `0x5BAF1` | `EncodeBundledSetComputeRootSignature(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 98 | `0x5BC59` | `EncodeBundledSetComputeRootUnorderedAccessView(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 99 | `0x5BAD5` | `EncodeBundledSetDescriptorHeaps(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 100 | `0x5BB7B` | `EncodeBundledSetGraphicsRoot32BitConstant(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 101 | `0x5BBC2` | `EncodeBundledSetGraphicsRoot32BitConstants(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 102 | `0x5BC05` | `EncodeBundledSetGraphicsRootConstantBufferView(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 103 | `0x5BB3F` | `EncodeBundledSetGraphicsRootDescriptorTable(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 104 | `0x5BC3D` | `EncodeBundledSetGraphicsRootShaderResourceView(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 105 | `0x5BB0A` | `EncodeBundledSetGraphicsRootSignature(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 106 | `0x5BC75` | `EncodeBundledSetGraphicsRootUnorderedAccessView(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 107 | `0x5BEDB` | `EncodeBundledSetMarker(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 108 | `0x5BAA0` | `EncodeBundledSetPipelineState(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 109 | `0x5BEBA` | `EncodeBundledSetPredication(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 110 | `0x5BCDF` | `EncodeBundledSOSetTargets(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 111 | `0x5BF63` | `EncodeBundledAtomicCopyBufferUINT(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 112 | `0x5BF68` | `EncodeBundledAtomicCopyBufferUINT64(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 113 | `0x5BF6D` | `EncodeBundledOMSetDepthBounds(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 114 | `0x5BFAC` | `EncodeBundledResolveSubresourceRegion(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 115 | `0x5BF8C` | `EncodeBundledSetSamplePositions(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 116 | `0x5BFB1` | `EncodeBundledSetViewInstanceMask(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 117 | `0x5BFC9` | `EncodeBundledWriteBufferImmediate(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 118 | `0x5BFCE` | `EncodeBundledSetProtectedResourceSession(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 119 | `0x5BFE7` | `EncodeBundledBeginRenderPass(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 120 | `0x5C091` | `EncodeBundledBuildRaytracingAccelerationStructure(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 121 | `0x5C0D3` | `EncodeBundledCopyRaytracingAccelerationStructure(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 122 | `0x5C10D` | `EncodeBundledDispatchRays(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 123 | `0x5C0B2` | `EncodeBundledEmitRaytracingAccelerationStructurePostbuildInfo(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 124 | `0x5C02C` | `EncodeBundledEndRenderPass(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 125 | `0x5C069` | `EncodeBundledExecuteMetaCommand(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 126 | `0x5C041` | `EncodeBundledInitializeMetaCommand(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 127 | `0x5C0F4` | `EncodeBundledSetPipelineState1(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 128 | `0x5C126` | `EncodeBundledRSSetShadingRate(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 129 | `0x5C14D` | `EncodeBundledRSSetShadingRateImage(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 130 | `0x5C166` | `EncodeBundledDispatchMesh(void*, void*)` | D3D12 bundle recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 131 | `0x10F11E` | `EncodeSetStageArguments(void*, void*)` | D3D11 native 命令 | 有限支持 | 32 | VS/HS/DS/PS/CS 参数缓冲区，draw时映射stage |
| 132 | `0x10F1AE` | `EncodeSetVertexBuffers(void*, void*)` | D3D11 native 命令 | 有限支持 | 16+24*popcount(mask) | D3D11 vertex table |
| 133 | `0x10F219` | `EncodeRSSetState(void*, void*)` | D3D11 native 命令 | 有限支持 | 16 | D3D11 raster state |
| 134 | `0x10F2CC` | `EncodeOMSetDepthStencilState(void*, void*)` | D3D11 native 命令 | 有限支持 | 24 | D3D11 depth/stencil state |
| 135 | `0x10F336` | `EncodeUpdateSubresource(void*, void*)` | D3D11 native 命令 | 有限支持 | 88 | 颜色／BC／buffer 上传 |
| 136 | `0x10F566` | `EncodeGenerateMips(void*, void*)` | D3D11 native 命令 | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 137 | `0x181A80` | `EncodeDeferredSetShader(void*, void*)` | D3D11 deferred recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 138 | `0x181A9E` | `EncodeDeferredIASetInputLayout(void*, void*)` | D3D11 deferred recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 139 | `0x181AC8` | `EncodeDeferredSetConstantBuffers(void*, void*)` | D3D11 deferred recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 140 | `0x181B18` | `EncodeDeferredSetShaderResources(void*, void*)` | D3D11 deferred recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 141 | `0x181B42` | `EncodeDeferredCSSetUnorderedAccessViews(void*, void*)` | D3D11 deferred recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 142 | `0x181BA8` | `EncodeDeferredSetSamplers(void*, void*)` | D3D11 deferred recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 143 | `0x181BD2` | `EncodeDeferredMap(void*, void*)` | D3D11 deferred recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 144 | `0x181C5E` | `EncodeDeferredUnmap(void*, void*)` | D3D11 deferred recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 145 | `0x181C90` | `EncodeDeferredDrawInstanced(void*, void*)` | D3D11 deferred recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 146 | `0x181CD6` | `EncodeDeferredDrawIndexedInstanced(void*, void*)` | D3D11 deferred recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 147 | `0x181D2A` | `EncodeDeferredDispatch(void*, void*)` | D3D11 deferred recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 148 | `0x181D62` | `EncodeDeferredDrawInstancedIndirect(void*, void*)` | D3D11 deferred recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 149 | `0x181D94` | `EncodeDeferredDrawIndexedInstancedIndirect(void*, void*)` | D3D11 deferred recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 150 | `0x181DC6` | `EncodeDeferredDispatchIndirect(void*, void*)` | D3D11 deferred recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 151 | `0x181DF8` | `EncodeDeferredClearRenderTargetView(void*, void*)` | D3D11 deferred recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 152 | `0x181E2A` | `EncodeDeferredClearDepthStencilView(void*, void*)` | D3D11 deferred recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 153 | `0x181E74` | `EncodeDeferredClearUnorderedAccessViewUint(void*, void*)` | D3D11 deferred recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 154 | `0x181EA6` | `EncodeDeferredClearUnorderedAccessViewFloat(void*, void*)` | D3D11 deferred recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 155 | `0x181ED8` | `EncodeDeferredOMSetRenderTargets(void*, void*)` | D3D11 deferred recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 156 | `0x181F10` | `EncodeDeferredOMSetUnorderedAccessViews(void*, void*)` | D3D11 deferred recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 157 | `0x181F8A` | `EncodeDeferredRSSetViewports(void*, void*)` | D3D11 deferred recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 158 | `0x181FBA` | `EncodeDeferredRSSetScissorRects(void*, void*)` | D3D11 deferred recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 159 | `0x181FEA` | `EncodeDeferredRSSetState(void*, void*)` | D3D11 deferred recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 160 | `0x182014` | `EncodeDeferredOMSetBlendState(void*, void*)` | D3D11 deferred recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 161 | `0x18204E` | `EncodeDeferredOMSetDepthStencilState(void*, void*)` | D3D11 deferred recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 162 | `0x182080` | `EncodeDeferredIASetVertexBuffers(void*, void*)` | D3D11 deferred recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 163 | `0x1820E8` | `EncodeDeferredIASetIndexBuffer(void*, void*)` | D3D11 deferred recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 164 | `0x182122` | `EncodeDeferredIASetPrimitiveTopology(void*, void*)` | D3D11 deferred recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 165 | `0x18214A` | `EncodeDeferredCopySubresourceRegion(void*, void*)` | D3D11 deferred recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 166 | `0x1821A6` | `EncodeDeferredCopyResource(void*, void*)` | D3D11 deferred recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 167 | `0x1821D8` | `EncodeDeferredUpdateSubresource(void*, void*)` | D3D11 deferred recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 168 | `0x182268` | `EncodeDeferredBegin(void*, void*)` | D3D11 deferred recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 169 | `0x182292` | `EncodeDeferredEnd(void*, void*)` | D3D11 deferred recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 170 | `0x1822BC` | `EncodeDeferredSOSetTargets(void*, void*)` | D3D11 deferred recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 171 | `0x1822FC` | `EncodeDeferredSetPredication(void*, void*)` | D3D11 deferred recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 172 | `0x18232E` | `EncodeDeferredCopyStructureCount(void*, void*)` | D3D11 deferred recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 173 | `0x182368` | `EncodeDeferredGenerateMips(void*, void*)` | D3D11 deferred recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 174 | `0x182392` | `EncodeDeferredResolveSubresource(void*, void*)` | D3D11 deferred recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 175 | `0x1823E8` | `EncodeDeferredSignal(void*, void*)` | D3D11 deferred recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 176 | `0x182474` | `EncodeDeferredWait(void*, void*)` | D3D11 deferred recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 177 | `0x1824FC` | `EncodeDeferredBeginUAVOverlap(void*, void*)` | D3D11 deferred recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 178 | `0x182506` | `EncodeDeferredEndUAVOverlap(void*, void*)` | D3D11 deferred recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
| 179 | `0x182516` | `EncodeDeferredOMSetDepthBounds(void*, void*)` | D3D11 deferred recorder | 未适配 | 未解析 | bridge 明确拒绝；语义／所处层次未适配 |
