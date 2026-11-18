# D3D11 HS／DS 曲面细分 → MPL／Metal 4

**2026-11-17：基础 HS／DS 路径已接通并验证。三角形／四边形 patch、四种分区、索引／非索引、实例化及多 object 线程组均通过 GPU 回读。不是完整 D3D11 曲面细分一致性或游戏场景验证。**

后续性能版默认关闭 TRACE 并改用直接读取，已对相同 176 用例重新通过 default／TRACE API Validation 和非校验回归。最新 helper hash 与日志见 [performance.md](performance.md)；下列原始细分／游戏日志保留其原测试版本。

## 实现范围

保留原 D3D11 recorder、着色器转换、PSO 缓存／后台预热及 mesh 模拟实现，只补旧命令流到 MDE/MPL 的绑定与绘制：

| 项目 | 接线 |
| --- | --- |
| 原生 mesh PSO | 继续调用原 getter `0x1288D4`，不新写 HS／DS 编译器，也不强开 MTL4Compiler |
| VS／HS 参数 | object stage 的 buffer 2／3 |
| DS／PS 参数 | mesh stage 的 buffer 3／fragment stage 的 buffer 2 |
| vertex table | 原地址／长度／步长表改绑 object buffer 6 |
| 细分查找表 | 复用原 device `+0x210`，GPU 地址绑定 object+mesh buffer 7 |
| object threadgroup memory | 取原 pipeline `+0x2B5`，绑定 object index 0 |
| 线程组 | 原反射辅助函数 `0x147194` 根据实际 pipeline／uniforms 计算，非硬编码固定线程数 |
| 绘制参数 | 每 draw 的 20 字节参数与原 24 字节 uniforms，通过 MDE `setBytes` 分别绑定 object+mesh buffer 4／5 |
| 分发 | MDE `setMeshPipelineState…` + `drawMeshThreadgroups:`，保留 indices、baseVertex、startVertex、startInstance |

原 `CreateUniformsForGeometryPipeline`（`0x146E71`）复用已有 HS／DS 反射、primitive 类型和 index GPU 地址，按**返回 24 字节结构体的 native ABI**调用。取 uniforms 的 vertices-per-object-group 计算 grid.x，instances 作为 grid.y。

opcode 131 的图形参数改为先写原 RenderState，再在 draw 时决定 vertex／object／mesh 绑定。否则同一个 VS 参数 buffer 从普通绘制切换到细分时会仍留在错误的 stage。Compute 参数路径不变。

每个 draw 的 params／uniforms 使用 MDE 自身复制／暂存机制，避免两个在飞 draw 共享可写内存。细分表及参数 buffer 保留到原 GPU 完成路径，继续使用原 residency／队列／fence 和保守屏障，不调用旧 Metal 3 encoder。

## 独立测试

在 `d3d11-demo/`：

```sh
./build.sh

# 原版对照
WINEDLLOVERRIDES=d3dcompiler_43=n \
./run.sh --seconds 20 --tessellation-only --output bridge/tessellation-baseline

# 实验版，含 Metal API Validation
D3DM_BRIDGE_TRACE=1 MTL_DEBUG_LAYER=1 sh bridge/run-tessellation.sh

# 实验版非校验，单独确认 native Metal 4 command buffer
D3DM_BRIDGE_TRACE=1 D3DM_BRIDGE_TRANSLATE_LOG="$PWD/bridge/tessellation-native-translation.log" \
sh bridge/run-tessellation.sh --output bridge/tessellation-native
```

测试使用本 bottle **已有的 native `d3dcompiler_43.dll`** 编译内嵌 SM5 shaders，脚本只给测试进程设置 DLL override，不替换文件、不修改注册表，不改变其他测试的默认 compiler。

最初使用 Wine builtin 编译的 HS 测试曾在**未修改原版**的 `libdxilconv.dylib` 内触发空指针异常，不能用这次失败判断命令桥；具体 compiler／字节码／转换器根因未独立定位。改用已安装的 native 编译器后，原版对照和实验版均通过；最终测试无 HLSL attribute warning。

测试 shader 同时使用独立 VS／HS／DS constant buffers：VS 做位置缩放，HS 读取细分因子并缩放控制点，DS 输出平方域坐标颜色及位置偏移。因子 **1** 时颜色为粗分片插值，因子 **8** 接近平方函数，因子 **0** 必须剔除 patch。因此“忽略 HS／DS”或“始终因子 1”不能通过。

### 最终结果

- domain：triangle、quad（3／4 输入与输出控制点）。
- partitioning：integer、fractional_even、fractional_odd、pow2。
- factors：0／1／8；fractional_even 的因子 1 不要求生成单段，故不纳入该断言。
- draw：非索引、R16／R32 索引、非零 VB／IB offsets、非零 startVertex／startIndex、负 baseVertex。
- instancing：索引／非索引各两实例，真实 per-instance vertex input 和非零 startInstance。
- 批量：单 patch、双 patch、40 patch 分块网格；44 个 draw 跨两个 object 线程组。
- **176 个用例，2,469,300 次像素检查**：原版、实验版 API Validation、实验版非校验均 `RESULT=PASS`、退出 0。
- 两次实验运行均 **178 次提交全部完成回收**；API Validation 已确认启用且无 Metal 校验错误。
- 非校验运行实际 command buffer 为 `AGXG18GFamilyCommandBuffer_mtlnext`；细分绘制通过 MPL mesh 接口，不是仅创建 mesh 对象后仍走普通 triangle draw。

像素检查针对完整剔除或避开边缘的解析域颜色，允许有限的插值／UNORM 舍入误差，不宣称所有边界像素与 D3D11 规范逐位一致。

日志：`tessellation-baseline*.log`、`tessellation.log`、`tessellation-console.log`、`tessellation-translation.log`、`tessellation-native*.log`。

## 回归与游戏

| 回归 | 结果 |
| --- | --- |
| 普通图形四模块 | 14 项断言通过，16 次提交全部回收 |
| transition／同步 | 回读通过，53 次提交全部回收 |
| 深度／模板 clear | 回读通过，15 次提交全部回收 |
| 资源上传 | 回读通过，12 次提交全部回收 |
| 纹理复制 | 回读通过，9 次提交全部回收 |
| compute-only | 两轮各 256/256 正确，3 次提交全部回收 |
| 呈现／resize | 481 帧，489 次提交全部回收，退出 0 |

回归日志前缀：`tessellation-{graphics,synchronization,depth,upload,copy,compute,presentation}-regression`。

BeastSaga 用本次 helper 开启 API Validation 观察 25 秒，记录 5,681 次 MPL 编码成功、93,952 次普通 draw，未遇未支持命令／Metal 校验错误；由测试主动结束，无残留进程。该次游戏未触发 tessellation draw，**不能作为游戏内曲面细分验证**。日志前缀 `beastsaga-tessellation-regression-`。

## 尚未完成／未覆盖

- GS、HS／DS＋GS 组合、stream output 与原生 mesh shader 的其他入口仍明确拒绝。
- isoline domain、point／line 输出、其他 1–32 控制点组合、HS 输入／输出点数不同、非整数因子的边界规则、最大因子及复杂资源绑定尚未独立验证。
- HS／DS 的纹理位移、UAV／原子写入、间接 patch 绘制、MSAA、各类裁剪／绕序／退化 patch 和真实游戏细分场景未覆盖。
- 目前复用原辅助函数和 shader cache；不构成全新细分算法、PSO 异步优化或性能提升结论。
- 只针对此 4.0b3 二进制的偏移／布局，不是可跨版本使用的公开 ABI。

REA 依据：`rea-tessellation-evidence-20261117.json`，含原 legacy/MPL mesh draw、参数生成、反射线程组计算及 HS／DS 状态初始化。原 D3D11 stage-binding jump table 另以 `0xD20DC` 反汇编核对。

本页首次细分／游戏测试 helper SHA-256：`b33663ac526a38da242e17f9fe825f80da544bcac97a8ac31858de935fec6394`；不是后续性能版 hash。
已有 native compiler SHA-256：`44c3a7e330b54a35a9efa015831392593aa02e7da1460be429d17c3644850e8a`。
CrossOver 安装目录原框架 SHA-256 仍为 `a64950e8324cec32c9a442daa1fafd03823bd199fdd84fee5c73679b5fe86660`。
