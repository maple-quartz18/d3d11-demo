// Narrow prototype: decode the legacy D3D11 commands exercised by the demo
// and encode them through the framework's own MDE/MPL command-list interface.
// Not a general renderer. Unknown commands fail explicitly; no Metal 3 fallback.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <objc/runtime.h>
#include <mach/mach.h>
#include <mach/mach_vm.h>
#include <dispatch/dispatch.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <pthread.h>
#include <math.h>
#include <string.h>
#include <time.h>

typedef struct { union { uint32_t u[4]; float f[4]; } color; float depth; uint8_t stencil; } MDEClear;
typedef struct { uint16_t firstLevel, levelCount, firstSlice, sliceCount; uint8_t planes; } MDEView;
typedef struct { id texture; uint32_t depthPlane, arrayLength; NSUInteger loadAction; MTLClearColor clear; } MDEColor;
typedef struct { id texture; uint32_t depthPlane, arrayLength; NSUInteger loadAction; float clear; } MDEDepth;
typedef struct { id texture; uint32_t depthPlane, arrayLength; NSUInteger loadAction; uint8_t clear; } MDEStencil;
_Static_assert(sizeof(MDEClear)==24 && sizeof(MDEView)==10 && sizeof(MDEColor)==56 &&
               sizeof(MDEDepth)==32 && sizeof(MDEStencil)==32, "MDE ABI");

@protocol MDEBridgeAPI <NSObject>
- (id)newCommandAllocator;
- (id)newCommandList;
- (void)reset:(id)allocator;
- (BOOL)close:(NSError **)error;
- (void)clearState;
- (void)setBlendColorRed:(float)red green:(float)green blue:(float)blue alpha:(float)alpha;
- (void)setStencilFrontReferenceValue:(unsigned)front backReferenceValue:(unsigned)back;
- (void)fillBuffer:(id<MTLBuffer>)buffer range:(NSRange)range value:(unsigned)value;
- (void)copyFromBuffer:(id<MTLBuffer>)source sourceOffset:(NSUInteger)sourceOffset
             toBuffer:(id<MTLBuffer>)destination destinationOffset:(NSUInteger)destinationOffset
                 size:(NSUInteger)size;
- (void)setComputePipelineState:(id<MTLComputePipelineState>)state
          threadsPerThreadGroup:(MTLSize)size resourceUsage:(NSUInteger)usage;
- (void)setAddress:(uint64_t)address atIndex:(NSUInteger)index toBindPoints:(NSUInteger)points;
- (void)setBytes:(const void *)bytes length:(NSUInteger)length atIndex:(NSUInteger)index
    toBindPoints:(NSUInteger)points;
- (void)dispatchThreadgroups:(MTLSize)groups;
- (void)barrierAfterStages:(uint8_t)before beforeStages:(uint8_t)after;
- (void)beginUsingBuffer:(id<MTLBuffer>)buffer inStages:(uint8_t)stages withAccess:(uint8_t)access;
- (void)beginUsingTexture:(id<MTLTexture>)texture inView:(MDEView)view
                inStages:(uint8_t)stages withAccess:(uint8_t)access;
- (void)clearTexture:(id<MTLTexture>)texture value:(MDEClear)value view:(MDEView)view region:(MTLRegion)region;
- (void)setRenderAttachments:(const MDEColor *)colors colorAttachmentCount:(NSUInteger)count
             depthAttachment:(MDEDepth)depth stencilAttachment:(MDEStencil)stencil;
- (void)setRenderPipelineState:(id)state sampleCount:(NSUInteger)samples
            vertexResourceUsage:(NSUInteger)vertex fragmentResourceUsage:(NSUInteger)fragment;
- (void)setMeshPipelineState:(id)state threadsPerObjectThreadGroup:(MTLSize)objectSize
   threadsPerMeshThreadGroup:(MTLSize)meshSize sampleCount:(NSUInteger)samples
         objectResourceUsage:(NSUInteger)objectUsage meshResourceUsage:(NSUInteger)meshUsage
       fragmentResourceUsage:(NSUInteger)fragmentUsage;
- (void)setThreadgroupMemoryLength:(NSUInteger)length atIndex:(NSUInteger)index toBindPoints:(NSUInteger)points;
- (void)drawMeshThreadgroups:(MTLSize)groups;
- (void)setPrimitiveTopology:(NSUInteger)topology;
- (void)setViewports:(const MTLViewport *)viewports count:(NSUInteger)count;
- (void)setScissorRects:(const MTLScissorRect *)rects count:(NSUInteger)count;
- (void)setCullMode:(NSUInteger)mode;
- (void)setTriangleFillMode:(NSUInteger)mode;
- (void)setDepthClipMode:(NSUInteger)mode;
- (void)setFrontFacingWinding:(NSUInteger)mode;
- (void)setDepthBias:(float)bias slopeScale:(float)slope clamp:(float)clamp;
- (void)setDepthStencilState:(id)state;
- (void)drawPrimitivesWithVertexStart:(NSUInteger)start vertexCount:(NSUInteger)count
                        instanceCount:(NSUInteger)instances baseInstance:(NSUInteger)baseInstance;
- (void)setIndexBuffer:(uint64_t)address indexType:(NSUInteger)type size:(NSUInteger)size;
- (void)drawIndexedPrimitivesWithIndexCount:(NSUInteger)count baseIndex:(NSUInteger)baseIndex
                             instanceCount:(NSUInteger)instances baseVertex:(NSInteger)baseVertex
                              baseInstance:(NSUInteger)baseInstance;
- (void)copyFromTexture:(id<MTLTexture>)source toTexture:(id<MTLTexture>)destination;
- (void)copyFromTexture:(id<MTLTexture>)source sourceSlice:(NSUInteger)sourceSlice
           sourceLevel:(NSUInteger)sourceLevel sourcePlanes:(uint8_t)sourcePlanes
          sourceOrigin:(MTLOrigin)sourceOrigin sourceSize:(MTLSize)sourceSize
             toTexture:(id<MTLTexture>)destination destinationSlice:(NSUInteger)destinationSlice
      destinationLevel:(NSUInteger)destinationLevel destinationPlanes:(uint8_t)destinationPlanes
     destinationOrigin:(MTLOrigin)destinationOrigin;
- (void)copyFromBuffer:(id<MTLBuffer>)source sourceOffset:(NSUInteger)sourceOffset
     sourceBytesPerRow:(NSUInteger)rowPitch sourceBytesPerImage:(NSUInteger)imagePitch
            sourceSize:(MTLSize)size toTexture:(id<MTLTexture>)destination
      destinationSlice:(NSUInteger)slice destinationLevel:(NSUInteger)level
      destinationPlane:(uint8_t)plane destinationOrigin:(MTLOrigin)origin;
- (BOOL)encodeCommandLists:(NSArray *)lists toCommandBuffer:(id)buffer
      reportingStatistics:(id)statistics error:(NSError **)error;
@end

static FILE *report;
static unsigned batches;
static unsigned completedBatches;
static unsigned encodedBatches;
static uint64_t encodeNanoseconds;
static bool traceEnabled, safeReads, timingEnabled;
static pthread_once_t reportOnce=PTHREAD_ONCE_INIT;
static uint64_t u64(uintptr_t address);
#define trace(...) do { if(traceEnabled) fprintf(report,__VA_ARGS__); } while(0)
#define traceFlush() do { if(traceEnabled) fflush(report); } while(0)

static void reportSummary(const char *reason) {
    unsigned started=__atomic_load_n(&batches,__ATOMIC_RELAXED);
    unsigned encoded=__atomic_load_n(&encodedBatches,__ATOMIC_RELAXED);
    unsigned completed=__atomic_load_n(&completedBatches,__ATOMIC_RELAXED);
    uint64_t ns=__atomic_load_n(&encodeNanoseconds,__ATOMIC_RELAXED);
    fprintf(report,"SUMMARY %s started=%u encoded=%u completed=%u encodeWall_ms=%.3f\n",
            reason,started,encoded,completed,(double)ns/1000000.0);
    fflush(report);
}
// Owned by ExecuteCommandListsCommand +0x30, released by the original Metal 4
// feedback path after GPU completion (DoExecute::$_2 at 0x16f0d0).
@interface BridgeSubmission : NSObject {
@public
    NSMutableArray *objects;
    NSMutableArray *allocatorPins;
    unsigned number;
}
- (void)pinLegacyAllocator:(uintptr_t)allocator;
@end
@implementation BridgeSubmission
- (instancetype)init {
    if ((self=[super init])) {
        objects=[NSMutableArray new];
        allocatorPins=[NSMutableArray new];
    }
    return self;
}
- (void)pinLegacyAllocator:(uintptr_t)allocator {
    if (!allocator) return;
    // Match legacy replay's internal reference on the virtual D3DMUnknown base.
    uintptr_t unknown=allocator+(intptr_t)u64(u64(allocator)-0x18);
    __atomic_add_fetch((uint64_t *)(unknown+0x10),UINT64_C(0x100000000),__ATOMIC_SEQ_CST);
    [allocatorPins addObject:[NSValue valueWithPointer:(void *)unknown]];
}
- (void)dealloc {
    [objects release];
    for(NSValue *pin in allocatorPins) {
        uintptr_t unknown=(uintptr_t)pin.pointerValue;
        if(!__atomic_sub_fetch((uint64_t *)(unknown+0x10),UINT64_C(0x100000000),__ATOMIC_SEQ_CST))
            ((void (*)(void *))(uintptr_t)u64(u64(unknown)+8))((void *)unknown);
    }
    [allocatorPins release];
    unsigned done=__atomic_add_fetch(&completedBatches,1,__ATOMIC_RELAXED);
    trace("COMPLETE batch=%u reclaimed; completed=%u\n",number,done);
    traceFlush();
    if(!traceEnabled && !(done&1023)) reportSummary("completed");
    [super dealloc];
}
@end
static void fail(const char *message, unsigned opcode) {
    fprintf(stderr, "BRIDGE FAIL: %s opcode=%u\n", message, opcode);
    if (report) { fprintf(report, "FAIL: %s opcode=%u\n", message, opcode); fflush(report); }
    _exit(126);
}
static void readMemory(uintptr_t address, void *target, size_t size) {
    // This is an in-process command decoder, not an external-process inspector.
    // Native recorder pointers are kept alive by the same per-submission pins.
    // memcpy permits unaligned packed fields without a Mach trap per scalar.
    // Keep checked reads as an explicit diagnostic option for layout debugging.
    if(!safeReads) { memcpy(target,(const void *)address,size); return; }
    mach_vm_size_t got = 0;
    if (mach_vm_read_overwrite(mach_task_self(), address, size, (mach_vm_address_t)target, &got)
        != KERN_SUCCESS || got != size) fail("invalid memory", 0);
}
static uint64_t u64(uintptr_t address) {
    uint64_t value; readMemory(address, &value, 8); return value;
}
static uint32_t u32(uintptr_t address) {
    uint32_t value; readMemory(address, &value, 4); return value;
}
static uint16_t u16(uintptr_t address) {
    uint16_t value; readMemory(address, &value, 2); return value;
}
static float f32(uintptr_t address) {
    float value; readMemory(address, &value, 4); return value;
}
static uint8_t u8(uintptr_t address) {
    uint8_t value; readMemory(address, &value, 1); return value;
}
static void store(uintptr_t address, uintptr_t value) { memcpy((void*)address, &value, 8); }

// Compute stage=4, blit=8, compute binding point=0x20, from MPL implementation.
// CopyBuffer records source access=1 (read), destination access=0 (write).
static const unsigned ComputeStage = 4, ReadAccess = 1, WriteAccess = 0;
static const unsigned AllStages = 0x1f;
static const unsigned long long ComputeBinding = 0x20;
typedef struct { void *allocator; void *buffer; } CommandPair;

static void decodeState(uintptr_t base, uintptr_t encoder, uintptr_t p, unsigned op) {
    void (*decode)(void *,const void *)=(void *)(uintptr_t)u64(base+0x52d980+8*op);
    decode((void *)encoder,(void *)p);
}
static void resetRenderState(uintptr_t base, uintptr_t state) {
    ((void (*)(void *,bool,bool))(base+0xd1d70))((void *)state,false,false);
}
// CopyTextureRegionCommand: destination +8/+0x10, source +0x30/+0x38,
// destination xyz +0x20, source box +0x48, hasBox +0x60, plane-copy flag +0x61.
// D3D subresource = mip + arraySlice*mipCount; cube faces are individual slices.
static NSUInteger copySlices(id<MTLTexture> texture, unsigned op) {
    switch(texture.textureType) {
    case MTLTextureType1D: case MTLTextureType1DArray:
    case MTLTextureType2D: case MTLTextureType2DArray:
        return texture.arrayLength;
    case MTLTextureTypeCube: case MTLTextureTypeCubeArray:
        return texture.arrayLength*6;
    case MTLTextureType3D: return 1;
    default: fail("texture transfer type unsupported (including multisample)",op); return 0;
    }
}
static unsigned copyDimension(id<MTLTexture> texture) {
    switch(texture.textureType) {
    case MTLTextureType1D: case MTLTextureType1DArray: return 1;
    case MTLTextureType3D: return 3;
    default: return 2;
    }
}
static unsigned copyBlockSize(MTLPixelFormat format, unsigned op) {
    switch(format) {
    case MTLPixelFormatA8Unorm:
    case MTLPixelFormatR8Unorm: case MTLPixelFormatR8Snorm:
    case MTLPixelFormatR8Uint: case MTLPixelFormatR8Sint:
    case MTLPixelFormatRG8Unorm: case MTLPixelFormatRG8Snorm:
    case MTLPixelFormatRG8Uint: case MTLPixelFormatRG8Sint:
    case MTLPixelFormatRGBA8Unorm: case MTLPixelFormatRGBA8Unorm_sRGB:
    case MTLPixelFormatRGBA8Snorm: case MTLPixelFormatRGBA8Uint: case MTLPixelFormatRGBA8Sint:
    case MTLPixelFormatBGRA8Unorm: case MTLPixelFormatBGRA8Unorm_sRGB:
    case MTLPixelFormatR16Unorm: case MTLPixelFormatR16Snorm:
    case MTLPixelFormatR16Uint: case MTLPixelFormatR16Sint: case MTLPixelFormatR16Float:
    case MTLPixelFormatRG16Unorm: case MTLPixelFormatRG16Snorm:
    case MTLPixelFormatRG16Uint: case MTLPixelFormatRG16Sint: case MTLPixelFormatRG16Float:
    case MTLPixelFormatRGBA16Unorm: case MTLPixelFormatRGBA16Snorm:
    case MTLPixelFormatRGBA16Uint: case MTLPixelFormatRGBA16Sint: case MTLPixelFormatRGBA16Float:
    case MTLPixelFormatR32Uint: case MTLPixelFormatR32Sint: case MTLPixelFormatR32Float:
    case MTLPixelFormatRG32Uint: case MTLPixelFormatRG32Sint: case MTLPixelFormatRG32Float:
    case MTLPixelFormatRGBA32Uint: case MTLPixelFormatRGBA32Sint: case MTLPixelFormatRGBA32Float:
    case MTLPixelFormatRGB10A2Unorm: case MTLPixelFormatRGB10A2Uint:
    case MTLPixelFormatRG11B10Float: case MTLPixelFormatRGB9E5Float:
        return 1;
    case MTLPixelFormatBC1_RGBA: case MTLPixelFormatBC1_RGBA_sRGB:
    case MTLPixelFormatBC2_RGBA: case MTLPixelFormatBC2_RGBA_sRGB:
    case MTLPixelFormatBC3_RGBA: case MTLPixelFormatBC3_RGBA_sRGB:
    case MTLPixelFormatBC4_RUnorm: case MTLPixelFormatBC4_RSnorm:
    case MTLPixelFormatBC5_RGUnorm: case MTLPixelFormatBC5_RGSnorm:
    case MTLPixelFormatBC6H_RGBFloat: case MTLPixelFormatBC6H_RGBUfloat:
    case MTLPixelFormatBC7_RGBAUnorm: case MTLPixelFormatBC7_RGBAUnorm_sRGB:
        return 4;
    default:
        fprintf(report,"UNSUPPORTED texture transfer format=%lu opcode=%u\n",format,op);
        fail("texture transfer format unsupported (including depth/stencil/planar)",op); return 0;
    }
}
static MTLSize copyExtent(id<MTLTexture> texture, NSUInteger mip) {
    return MTLSizeMake(MAX((NSUInteger)1,texture.width>>mip),
                       MAX((NSUInteger)1,texture.height>>mip),
                       MAX((NSUInteger)1,texture.depth>>mip));
}
static bool copyAxisFits(NSUInteger origin, NSUInteger count, NSUInteger bound) {
    return origin<=bound && count<=bound-origin;
}
static bool copyBlockAligned(NSUInteger origin, NSUInteger count, NSUInteger bound, unsigned block) {
    return origin%block==0 && (count%block==0 || origin+count==bound);
}
static uint8_t depthStencilPlanes(MTLPixelFormat format) {
    switch(format) {
    case MTLPixelFormatDepth16Unorm: case MTLPixelFormatDepth32Float: return 2;
    case MTLPixelFormatDepth32Float_Stencil8: return 6;
    case MTLPixelFormatStencil8: case MTLPixelFormatX32_Stencil8: return 4;
    default: return 0;
    }
}
static void clearDepthStencil(id<MDEBridgeAPI> list, NSMutableArray *retained,
                               uintptr_t p, uint64_t commandSize) {
    // Original decoder 0x14bb13: descriptor +8..+0x19, flags +0x1a,
    // depth +0x1c, stencil +0x20, rect count +0x24, rects +0x28.
    if(commandSize<40) fail("DSV clear command size",9);
    NSUInteger rectCount=u32(p+0x24);
    if(rectCount>4096 || commandSize!=40+16*rectCount || (u8(p+0x1a)&~3))
        fail("DSV clear flags/rect layout",9);
    id<MTLTexture> texture=(id)(uintptr_t)u64(p+8);
    if(!texture || (texture.textureType!=MTLTextureType2D &&
                    texture.textureType!=MTLTextureType2DArray) || texture.sampleCount!=1)
        fail("DSV clear supports single-sample 2D/2DArray only",9);
    uint8_t available=depthStencilPlanes(texture.pixelFormat);
    if(!available) fail("DSV clear pixel format unsupported",9);
    uint8_t planes=(u8(p+0x1a)<<1)&available;
    NSUInteger firstSlice=u16(p+0x14), sliceCount=u16(p+0x16);
    if(!sliceCount || firstSlice>=texture.arrayLength || sliceCount>texture.arrayLength-firstSlice)
        fail("DSV clear slice range",9);
    float depth=f32(p+0x1c);
    if((planes&2) && !isfinite(depth)) fail("DSV clear nonfinite depth unsupported",9);
    if(!planes) { trace("CLEAR9 no matching requested plane\n"); return; }
    MDEView view={0,1,(uint16_t)firstSlice,(uint16_t)sliceCount,planes};
    MDEClear value={0}; value.depth=fminf(1,fmaxf(0,depth)); value.stencil=u8(p+0x20);
    [list barrierAfterStages:AllStages beforeStages:AllStages];
    for(NSUInteger i=0;i<(rectCount ? rectCount : 1);++i) {
        NSUInteger x=0,y=0,right=texture.width,bottom=texture.height;
        if(rectCount) {
            uintptr_t rect=p+0x28+16*i;
            int32_t l=(int32_t)u32(rect),t=(int32_t)u32(rect+4);
            int32_t r=(int32_t)u32(rect+8),b=(int32_t)u32(rect+12);
            x=MIN(texture.width,(NSUInteger)MAX(0,l));
            y=MIN(texture.height,(NSUInteger)MAX(0,t));
            right=MIN(texture.width,(NSUInteger)MAX(0,r));
            bottom=MIN(texture.height,(NSUInteger)MAX(0,b));
            if(right<=x || bottom<=y) continue;
        }
        [list clearTexture:texture value:value view:view region:MTLRegionMake2D(x,y,right-x,bottom-y)];
    }
    [list barrierAfterStages:AllStages beforeStages:AllStages];
    [retained addObject:texture];
    trace("CLEAR9 format=%lu planes=%u slices=%lu+%lu size=%lux%lu depth=%.9g stencil=%u rects=%lu\n",
            texture.pixelFormat,planes,firstSlice,sliceCount,texture.width,texture.height,
            value.depth,value.stencil,rectCount);
}
static void copyTextureRegion(id<MDEBridgeAPI> list, NSMutableArray *retained,
                              uintptr_t p, uint64_t commandSize) {
    if(commandSize!=104 || u8(p+0x60)>1 || u8(p+0x61))
        fail("texture copy command layout/plane variant unsupported",17);
    id<MTLTexture> dest=(id)(uintptr_t)u64(p+8), source=(id)(uintptr_t)u64(p+0x30);
    bool full=u32(p+0x38)==UINT32_MAX && u32(p+0x10)==UINT32_MAX;
    bool depthReadback=full && source &&
        ((source.pixelFormat==MTLPixelFormatDepth16Unorm &&
          (dest.pixelFormat==MTLPixelFormatR16Unorm || dest.pixelFormat==MTLPixelFormatR16Uint ||
           dest.pixelFormat==MTLPixelFormatR16Float)) ||
         (source.pixelFormat==MTLPixelFormatDepth32Float &&
          (dest.pixelFormat==MTLPixelFormatR32Float || dest.pixelFormat==MTLPixelFormatR32Uint)));
    if(!dest || !source || dest.sampleCount!=1 || source.sampleCount!=1 ||
       (source.pixelFormat!=dest.pixelFormat && !depthReadback)) {
        fprintf(report,"COPY17 mismatch sourceFormat=%lu destFormat=%lu\n",source.pixelFormat,dest.pixelFormat);
        fail("texture copy requires identical formats and single-sample textures",17);
    }
    // Full depth/stencil copies allow independent clear readback without extending
    // regional depth/plane conversion semantics.
    bool depthFull=depthStencilPlanes(source.pixelFormat) &&
                   u32(p+0x38)==UINT32_MAX && u32(p+0x10)==UINT32_MAX;
    unsigned block=depthFull ? 1 : copyBlockSize(source.pixelFormat,17);
    NSUInteger sourceSlices=copySlices(source,17), destSlices=copySlices(dest,17);
    NSUInteger sourceMips=source.mipmapLevelCount, destMips=dest.mipmapLevelCount;
    if(!sourceMips || !destMips || sourceMips>32 || destMips>32 ||
       copyDimension(source)!=copyDimension(dest) ||
       (block>1 && copyDimension(source)!=2))
        fail("texture copy dimensions/mip count unsupported",17);
    uint32_t sourceSub=u32(p+0x38), destSub=u32(p+0x10);
    MTLOrigin destOrigin=MTLOriginMake(u32(p+0x20),u32(p+0x24),u32(p+0x28));
    if(sourceSub==UINT32_MAX || destSub==UINT32_MAX) {
        if(sourceSub!=UINT32_MAX || destSub!=UINT32_MAX || u8(p+0x60) ||
           destOrigin.x || destOrigin.y || destOrigin.z || source==dest ||
           source.width!=dest.width || source.height!=dest.height || source.depth!=dest.depth ||
           sourceMips!=destMips || sourceSlices!=destSlices)
            fail("full texture copy mismatch",17);
        [list barrierAfterStages:AllStages beforeStages:AllStages];
        [list copyFromTexture:source toTexture:dest];
        trace("COPY17 full format=%lu mips=%lu slices=%lu\n",source.pixelFormat,sourceMips,sourceSlices);
    } else {
        NSUInteger sourceMip=sourceSub%sourceMips, sourceSlice=sourceSub/sourceMips;
        NSUInteger destMip=destSub%destMips, destSlice=destSub/destMips;
        if(sourceSlice>=sourceSlices || destSlice>=destSlices ||
           (source==dest && sourceMip==destMip && sourceSlice==destSlice))
            fail("texture copy subresource index/alias",17);
        MTLSize sourceExtent=copyExtent(source,sourceMip), destExtent=copyExtent(dest,destMip);
        MTLOrigin sourceOrigin=MTLOriginMake(0,0,0);
        MTLSize size=sourceExtent;
        if(u8(p+0x60)) {
            sourceOrigin=MTLOriginMake(u32(p+0x48),u32(p+0x4c),u32(p+0x50));
            NSUInteger right=u32(p+0x54), bottom=u32(p+0x58), back=u32(p+0x5c);
            // D3D11 defines an empty box as a no-op, not an underflowing extent.
            if(right<=sourceOrigin.x || bottom<=sourceOrigin.y || back<=sourceOrigin.z) {
                trace("COPY17 empty source box (D3D11 no-op)\n");
                return;
            }
            size=MTLSizeMake(right-sourceOrigin.x,bottom-sourceOrigin.y,back-sourceOrigin.z);
        }
        if(!copyAxisFits(sourceOrigin.x,size.width,sourceExtent.width) ||
           !copyAxisFits(sourceOrigin.y,size.height,sourceExtent.height) ||
           !copyAxisFits(sourceOrigin.z,size.depth,sourceExtent.depth) ||
           !copyAxisFits(destOrigin.x,size.width,destExtent.width) ||
           !copyAxisFits(destOrigin.y,size.height,destExtent.height) ||
           !copyAxisFits(destOrigin.z,size.depth,destExtent.depth))
            fail("texture copy region out of bounds",17);
        if(!copyBlockAligned(sourceOrigin.x,size.width,sourceExtent.width,block) ||
           !copyBlockAligned(sourceOrigin.y,size.height,sourceExtent.height,block) ||
           !copyBlockAligned(destOrigin.x,size.width,destExtent.width,block) ||
           !copyBlockAligned(destOrigin.y,size.height,destExtent.height,block))
            fail("compressed texture copy block alignment",17);
        [list barrierAfterStages:AllStages beforeStages:AllStages];
        // MPLTexturePlane color=1; passing zero silently discards the copy.
        [list copyFromTexture:source sourceSlice:sourceSlice sourceLevel:sourceMip sourcePlanes:1
                 sourceOrigin:sourceOrigin sourceSize:size toTexture:dest destinationSlice:destSlice
             destinationLevel:destMip destinationPlanes:1 destinationOrigin:destOrigin];
        trace("COPY17 region format=%lu types=%lu/%lu src=%lu:%lu@%lu,%lu,%lu dst=%lu:%lu@%lu,%lu,%lu size=%lux%lux%lu\n",
                source.pixelFormat,source.textureType,dest.textureType,
                sourceSlice,sourceMip,sourceOrigin.x,sourceOrigin.y,sourceOrigin.z,
                destSlice,destMip,destOrigin.x,destOrigin.y,destOrigin.z,size.width,size.height,size.depth);
    }
    [list barrierAfterStages:AllStages beforeStages:AllStages];
    [retained addObject:source]; [retained addObject:dest];
}

static NSUInteger uploadBytesPerBlock(MTLPixelFormat format) {
    switch(format) {
    case MTLPixelFormatA8Unorm:
    case MTLPixelFormatR8Unorm: case MTLPixelFormatR8Snorm:
    case MTLPixelFormatR8Uint: case MTLPixelFormatR8Sint: return 1;
    case MTLPixelFormatRG8Unorm: case MTLPixelFormatRG8Snorm:
    case MTLPixelFormatRG8Uint: case MTLPixelFormatRG8Sint:
    case MTLPixelFormatR16Unorm: case MTLPixelFormatR16Snorm:
    case MTLPixelFormatR16Uint: case MTLPixelFormatR16Sint: case MTLPixelFormatR16Float: return 2;
    case MTLPixelFormatRGBA8Unorm: case MTLPixelFormatRGBA8Unorm_sRGB:
    case MTLPixelFormatRGBA8Snorm: case MTLPixelFormatRGBA8Uint: case MTLPixelFormatRGBA8Sint:
    case MTLPixelFormatBGRA8Unorm: case MTLPixelFormatBGRA8Unorm_sRGB:
    case MTLPixelFormatRG16Unorm: case MTLPixelFormatRG16Snorm:
    case MTLPixelFormatRG16Uint: case MTLPixelFormatRG16Sint: case MTLPixelFormatRG16Float:
    case MTLPixelFormatR32Uint: case MTLPixelFormatR32Sint: case MTLPixelFormatR32Float:
    case MTLPixelFormatRGB10A2Unorm: case MTLPixelFormatRGB10A2Uint:
    case MTLPixelFormatRG11B10Float: case MTLPixelFormatRGB9E5Float: return 4;
    case MTLPixelFormatRGBA16Unorm: case MTLPixelFormatRGBA16Snorm:
    case MTLPixelFormatRGBA16Uint: case MTLPixelFormatRGBA16Sint: case MTLPixelFormatRGBA16Float:
    case MTLPixelFormatRG32Uint: case MTLPixelFormatRG32Sint: case MTLPixelFormatRG32Float:
    case MTLPixelFormatBC1_RGBA: case MTLPixelFormatBC1_RGBA_sRGB:
    case MTLPixelFormatBC4_RUnorm: case MTLPixelFormatBC4_RSnorm: return 8;
    case MTLPixelFormatRGBA32Uint: case MTLPixelFormatRGBA32Sint: case MTLPixelFormatRGBA32Float:
    case MTLPixelFormatBC2_RGBA: case MTLPixelFormatBC2_RGBA_sRGB:
    case MTLPixelFormatBC3_RGBA: case MTLPixelFormatBC3_RGBA_sRGB:
    case MTLPixelFormatBC5_RGUnorm: case MTLPixelFormatBC5_RGSnorm:
    case MTLPixelFormatBC6H_RGBFloat: case MTLPixelFormatBC6H_RGBUfloat:
    case MTLPixelFormatBC7_RGBAUnorm: case MTLPixelFormatBC7_RGBAUnorm_sRGB: return 16;
    default: fail("upload pixel format unsupported",135); return 0;
    }
}
static NSUInteger uploadProduct(NSUInteger a, NSUInteger b) {
    NSUInteger result;
    if(__builtin_mul_overflow(a,b,&result)) fail("upload footprint overflow",135);
    return result;
}
static NSUInteger uploadSum(NSUInteger a, NSUInteger b) {
    NSUInteger result;
    if(__builtin_add_overflow(a,b,&result)) fail("upload footprint overflow",135);
    return result;
}
static void updateSubresource(id<MDEBridgeAPI> list, NSMutableArray *retained,
                              uintptr_t p, uint64_t commandSize) {
    // D3D11::UpdateSubresourceCommand (0x10f33b):
    // +8 native destination, +0x10 resolved subresource, +0x14 type (1 texture/2 buffer),
    // +0x18 D3DMResourceDesc*, +0x20 D3D11_BOX, +0x38 hasBox,
    // +0x40 native staging MTLBuffer, +0x48 source offset, +0x50/+0x54 row/image pitch.
    if(commandSize!=88 || u8(p+0x38)>1) fail("upload command layout",135);
    id<MTLBuffer> source=(id)(uintptr_t)u64(p+0x40);
    NSUInteger offset=u64(p+0x48);
    unsigned type=u8(p+0x14);
    if(!source || offset>source.length) fail("upload staging buffer bounds",135);
    bool hasBox=u8(p+0x38)!=0;
    MTLOrigin origin=MTLOriginMake(0,0,0);
    MTLSize size=MTLSizeMake(0,0,0);
    if(hasBox) {
        origin=MTLOriginMake(u32(p+0x20),u32(p+0x24),u32(p+0x28));
        NSUInteger right=u32(p+0x2c), bottom=u32(p+0x30), back=u32(p+0x34);
        if(right<=origin.x || bottom<=origin.y || back<=origin.z) {
            trace("UPLOAD135 empty box (D3D11 no-op)\n");
            return;
        }
        size=MTLSizeMake(right-origin.x,bottom-origin.y,back-origin.z);
    }
    if(type==2) {
        id<MTLBuffer> dest=(id)(uintptr_t)u64(p+8);
        if(!dest || u32(p+0x10)) fail("upload buffer/subresource",135);
        if(!hasBox) size=MTLSizeMake(dest.length,1,1);
        if(origin.y || origin.z || size.height!=1 || size.depth!=1 ||
           !copyAxisFits(origin.x,size.width,dest.length) ||
           !copyAxisFits(offset,size.width,source.length))
            fail("upload buffer region bounds",135);
        [list barrierAfterStages:AllStages beforeStages:AllStages];
        [list copyFromBuffer:source sourceOffset:offset toBuffer:dest
          destinationOffset:origin.x size:size.width];
        [retained addObject:dest];
        trace("UPLOAD135 buffer offset=%lu destination=%lu bytes=%lu\n",offset,origin.x,size.width);
    } else if(type==1) {
        id<MTLTexture> dest=(id)(uintptr_t)u64(p+8);
        if(!dest || dest.sampleCount!=1) fail("upload texture/multisample unsupported",135);
        unsigned block=copyBlockSize(dest.pixelFormat,135);
        NSUInteger bytesPerBlock=uploadBytesPerBlock(dest.pixelFormat);
        NSUInteger slices=copySlices(dest,135), mips=dest.mipmapLevelCount;
        uintptr_t desc=u64(p+0x18);
        if(!desc || !mips || mips>32 || u16(desc+0x1e)!=mips ||
           (block>1 && copyDimension(dest)!=2))
            fail("upload texture descriptor/mips unsupported",135);
        uint32_t sub=u32(p+0x10);
        NSUInteger mip=sub%mips, slice=sub/mips;
        MTLSize extent=copyExtent(dest,mip);
        if(slice>=slices) fail("upload texture subresource out of bounds",135);
        if(!hasBox) size=extent;
        if(!copyAxisFits(origin.x,size.width,extent.width) ||
           !copyAxisFits(origin.y,size.height,extent.height) ||
           !copyAxisFits(origin.z,size.depth,extent.depth) ||
           !copyBlockAligned(origin.x,size.width,extent.width,block) ||
           !copyBlockAligned(origin.y,size.height,extent.height,block))
            fail("upload texture bounds/block alignment",135);
        NSUInteger rowPitch=u32(p+0x50), imagePitch=u32(p+0x54);
        NSUInteger rowBytes=uploadProduct((size.width+block-1)/block,bytesPerBlock);
        NSUInteger rows=(size.height+block-1)/block;
        if(rowPitch<rowBytes || rowPitch%bytesPerBlock || imagePitch%bytesPerBlock ||
           offset%bytesPerBlock || (size.depth>1 && imagePitch<uploadProduct(rowPitch,rows)))
            fail("upload texture source pitch/alignment",135);
        NSUInteger footprint=uploadSum(uploadProduct(size.depth-1,imagePitch),
                                      uploadSum(uploadProduct(rows-1,rowPitch),rowBytes));
        if(!copyAxisFits(offset,footprint,source.length)) fail("upload texture staging bounds",135);
        [list barrierAfterStages:AllStages beforeStages:AllStages];
        [list copyFromBuffer:source sourceOffset:offset sourceBytesPerRow:rowPitch
        sourceBytesPerImage:imagePitch sourceSize:size toTexture:dest destinationSlice:slice
           destinationLevel:mip destinationPlane:1 destinationOrigin:origin];
        [retained addObject:dest];
        trace("UPLOAD135 texture format=%lu type=%lu slice=%lu mip=%lu origin=%lu,%lu,%lu size=%lux%lux%lu source=%lu row=%lu image=%lu bytes=%lu\n",
                dest.pixelFormat,dest.textureType,slice,mip,origin.x,origin.y,origin.z,
                size.width,size.height,size.depth,offset,rowPitch,imagePitch,footprint);
    } else fail("upload resource type unsupported",135);
    [list barrierAfterStages:AllStages beforeStages:AllStages];
    // Source belongs to the original legacy allocator/residency mechanism; the
    // existing per-submission allocator pin plus native retains keep it alive.
    [retained addObject:source];
}

typedef struct {
    NSUInteger width,height,samples;
    bool hasAttachments;
    id<MTLBuffer> index;
    NSUInteger indexOffset,indexType;
    unsigned d3dTopology;
} GraphicsBindings;

static void validateAttachment(id<MTLTexture> texture, NSUInteger first, NSUInteger count,
                               GraphicsBindings *bindings, unsigned op) {
    if(!texture) return;
    if((texture.textureType!=MTLTextureType2D && texture.textureType!=MTLTextureType2DArray) ||
       texture.sampleCount!=1 || !count || first>=texture.arrayLength ||
       count>texture.arrayLength-first)
        fail("graphics attachments require single-sample 2D/2DArray views",op);
    if(!bindings->hasAttachments) {
        bindings->width=texture.width; bindings->height=texture.height;
        bindings->samples=texture.sampleCount; bindings->hasAttachments=true;
    } else if(bindings->width!=texture.width || bindings->height!=texture.height ||
              bindings->samples!=texture.sampleCount)
        fail("graphics attachment dimensions/sample mismatch",op);
}
static void applyAttachments(id<MDEBridgeAPI> list, NSMutableArray *retained,
                             uintptr_t state, GraphicsBindings *bindings) {
    unsigned count=u32(state+0x9c);
    if(count>8) fail("color attachment count",6);
    MDEColor colors[8]={0}; MDEDepth depth={0}; MDEStencil stencil={0};
    bindings->hasAttachments=false;
    bindings->width=bindings->height=0; bindings->samples=1;
    for(unsigned i=0;i<count;++i) {
        uintptr_t descriptor=state+0x0c+i*18;
        id<MTLTexture> texture=(id)(uintptr_t)u64(descriptor);
        colors[i]=(MDEColor){texture,u16(descriptor+12),u16(descriptor+14),MTLLoadActionLoad,{0}};
        if(texture) {
            if(!(texture.usage&MTLTextureUsageRenderTarget) || depthStencilPlanes(texture.pixelFormat))
                fail("invalid color attachment",6);
            validateAttachment(texture,colors[i].depthPlane,colors[i].arrayLength,bindings,6);
            [retained addObject:texture];
        }
    }
    id<MTLTexture> ds=(id)(uintptr_t)u64(state+0xa0);
    if(ds) {
        uint8_t planes=depthStencilPlanes(ds.pixelFormat);
        if(!planes) fail("depth attachment pixel format unsupported",6);
        unsigned first=u16(state+0xac),length=u16(state+0xae);
        validateAttachment(ds,first,length,bindings,6);
        if(planes&2) depth=(MDEDepth){ds,first,length,MTLLoadActionLoad,0};
        if(planes&4) stencil=(MDEStencil){ds,first,length,MTLLoadActionLoad,0};
        [retained addObject:ds];
    }
    uint32_t samples=(uint32_t)bindings->samples;
    memcpy((void *)(state+0xc0),&samples,4);
    [list setRenderAttachments:colors colorAttachmentCount:count
               depthAttachment:depth stencilAttachment:stencil];
    trace("GRAPHICS attachments colors=%u depth=%d stencil=%d size=%lux%lu\n",
            count,depth.texture!=nil,stencil.texture!=nil,bindings->width,bindings->height);
}
static void setIndexBuffer(id<MDEBridgeAPI> list, NSMutableArray *retained,
                           GraphicsBindings *bindings, uintptr_t p, uint64_t size) {
    if(size!=32) fail("index buffer layout",12);
    id<MTLBuffer> buffer=(id)(uintptr_t)u64(p+8);
    unsigned format=u32(p+24);
    NSUInteger offset=u32(p+28),type=format==42 ? MTLIndexTypeUInt32 : MTLIndexTypeUInt16;
    if(buffer && (format!=42 && format!=57)) fail("index format requires R16_UINT/R32_UINT",12);
    NSUInteger bytes=type==MTLIndexTypeUInt32 ? 4 : 2;
    if(buffer && (offset>buffer.length || offset%bytes)) fail("index buffer offset/alignment",12);
    bindings->index=buffer; bindings->indexOffset=offset; bindings->indexType=type;
    [list setIndexBuffer:buffer ? buffer.gpuAddress+offset : 0 indexType:type
                   size:buffer ? buffer.length-offset : 0];
    if(buffer) [retained addObject:buffer];
}
static void clearRenderTarget(uintptr_t base,id<MDEBridgeAPI> list,NSMutableArray *retained,
                              uintptr_t p,uint64_t size) {
    if(size<48 || u32(p+0x2c)>4096 || size!=48+16*(uint64_t)u32(p+0x2c))
        fail("RTV clear layout",8);
    id<MTLTexture> texture=(id)(uintptr_t)u64(p+8);
    if(!texture || depthStencilPlanes(texture.pixelFormat)) fail("RTV clear texture",8);
    GraphicsBindings bounds={0};
    NSUInteger first=u16(p+0x14),count=u16(p+0x16);
    validateAttachment(texture,first,count,&bounds,8);
    uint32_t format=u32(p+0x10);
    if(format>=192) fail("RTV clear DXGI format",8);
    unsigned flags=u32(base+0x55fd18+format*88+56);
    MDEClear value={0};
    for(unsigned i=0;i<4;++i) {
        float f=f32(p+0x1c+i*4);
        if(!isfinite(f)) fail("nonfinite RTV clear value unsupported",8);
        if(flags&0x40) {
            if((double)f<INT32_MIN || (double)f>INT32_MAX) fail("signed RTV clear out of range",8);
            value.color.u[i]=(uint32_t)(int32_t)f;
        } else if(flags&0x80) {
            if((double)f>UINT32_MAX) fail("unsigned RTV clear out of range",8);
            value.color.u[i]=(uint32_t)fmaxf(0,f);
        } else value.color.f[i]=f;
    }
    if(!(flags&0xc0))
        ((void (*)(NSUInteger,float *))(base+0x184b4c))(texture.pixelFormat,value.color.f);
    MDEView view={0,1,(uint16_t)first,(uint16_t)count,1};
    [list barrierAfterStages:AllStages beforeStages:AllStages];
    unsigned rects=u32(p+0x2c);
    for(unsigned i=0;i<(rects ? rects : 1);++i) {
        NSUInteger x=0,y=0,r=texture.width,b=texture.height;
        if(rects) {
            uintptr_t rect=p+48+i*16;
            x=MIN(r,(NSUInteger)MAX(0,(int32_t)u32(rect)));
            y=MIN(b,(NSUInteger)MAX(0,(int32_t)u32(rect+4)));
            r=MIN(r,(NSUInteger)MAX(0,(int32_t)u32(rect+8)));
            b=MIN(b,(NSUInteger)MAX(0,(int32_t)u32(rect+12)));
            if(r<=x || b<=y) continue;
        }
        [list clearTexture:texture value:value view:view region:MTLRegionMake2D(x,y,r-x,b-y)];
    }
    [retained addObject:texture];
}
typedef struct { uint8_t bytes[24]; } MeshDrawUniforms;
_Static_assert(sizeof(MeshDrawUniforms)==24,"native DrawPrimitivesUniforms ABI");

static void bindGraphicsArguments(id<MDEBridgeAPI> list,NSMutableArray *retained,
                                   uintptr_t state,uintptr_t pipeline,bool tessellation,unsigned op) {
    // Original D3D11CommandEncoder::SetRenderBindings jump table (0xd20dc):
    // VS=object(2), HS=object(3), DS=mesh(3), GS=mesh(2), PS=fragment(2).
    // Numbers in parentheses are buffer slots, not MPL bind-point masks.
    const NSUInteger points[5]={tessellation ? 2 : 1,2,4,4,8};
    const NSUInteger indices[5]={2,3,3,2,2};
    unsigned active=u8(pipeline+0x330);
    for(unsigned stage=0;stage<5;++stage) {
        if(!(active&(1u<<stage))) continue;
        if(stage==3 || (!tessellation && stage!=0 && stage!=4))
            fail("unsupported graphics shader stage",op);
        uintptr_t reflection=u64(pipeline+0x478+stage*8);
        if(!reflection || !u32(reflection+0x8c)) continue;
        id<MTLBuffer> buffer=(id)(uintptr_t)u64(state+0x7d8+stage*8);
        NSUInteger offset=u32(state+0x800+stage*4);
        if(!buffer || offset>=buffer.length) fail("missing graphics stage arguments",op);
        [list setAddress:buffer.gpuAddress+offset atIndex:indices[stage] toBindPoints:points[stage]];
        [list beginUsingBuffer:buffer inStages:3 withAccess:ReadAccess];
        [retained addObject:buffer];
    }
    uint64_t zero=0;
    NSUInteger heapPoints=tessellation ? (2|4|8) : (1|8);
    [list setBytes:&zero length:8 atIndex:0 toBindPoints:heapPoints];
    [list setBytes:&zero length:8 atIndex:1 toBindPoints:heapPoints];
}
static MeshDrawUniforms prepareTessellation(uintptr_t base,id<MDEBridgeAPI> list,
                                            NSMutableArray *retained,uintptr_t state,uintptr_t pipeline,
                                            GraphicsBindings *bindings,id native,bool indexed,unsigned op) {
    uintptr_t device=u64(pipeline+8);
    unsigned indexFormat=indexed ? (bindings->indexType==MTLIndexTypeUInt32 ? 2 : 1) : 0;
    uint64_t indexAddress=indexed && bindings->index ?
        bindings->index.gpuAddress+bindings->indexOffset : 0;
    MeshDrawUniforms (*uniforms)(void *,unsigned,void *,unsigned,uint64_t)=(void *)(base+0x146e71);
    MeshDrawUniforms result=uniforms((void *)device,indexFormat,(void *)pipeline,u8(state+0x650),indexAddress);
    uint32_t objectThreads=0,meshThreads=0;
    ((void (*)(void *,void *,unsigned,const void *,uint32_t *,uint32_t *))(base+0x147194))
        ((void *)device,(void *)pipeline,u8(state+0x650),&result,&objectThreads,&meshThreads);
    if(!objectThreads || !meshThreads || !u16((uintptr_t)&result+6))
        fail("invalid reflection-derived tessellation threadgroups",op);
    unsigned controlPoints=u8((uintptr_t)&result+3);
    if(bindings->d3dTopology<33 || bindings->d3dTopology>64 ||
       controlPoints!=bindings->d3dTopology-32)
        fail("patch topology does not match hull shader input control points",op);
    // Reuse D3DMetal's initialized tessellator tables and residency; never invent
    // a table layout or allocate a per-draw replacement.
    id<MTLBuffer> tables=(id)(uintptr_t)u64(device+0x210);
    if(!tables || u8(pipeline+0x6c)!=1)
        fail("native tessellator tables/pipeline mode unavailable",op);
    [retained addObject:tables];
    [list setThreadgroupMemoryLength:u32(pipeline+0x2b5) atIndex:0 toBindPoints:2];
    [list setAddress:tables.gpuAddress atIndex:7 toBindPoints:2|4];
    [list beginUsingBuffer:tables inStages:3 withAccess:ReadAccess];
    [list setMeshPipelineState:native threadsPerObjectThreadGroup:MTLSizeMake(objectThreads,1,1)
      threadsPerMeshThreadGroup:MTLSizeMake(meshThreads,1,1) sampleCount:bindings->samples
            objectResourceUsage:0xf meshResourceUsage:0xf fragmentResourceUsage:0xf];
    trace("TESSELLATION pipeline=%s cp=%u groupObject=%u groupMesh=%u objectMemory=%u tables=%s\n",
            object_getClassName(native),controlPoints,objectThreads,meshThreads,u32(pipeline+0x2b5),
            object_getClassName(tables));
    return result;
}
static void drawGraphics(uintptr_t base,id<MDEBridgeAPI> list,NSMutableArray *retained,
                          uintptr_t state,GraphicsBindings *bindings,uintptr_t p,uint64_t size,unsigned op) {
    bool indexed=op==21;
    if(size!=(indexed ? 32 : 24) || !bindings->hasAttachments)
        fail("draw layout/no supported attachment",op);
    NSUInteger count=u32(p+8),instances=u32(p+12);
    if(!count || !instances) return; // D3D no-op draws.
    uintptr_t pipeline=u64(state+0x648);
    if(!pipeline || u8(pipeline+0x28))
        fail("graphics pipeline unavailable",op);
    bool mesh=u32(pipeline+0x44)==1;
    bool tessellation=mesh && u8(pipeline+0x328)==1 && !u8(pipeline+0x32b) &&
                      !u8(pipeline+0x32a) && !u8(pipeline+0x32e);
    if(mesh && !tessellation)
        fail("mesh emulation currently supports HS/DS without GS or stream output",op);
    id native=((id (*)(void *,void *))(base+0x1288d4))((void *)pipeline,(void *)state);
    if(!native) fail("graphics pipeline compile failed",op);
    [retained addObject:native];
    MeshDrawUniforms uniforms={0};
    if(tessellation)
        uniforms=prepareTessellation(base,list,retained,state,pipeline,bindings,native,indexed,op);
    else {
        [list setRenderPipelineState:native sampleCount:bindings->samples
                 vertexResourceUsage:0 fragmentResourceUsage:0];
        [list setPrimitiveTopology:u8(state+0x650)];
    }
    bindGraphicsArguments(list,retained,state,pipeline,tessellation,op);
    NSUInteger viewportBytes=u64(state+0x668)-u64(state+0x660);
    NSUInteger scissorBytes=u64(state+0x680)-u64(state+0x678);
    if(viewportBytes%sizeof(MTLViewport) || viewportBytes>16*sizeof(MTLViewport) ||
       scissorBytes%sizeof(MTLScissorRect) || scissorBytes>16*sizeof(MTLScissorRect))
        fail("viewport/scissor state vector",op);
    NSUInteger viewportCount=viewportBytes/sizeof(MTLViewport),scissorCount=scissorBytes/sizeof(MTLScissorRect);
    if(!viewportCount) return;
    [list setViewports:(void *)(uintptr_t)u64(state+0x660) count:viewportCount];
    MTLScissorRect scissors[16]={0};
    for(NSUInteger i=0;i<viewportCount;++i) {
        MTLScissorRect r={0,0,bindings->width,bindings->height};
        if(i<scissorCount) readMemory(u64(state+0x678)+i*sizeof r,&r,sizeof r);
        int64_t left=(int64_t)r.x,top=(int64_t)r.y;
        int64_t right=left+(int64_t)r.width,bottom=top+(int64_t)r.height;
        r.x=MIN((NSUInteger)MAX(INT64_C(0),left),bindings->width);
        r.y=MIN((NSUInteger)MAX(INT64_C(0),top),bindings->height);
        NSUInteger xEnd=MIN((NSUInteger)MAX(INT64_C(0),right),bindings->width);
        NSUInteger yEnd=MIN((NSUInteger)MAX(INT64_C(0),bottom),bindings->height);
        r.width=xEnd>r.x ? xEnd-r.x : 0; r.height=yEnd>r.y ? yEnd-r.y : 0;
        scissors[i]=r;
    }
    [list setScissorRects:scissors count:viewportCount];
    [list setCullMode:u64(state+0x798)];
    [list setTriangleFillMode:u64(state+0x7a0)];
    [list setDepthClipMode:u64(state+0x7a8)];
    [list setFrontFacingWinding:u64(state+0x7b0)];
    [list setDepthBias:(float)(int32_t)u32(state+0x7b8)
            slopeScale:f32(state+0x7bc) clamp:f32(state+0x7c0)];
    id depth=(id)(uintptr_t)u64(state+0x7c8);
    if(!u8(state+0x7c4))
        depth=((id (*)(void *,void *))(base+0x1288f2))((void *)pipeline,(void *)state);
    [list setDepthStencilState:depth];
    if(depth) [retained addObject:depth];
    [list setStencilFrontReferenceValue:u32(state+0x654) backReferenceValue:u32(state+0x654)];
    // This framework uses manual vertex fetch: slot 6 contains an array of
    // {GPU address, uint32 byteLength, uint32 stride}, not one native buffer per slot.
    unsigned vertexSlots=u16(pipeline+0x28c);
    if(vertexSlots>32) fail("vertex table slot count",op);
    if(vertexSlots) {
        struct { uint64_t address; uint32_t length,stride; } table[32]={0};
        for(unsigned i=0;i<vertexSlots;++i) {
            table[i].address=u64(state+0xc8+i*40);
            table[i].length=u32(state+0xe8+i*40);
            table[i].stride=u32(state+0xe0+i*40);
        }
        [list setBytes:table length:vertexSlots*16 atIndex:6 toBindPoints:tessellation ? 2 : 1];
    }
    [list barrierAfterStages:AllStages beforeStages:AllStages];
    if(indexed) {
        NSUInteger stride=bindings->indexType==MTLIndexTypeUInt32 ? 4 : 2;
        NSUInteger first=u32(p+16),capacity=bindings->index ?
            (bindings->index.length-bindings->indexOffset)/stride : 0;
        if(!bindings->index || first>capacity || count>capacity-first)
            fail("indexed draw index range",op);
        [list beginUsingBuffer:bindings->index inStages:3 withAccess:ReadAccess];
        if(!tessellation)
            [list drawIndexedPrimitivesWithIndexCount:count baseIndex:first instanceCount:instances
                                          baseVertex:(int32_t)u32(p+20) baseInstance:u32(p+24)];
    } else if(!tessellation) {
        [list drawPrimitivesWithVertexStart:u32(p+16) vertexCount:count
                              instanceCount:instances baseInstance:u32(p+20)];
    }
    if(tessellation) {
        uint32_t params[5]={u32(p+8),u32(p+12),u32(p+16),u32(p+20),indexed ? u32(p+24) : 0};
        [list setBytes:params length:sizeof params atIndex:4 toBindPoints:2|4];
        [list setBytes:&uniforms length:sizeof uniforms atIndex:5 toBindPoints:2|4];
        NSUInteger verticesPerGroup=u16((uintptr_t)&uniforms+6);
        NSUInteger groups=(count+verticesPerGroup-1)/verticesPerGroup;
        [list drawMeshThreadgroups:MTLSizeMake(groups,instances,1)];
        trace("TESSELLATION draw indexed=%d vertices=%lu instances=%lu groups=%lu base=%d startInstance=%u\n",
                indexed,count,instances,groups,indexed ? (int32_t)u32(p+20) : (int32_t)u32(p+16),
                indexed ? u32(p+24) : u32(p+20));
    }
    trace("GRAPHICS draw opcode=%u indexed=%d count=%lu instances=%lu vertexSlots=%u pipeline=%s\n",
            op,indexed,count,instances,vertexSlots,object_getClassName(native));
    [list barrierAfterStages:3 beforeStages:AllStages];
}

static void transitionBarrier(id<MDEBridgeAPI> list,NSMutableArray *retained,
                               uintptr_t p,uint64_t commandSize) {
    // EncodeTransitionBarrier (0x1475b7) passes option=0, not a split barrier:
    // type +8, native resource +0x10, Subresource.index +0x18,
    // packed ResourceState before/after +0x20/+0x24, producer-position hint +0x28.
    if(commandSize!=48) fail("transition barrier layout",25);
    unsigned type=u8(p+8);
    id resource=(id)(uintptr_t)u64(p+0x10);
    uint32_t subresource=u32(p+0x18),before=u32(p+0x20),after=u32(p+0x24);
    uint64_t producer=u64(p+0x28);
    if(!resource || (type!=1 && type!=2)) fail("transition requires native texture/buffer",25);
    // ResourceState is {stageMask:uint8, accessMask:uint16, usage:uint8}.
    // Do not reinterpret it as D3D12_RESOURCE_STATES or as the differently-sized
    // MDE/MPLBarrierScope. Unknown stages/usages are explicitly rejected.
    for(unsigned i=0;i<2;++i) {
        uint32_t state=i ? after : before;
        if((state&0xff&~AllStages) || (state>>24)>2 ||
           (((state>>8)&0xffff)&~0xfff))
            fail("transition state encoding unsupported",25);
    }
    NSUInteger mip=0,slice=0;
    uint8_t planes=0;
    if(type==1) {
        id<MTLTexture> texture=resource;
        id<MTLTexture> root=texture;
        while(root.parentTexture) root=root.parentTexture;
        NSUInteger mips=root.mipmapLevelCount,slices=copySlices(root,25);
        planes=depthStencilPlanes(root.pixelFormat);
        if(!planes) planes=1;
        if(!mips || mips>32 || texture.sampleCount!=1)
            fail("transition texture mip/sample layout",25);
        if(subresource!=UINT32_MAX) {
            // This hook consumes D3D11 commands (API=1). Its tracker records a
            // logical mip+slice*mipCount, including D32S8: selected mip=1,slice=1
            // of 3 mips is index 4. The depth-plane interleaving in the old
            // encoder's API=2 attachment-optimization branch does NOT apply.
            // Plane metadata is conservatively the entire native resource.
            mip=subresource%mips; slice=subresource/mips;
            if(slice>=slices) fail("transition texture subresource bounds",25);
        }
    } else if(subresource!=0 && subresource!=UINT32_MAX)
        fail("transition buffer subresource bounds",25);
    [retained addObject:resource];
    // Correctness-first lowering: a real MPL all-stages dependency at the current
    // command position. It is intentionally stronger than this one subresource's
    // requested transition. StageBarrier flushes pending fragment clears and MPL
    // generates encoder/cross-submission dependencies; never call the MTL3 helper.
    // producer is only an old-recorder scheduling hint; not moving the barrier
    // backwards avoids relying on the old encoder's command-offset numbering.
    [list barrierAfterStages:AllStages beforeStages:AllStages];
    trace("TRANSITION25 type=%u resource=%p sub=%u mip=%lu slice=%lu planes=%u before=%08x after=%08x producer=%llu lowering=MPL_ALL_STAGES\n",
            type,resource,subresource,mip,slice,planes,before,after,(unsigned long long)producer);
}

static void openReport(void) {
            const char *flag=getenv("D3DM_BRIDGE_TRACE");
            traceEnabled=flag && strcmp(flag,"0")!=0;
            flag=getenv("D3DM_BRIDGE_SAFE_READ");
            safeReads=flag && strcmp(flag,"0")!=0;
            flag=getenv("D3DM_BRIDGE_TIMING");
            timingEnabled=flag && strcmp(flag,"0")!=0;
            const char *path=getenv("D3DM_BRIDGE_TRANSLATE_LOG");
            report = fopen(path ? path : "/dev/stderr", "w");
            if (!report) fail("cannot open translation log", 0);
            setvbuf(report,NULL,_IOFBF,128*1024);
            fprintf(report,"CONFIG trace=%d safeReads=%d timing=%d barriers=unchanged\n",
                    traceEnabled,safeReads,timingEnabled);
            fflush(report);
            fprintf(stderr,"BRIDGE runtime: trace=%d safeReads=%d timing=%d; barriers unchanged\n",
                    traceEnabled,safeReads,timingEnabled);
            if(traceEnabled) for (NSString *name in @[@"MDECommandList", @"MDEContext", @"MDECommandReplayer"]) {
                unsigned count=0;
                Method *methods=class_copyMethodList(NSClassFromString(name),&count);
                for(unsigned i=0;i<count;i++)
                    fprintf(report,"ABI %s %s %s\n",name.UTF8String,sel_getName(method_getName(methods[i])),
                            method_getTypeEncoding(methods[i]));
                free(methods);
            }
}
void bridgeEncode(uintptr_t base, void *closure, void **commandPtr) {
    @autoreleasepool {
        pthread_once(&reportOnce,openReport);
        uint64_t encodeStart=timingEnabled ? clock_gettime_nsec_np(CLOCK_UPTIME_RAW) : 0;
        unsigned batch=__atomic_add_fetch(&batches,1,__ATOMIC_RELAXED);
        uintptr_t command = u64((uintptr_t)commandPtr);
        uintptr_t worker = u64((uintptr_t)closure + 8);
        uintptr_t queue = u64(worker+0x10), device = u64(queue+0x10);
        if (u8(worker+0x1a) != 1 || !u64(device+0xcc8)) fail("not an MPL queue", 0);
        NSMutableArray *owner=(id)(uintptr_t)u64(command+0x30);
        if (!owner) { owner=[NSMutableArray new]; store(command+0x30,(uintptr_t)owner); }
        if (![owner isKindOfClass:[NSMutableArray class]]) fail("submission ownership array",0);
        BridgeSubmission *submission=[BridgeSubmission new];
        submission->number=batch;
        [owner addObject:submission];
        NSMutableArray *retained=submission->objects;
        [submission release];
        uintptr_t scratch=((uintptr_t (*)(void *))(base+0x16f95c))((void *)queue);
        uintptr_t renderState=u64(scratch+0x20);
        // Scratch object is used only by verified state decoders, never MTL3 encoders.
        ((void (*)(void *))(base+0x196ff6))((void *)scratch);
        id<MDEBridgeAPI> context = (id)(uintptr_t)u64(device+0xcc8);
        id allocator = [context newCommandAllocator];
        if (!allocator) fail("MPL allocator unavailable", 0);
        [retained addObject:allocator];
        NSMutableArray *lists = [NSMutableArray array];
        uintptr_t first = u64(command+0x18), end = u64(command+0x20);
        if (end<first || end-first>8*256 || (end-first)%8) fail("bad list array", 0);
        trace("BATCH %u lists=%lu nativeOwners=%lu\n", batch, (end-first)/8,owner.count); traceFlush();
        if(traceEnabled && batch<=6) for(id object in owner)
            trace("OWNER batch=%u class=%s\n",batch,object_getClassName(object));
        for (uintptr_t entry=first; entry<end; entry+=8) {
            uintptr_t old = u64(entry), sentinel = old+0x58;
            if (u64(old)-base != 0x4f1eb0) fail("not D3D11CommandListMTL", 0);
            [submission pinLegacyAllocator:u64(old+0x18)];
            id<MDEBridgeAPI> list = [context newCommandList];
            [list reset:allocator];
            [lists addObject:list]; [retained addObject:list];
            NSMutableArray *writtenBuffers = [NSMutableArray array];
            resetRenderState(base,renderState);
            GraphicsBindings graphics={0};
            unsigned chunkCount=0, opCount=0;
            for (uintptr_t node=u64(sentinel+8); node!=sentinel; node=u64(node+8)) {
                if (++chunkCount>4096) fail("bad chunk chain", 0);
                uintptr_t data=u64(node+0x10), finish=u64(node+0x18);
                if (finish<data || finish-data>64*1024*1024) fail("bad chunk bounds", 0);
                if(traceEnabled && batch<=6) {
                  // RAW records use multiple stdio calls; keep concurrent completion
                  // records from being spliced into a hex payload.
                  flockfile(report);
                  for(uintptr_t p=data;p<finish;) {
                    uint64_t h=u64(p), n=h&UINT64_C(0xffffffffffff);
                    if(n<8||n>finish-p) fail("bad command preview",0);
                    fprintf(report,"RAW opcode=%llu size=%llu ",h>>56,n);
                    for(size_t k=8;k<n&&k<256;k++) fprintf(report,"%02x",u8(p+k));
                    fprintf(report,"\n"); p+=n;
                  }
                  funlockfile(report);
                }
                for (uintptr_t p=data; p<finish;) {
                    uint64_t header=u64(p), size=header&UINT64_C(0xffffffffffff);
                    unsigned op=header>>56;
                    if (size<8 || size>finish-p || size%8 || ++opCount>100000) fail("bad command",op);
                    trace("OP %u size=%llu\n",op,(unsigned long long)size); traceFlush();
                    switch(op) {
                    case 0:
                        if(size!=8) fail("empty command layout",op);
                        break;
                    case 3: {
                        if (size!=16) fail("stencil size",op);
                        decodeState(base,scratch,p,op);
                        [list setStencilFrontReferenceValue:u32(p+8) backReferenceValue:u32(p+8)];
                        break;
                    }
                    case 4: {
                        if (size!=24) fail("blend size",op);
                        float values[4]; readMemory(p+8,values,sizeof values);
                        [list setBlendColorRed:values[0] green:values[1] blue:values[2] alpha:values[3]];
                        break;
                    }
                    case 5: {
                        if(size!=24 || u64(p+8)) fail("clear state pipeline",op);
                        [list clearState];
                        decodeState(base,scratch,p,op);
                        memset(&graphics,0,sizeof graphics);
                        applyAttachments(list,retained,renderState,&graphics);
                        [writtenBuffers removeAllObjects];
                        break;
                    }
                    case 1: case 2:
                        if (size<16 || u32(p+8)>16 ||
                            size!=((12+(op==1 ? 24 : 16)*(uint64_t)u32(p+8)+7)&~UINT64_C(7)))
                            fail("viewport/scissor layout",op);
                        decodeState(base,scratch,p,op);
                        break;
                    case 11: case 14: case 133: case 134:
                        if (size!=((op==14 || op==134) ? 24 : 16)) fail("graphics state layout",op);
                        if(op==11) {
                            unsigned topology=u32(p+8);
                            if((topology<1 || topology>5) && (topology<33 || topology>64))
                                fail("unsupported topology (adjacency requires GS)",op);
                            graphics.d3dTopology=topology;
                        }
                        decodeState(base,scratch,p,op);
                        break;
                    case 132: {
                        if(size<16) fail("vertex buffers layout",op);
                        unsigned count=__builtin_popcount(u32(p+8));
                        if(size!=16+24*count) fail("vertex buffers layout",op);
                        decodeState(base,scratch,p,op);
                        break;
                    }
                    case 12:
                        setIndexBuffer(list,retained,&graphics,p,size);
                        break;
                    case 13: {
                        if(size<16 || u32(p+8)>32 || u32(p+12)>32-u32(p+8) ||
                           size!=16+24*(uint64_t)u32(p+12)) fail("generic vertex buffers layout",op);
                        decodeState(base,scratch,p,op);
                        break;
                    }
                    case 6: {
                        if(size<56 || u32(p+0x34)>8 ||
                           size!=((56+18*(uint64_t)u32(p+0x34)+7)&~UINT64_C(7)))
                            fail("render target layout",op);
                        decodeState(base,scratch,p,op);
                        applyAttachments(list,retained,renderState,&graphics);
                        break;
                    }
                    case 8: {
                        clearRenderTarget(base,list,retained,p,size);
                        break;
                    }
                    case 9: {
                        clearDepthStencil(list,retained,p,size);
                        break;
                    }
                    case 7: // Unbind all SO slots. Non-null SO bindings are not supported.
                        if (size!=144 || u32(p+8)!=0 || u32(p+12)!=4) fail("SO layout",op);
                        for (size_t i=16;i<size;i+=32)
                            if (u64(p+i) || u64(p+i+16)) fail("SO binding",op);
                        break;
                    case 25:
                        transitionBarrier(list,retained,p,size);
                        break;
                    case 26: // Same conservative lowering as resource transitions.
                        if (size!=16 || (u8(p+8)&~AllStages) || (u8(p+9)&~AllStages))
                            fail("internal barrier stage encoding",op);
                        if(u8(p+8)) [list barrierAfterStages:AllStages beforeStages:AllStages];
                        trace("INTERNAL26 before=%u after=%u lowering=MPL_ALL_STAGES\n",u8(p+8),u8(p+9));
                        break;
                    case 10: { // Buffer UAV clear; no texture/rect/mixed-channel conversion yet.
                        if(size!=64 || u64(p+16) || u32(p+56)) fail("non-buffer/rect UAV clear",op);
                        uintptr_t resource=u64(p+32), table=u64(resource);
                        if(u8(resource+0x52)!=2) fail("UAV resource is not buffer",op);
                        void *(*subresource)(void*) = (void*(*)(void*))(uintptr_t)u64(table+0x20);
                        uintptr_t sub=(uintptr_t)subresource((void*)resource);
                        id<MTLBuffer> buffer=(id)(uintptr_t)u64(sub);
                        uint64_t address=u64(p+8), count=u64(p+24);
                        if(!buffer || address<buffer.gpuAddress || count>buffer.length ||
                           address-buffer.gpuAddress>buffer.length-count) fail("UAV bounds",op);
                        uint32_t value=u32(p+40);
                        for (unsigned k=1;k<4;k++) if(u32(p+40+k*4)!=value) fail("mixed UAV values",op);
                        [list fillBuffer:buffer range:NSMakeRange(address-buffer.gpuAddress,count) value:value];
                        [writtenBuffers addObject:buffer]; [retained addObject:buffer];
                        break;
                    }
                    case 15: {
                        if(size!=24) fail("pipeline size",op);
                        uintptr_t pipeline=u64(p+8);
                        if(u8(pipeline+0x28)) fail("unsupported compute pipeline mode",op);
                        if(!u8(pipeline+0x51)) {
                            void(*compile)(void*,BOOL)=(void(*)(void*,BOOL))(base+0x123a50);
                            compile((void*)pipeline,NO);
                        }
                        id<MTLComputePipelineState> state=(id)(uintptr_t)u64(pipeline+0x48);
                        if(!state) fail("compute pipeline compile failed",op);
                        MTLSize group; readMemory(pipeline+0xb8,&group,sizeof group);
                        if(!group.width||!group.height||!group.depth) fail("invalid threadgroup size",op);
                        trace("MPL pipeline=%s group=%lux%lux%lu\n",
                                object_getClassName(state),group.width,group.height,group.depth); traceFlush();
                        [list setComputePipelineState:state threadsPerThreadGroup:group
                                        resourceUsage:u32(pipeline+0x98)];
                        uint64_t zero=0;
                        [list setBytes:&zero length:8 atIndex:0 toBindPoints:ComputeBinding];
                        [list setBytes:&zero length:8 atIndex:1 toBindPoints:ComputeBinding];
                        [retained addObject:state];
                        break;
                    }
                    case 131: {
                        unsigned stage=u8(p+8);
                        if(size!=32 || stage>5 || stage==3) fail("unsupported argument stage (GS)",op);
                        id<MTLBuffer> buffer=(id)(uintptr_t)u64(p+16);
                        uint64_t offset=stage==5 ? u64(p+24) : u32(p+24);
                        if(!buffer || offset>=buffer.length) fail("argument buffer bounds",op);
                        if(stage==5)
                            [list setAddress:buffer.gpuAddress+offset atIndex:2 toBindPoints:ComputeBinding];
                        else decodeState(base,scratch,p,op); // Resolve object/mesh slot at draw time.
                        [list beginUsingBuffer:buffer inStages:stage==5 ? ComputeStage : 3 withAccess:ReadAccess];
                        [retained addObject:buffer];
                        break;
                    }
                    case 20: case 21: {
                        drawGraphics(base,list,retained,renderState,&graphics,p,size,op);
                        break;
                    }
                    case 22: {
                        if(size!=24 || !writtenBuffers.count) fail("dispatch resources untracked",op);
                        for(id buffer in writtenBuffers)
                            [list beginUsingBuffer:buffer inStages:ComputeStage withAccess:WriteAccess];
                        [list dispatchThreadgroups:MTLSizeMake(u32(p+8),u32(p+12),u32(p+16))];
                        [list barrierAfterStages:ComputeStage beforeStages:AllStages];
                        break;
                    }
                    case 16: {
                        if(size!=48) fail("copy size",op);
                        id<MTLBuffer> dest=(id)(uintptr_t)u64(p+8), source=(id)(uintptr_t)u64(p+24);
                        uint64_t destOff=u64(p+16), sourceOff=u64(p+32), size=u64(p+40);
                        if(!dest||!source||size>dest.length||size>source.length||
                           destOff>dest.length-size||sourceOff>source.length-size) fail("copy bounds",op);
                        [list copyFromBuffer:source sourceOffset:sourceOff
                                    toBuffer:dest destinationOffset:destOff size:size];
                        [retained addObject:source]; [retained addObject:dest];
                        break;
                    }
                    case 17: {
                        copyTextureRegion(list,retained,p,size);
                        break;
                    }
                    case 135: {
                        updateSubresource(list,retained,p,size);
                        break;
                    }
                    default: fail("opcode not translated",op);
                    }
                    p+=size;
                }
            }
            NSError *error=nil;
            if (![list close:&error]) {
                fprintf(report,"MPL close: %s\n",error.description.UTF8String); fail("MPL close failed",0);
            }
            [list release];
        }
        uint64_t decodeEnd=timingEnabled ? clock_gettime_nsec_np(CLOCK_UPTIME_RAW) : 0;
        CommandPair (*acquire)(void*,void*)=(CommandPair(*)(void*,void*))(base+0x63f54);
        CommandPair pair=acquire((void*)device,(void*)(device+0xc50));
        id<MTL4CommandBuffer> buffer=(id)pair.buffer;
        [buffer beginCommandBufferWithAllocator:(id)pair.allocator];
        id (*getReplayer)(void*)=(id(*)(void*))(base+0x16f9bc);
        id<MDEBridgeAPI> replayer=getReplayer((void*)queue);
        NSError *error=nil;
        id statistics=[[NSClassFromString(@"MDEReplayStatistics") alloc] init];
        BOOL okay=[replayer encodeCommandLists:lists toCommandBuffer:buffer
                          reportingStatistics:statistics error:&error];
        if(!okay) {
            fprintf(report,"MPL replay: %s\n",error.description.UTF8String); fail("MPL replay failed",0);
        }
        void (*putReplayer)(void*,id)=(void(*)(void*,id))(base+0x16fa2a);
        putReplayer((void*)queue,replayer);
        [buffer endCommandBuffer];
        resetRenderState(base,renderState);
        ((void (*)(void *,void *))(base+0x16f38c))((void *)queue,(void *)scratch);
        // Keep original queue worker / fences / residency / completion ownership.
        store(command+0xa8,(uintptr_t)pair.buffer);
        store(command+0xb0,(uintptr_t)pair.allocator);
        trace("PASS MPL encoded to %s; handing to original Metal 4 queue\n",object_getClassName(buffer));
        traceFlush();
        if(timingEnabled) {
            uint64_t encodeEnd=clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
            __atomic_add_fetch(&encodeNanoseconds,encodeEnd-encodeStart,__ATOMIC_RELAXED);
            // Opt-in, one record per batch: distinguish legacy -> MDE decoding
            // from MDE -> native encoding. Neither duration is GPU execution time.
            fprintf(report,"TIMING batch=%u decodeWall_ms=%.3f replayWall_ms=%.3f totalWall_ms=%.3f\n",
                    batch,(double)(decodeEnd-encodeStart)/1000000.0,
                    (double)(encodeEnd-decodeEnd)/1000000.0,(double)(encodeEnd-encodeStart)/1000000.0);
            fflush(report);
        }
        unsigned encoded=__atomic_add_fetch(&encodedBatches,1,__ATOMIC_RELAXED);
        if(!traceEnabled && (encoded==1 || !(encoded&1023))) {
            fprintf(report,"MPL buffer=%s\n",object_getClassName(buffer));
            reportSummary("encoded");
        }
        dispatch_semaphore_t ready=(dispatch_semaphore_t)(uintptr_t)u64(command+0x58);
        [statistics release]; [allocator release];
        dispatch_semaphore_signal(ready);
    }
}

__attribute__((destructor)) static void bridgeShutdown(void) {
    // Not all Wine termination paths unload native modules; progress summaries
    // remain useful even if the process exits via _exit and skips this hook.
    if(report) reportSummary("shutdown");
}
