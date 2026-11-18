# 给 Filament 的 D3DMetal MetalFX Temporal／Denoised 实现参考

2026-11-17。**仅原框架静态反编译＋本机 SDK 核对，没有新运行验证。** 不修改 Filament 或本工程桥接代码。用户所说“第一个 AI”暂按共享索引第一项 `filament` 理解。

## 证据身份与边界

- 原框架：`/Applications/CrossOver Preview.app/Contents/SharedSupport/CrossOver/lib/apple_gptk/external/D3DMetal.framework/Versions/A/D3DMetal`。
- SHA-256：`a64950e8324cec32c9a442daa1fafd03823bd199fdd84fee5c73679b5fe86660`，x86_64，4.0b3。
- REA 完整证据：本目录 `rea-metalfx-reference-20261117.json`，两批共六函数。
- 函数地址是该版本未加 ASLR 地址，只用于查证，不应复制进 Filament。
- 反编译的浮点／SIMD 参数、结构体返回与尾调用恢复有局限，不能把伪 C 当可编译实现；本报告只提取可见调用和控制流。未完整恢复 cache key、NGX 数据转换或逐个资源依赖注册。
- 本工程 D3D11 实验桥不支持这两类 MetalFX 命令；原版有实现不等于实验桥已经实现，也不等于 Denoised 已做 GPU 回读验证。

## 1. 先区分两种功能

普通 Temporal：低分辨率 color、depth、motion，结合 jitter 和历史生成高分辨率输出。

Temporal Denoised：`MTLFXTemporalDenoisedScalerDescriptor`／`MTL4FXTemporalDenoisedScaler`，是时域降噪＋升频，不是 MetalFX Frame Interpolation。还需要设计 diffuse/specular albedo、normal、roughness 与相机矩阵等数据。API 接受 nullable texture 不代表可以随意缺失语义输入，具体组合必须独立验证。

Filament 先检查已有 TAA／upscaler／FrameGraph 和 velocity、exposure 数据链，避免重新实现一套不一致的历史管理。Denoised 的 normal 坐标空间、粗糙度编码、albedo 定义不能仅凭字段名猜测；本次没有恢复 D3DMetal NGX 前端的全部转换。

## 2. 创建与缓存：可借鉴 D3DMetal 的层次，不复制其私有类

### 普通 Temporal — `MPLTemporalScaler::ensureTemporalScaler` `0x12760`

可见调用：

1. 根据传入纹理 pixelFormat 查 scaler cache。
2. 创建公开 `MTLFXTemporalScalerDescriptor`，配置 color/depth/motion/output 和 reactive-mask 格式。
3. 配置尺寸、auto exposure、`requiresSynchronousInitialization=NO`、`inputContentPropertiesEnabled=YES`；查询设备 input content min/max scale。
4. 配置 output-resolution／jittered-motion-vector flags、reactive-mask enable。
5. 调用 `newTemporalScalerWithDevice:compiler:`，成功后缓存；同时记录 active scaler 是否变化。

特殊点：此路径把 descriptor 的 input allocation 尺寸设为 output 尺寸，再在每帧设较小的 inputContentWidth/Height。**这是 D3DMetal 的动态内容布局策略，不是一般集成的固定要求**。Filament 可先用真实 render-size allocation 和固定比例实现，再独立处理动态分辨率。

缓存不是“全局按格式共享历史”：尺寸／配置封装在外层 scaler 对象。Filament key 应包含所有 descriptor 配置，同时按 view/camera 隔离时域历史；同一格式的两个视口不应共用一个历史序列。这条是集成建议，非本次 Filament 验证。

### Denoised — `MPLTemporalDenoisedScaler::ensureTemporalDenoisedScaler` `0x44DDA`

可见配置：

- color、depth、motion、diffuseAlbedo、specularAlbedo、normal、roughness、output 格式。
- 可选 specularHitDistance、denoiseStrengthMask、transparencyOverlay、reactiveMask 的格式与 enable。
- 实际 input/output 尺寸、auto exposure、`requiresSynchronousInitialization=NO`。
- `newTemporalDenoisedScalerWithDevice:compiler:`。
- 读取 scaler 的各 `*TextureUsage`，为偏移处理分配 private／untracked 临时纹理；向 residency set 注册分配。
- roughnessPacked 分支创建 normal 的 swizzled texture view 并保留其生命周期，不是直接把整个 normal 当独立 roughness 数据。

不要照抄反编译中的重复 addAllocation 或缺失的参数。最小实现可要求独立 roughness 纹理、offset=0，先避免 packed/view 路径。

## 3. 每帧参数与历史

### Temporal replay — `0x417E0`

每次设置：

- inputContentWidth/Height；color/depth/motion/reactive/output 的 offsets。
- color/depth/motion/output/exposure/reactive 纹理。
- preExposure、jitterOffsetX/Y、motionVectorScaleX/Y、depthReversed。
- `reset = 调用方 reset || active scaler 已变化`。

### Denoised replay — `0x423ED`

绑定完整输入／输出纹理，设置 exposure/preExposure、jitter、motion scale、depthReversed、
`worldToViewMatrix`、`viewToClipMatrix`，使用 **`shouldResetHistory`**（不是普通 Temporal 的 `reset`）。
同样在 scaler 切换时强制清历史。

Filament 建议在首帧、camera cut、尺寸／格式／模式变化和历史无效时重置；不要每帧创建 scaler 或每帧 reset，否则破坏时域累积。

### motion／jitter 不要盲抄符号

SDK `MTLFXTemporalDenoisedScaler.h:371-408` 明确 jitter 是像素偏移，motion 经 scale 转为像素位移、指向上一帧位置；示例中物体向右下移动 10 像素，向量为 `(-10,-10)`（scale=1）。

D3DMetal replay 只是传递上游参数，**本次没有证明上游固定使用哪组 NDC／UV 符号**。Filament 必须核对现有 velocity 的方向、单位、Y 轴和是否包含 jitter，再确定 scale；静态 camera 的未抖动 motion 应接近零。矩阵的行列约定／jitter 包含方式也须在 Filament 自行核对。

## 4. 最重要的 encoder／fence 衔接

两个 replay 可见相同模式：

```text
结束前序工作并准备其依赖
scaler.fence = sharedFence
producerEncoder.updateFence(sharedFence, producerStages)
producerEncoder.endEncoding()
scaler.encodeToCommandBuffer(metal4CommandBuffer)
consumerEncoder = commandBuffer.computeCommandEncoder()
恢复 argument table 等被 encoder 边界清空的绑定
consumerEncoder.waitForFence(sharedFence, consumerStages)
后续消费输出
```

这是结构示意，不是可直接粘贴的同步实现。D3DMetal 先通过 MPL 处理 dirty state／clears／资源依赖，Temporal replay 可见 dispatch 阶段 fence；Denoised 若有输入区域复制则切到 blit 阶段更新。不能把这个 dispatch mask 直接套到 Filament render producer；需要按最后写入者、前序跨 encoder 依赖和后续消费者选择实际 stages。

SDK `MTLFXTemporalScaler.h:374-375` 与 `MTLFXTemporalDenoisedScaler.h:457-460` 明确 scaler 的 fence 会用于 untracked 资源同步；后者明确“waits for and updates”。不应保持一个 live encoder 时让 MetalFX 编入内部 passes，也不能把 fence 等待换成 host timeout 后 CPU 补 signal。

`MTL4FXTemporalScaler.h:26-33` 和 `MTL4FXTemporalDenoisedScaler.h:27-34` 均要求 **`id<MTL4CommandBuffer>`**。不要用同名 selector 掩盖误传 Metal 3 command buffer。恢复 encoder 后需使 Filament 自己的 encoder/state cache 失效并重新绑定，不只恢复一个 argument table。

## 5. Denoised 的 offsets 为什么多出临时复制

`ReplayTemporalDenoisedScale` 按各输入 offset 判断是否先将源区域拷到零原点临时纹理；output offset 非零时先写临时输出再拷回目标区域。roughnessPacked 使用 retained swizzled normal view。调用前后存在 fence 和复制依赖。

因此一个清晰的初版可先限定所有输入独立、同尺寸、offset=0、固定比例；之后逐项增加动态尺寸、子矩形、packed roughness、可选 mask。不要把输入 atlas/subrect 的 texture 直接传给没有相应 offset 属性的 Denoised 接口。

临时纹理的 usage 用 scaler 查询值 OR 引擎自己的用途；输出不能只给 RenderTarget。分配／view／scaler／输入与输出都要在 GPU 真正退休前有效，加入现有 residency 与 quarantine 体系，不能仅依赖 setter retain 或 CPU encode 返回。

## 6. SDK 准入和最小调用骨架

头文件根：
`/Applications/Xcode.app/Contents/Developer/Platforms/MacOSX.platform/Developer/SDKs/MacOSX.sdk/System/Library/Frameworks/MetalFX.framework/Headers/`

- 两种 Metal 4 scaler protocol 可用性：macOS/iOS 26 起；更晚增加的字段另查各自 availability。
- descriptor 分别查询 `supportsMetal4FX:`，不只查询 `supportsDevice:`。
- Temporal 的 `outputResolutionMotionVectorsEnabled`／`jitteredMotionVectorsEnabled` 在本机头文件标为 macOS 27 起；不能因 Metal 4 scaler 从 26 可用就无条件调用这些字段。
- Denoised 以 `shouldResetHistory` 为准；不要假设拥有普通 Temporal 的 inputContent/offset 或 jittered-motion-vector descriptor 属性。
- `new…WithDevice:compiler:` 可返回 nil，显式处理失败，不伪造成功或在纯 Metal 4 模式悄悄切 Metal 3。

```objc
// 示意：先按目标 OS 做 availability，再填完匹配实际纹理的 descriptor。
if (![MTLFXTemporalScalerDescriptor supportsMetal4FX:device]) { /* report unsupported */ }
id<MTL4FXTemporalScaler> temporal =
    [temporalDesc newTemporalScalerWithDevice:device compiler:compiler];

if (![MTLFXTemporalDenoisedScalerDescriptor supportsMetal4FX:device]) { /* report unsupported */ }
id<MTL4FXTemporalDenoisedScaler> denoised =
    [denoisedDesc newTemporalDenoisedScalerWithDevice:device compiler:compiler];
// nil 检查；查询 usage；配置每帧输入和历史；完成 encoder/fence 衔接后 encode。
```

## 7. 交付验证建议（尚未在 Filament 执行）

1. Temporal 先做单 view、固定比例、真实 velocity、camera cut/reset；再做 resize/动态分辨率。
2. Denoised 使用真实带噪输入与语义正确的 albedo/normal/roughness，分别检查降噪和放大；普通干净 raster color 不能充分验证降噪。
3. 静态／平移／旋转／遮挡显露／高亮／透明／快速 motion；输出读回、与高分辨率参考比较并检查多帧稳定性，不能仅靠 scaler 对象或 HUD。
4. API／Shader Validation、GPU trace 中实际 MetalFX 工作、输入／输出使用和 fence；再测同场景 GPU time／帧时间，不把初始化或缓存命中计为稳态收益。
5. 验证失败、resize 在飞、迟到反馈与 quarantine 下资源寿命；保留 Metal 3 与现有纯 Metal 4 回归。

详细实现由 Filament 会话按其当前源码完成。本次只提供原框架方法与公开 SDK 对照，不承诺跨工程直接复用。
