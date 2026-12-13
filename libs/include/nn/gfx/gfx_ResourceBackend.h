#pragma once

#include "engine/engine_Boundary.h"
#include "nn/gfx/gfx_Enum.h"
#include "nvn/nvn_Object.h"
#include "nn/types.h"

namespace nn::gfx {

class ResourceBackend {
public:
    virtual ~ResourceBackend() = default;

    // Device / descriptor handles
    virtual u32 GetDeviceInteger(const void* pDevice, u32 info) = 0;
    /// nvnDeviceGetInteger of an NVN device: the value stays as it was where NVN writes none
    virtual void NvnDeviceGetInteger(const void* pNvnDevice, u32 info, s32* pValue) = 0;
    /// nvnDeviceRegisterFastClearColor: whether the colour is one of the device's fast clears of the NVN format
    virtual bool NvnDeviceRegisterFastClearColor(void* pNvnDevice, const f32* pColor, u32 nvnFormat) = 0;
    virtual void NvnDeviceSetWindowOriginMode(void* pNvnDevice, WindowOriginMode mode) = 0;
    virtual void NvnDeviceSetDepthMode(void* pNvnDevice, DepthMode mode) = 0;
    virtual u64 GetTextureHandle(const void* pDevice, s32 textureId, s32 samplerId) = 0;
    virtual u64 GetImageHandle(const void* pDevice, s32 textureId) = 0;

    // Memory pool
    virtual void MemoryPoolFinalize(void* pPool) = 0;
    virtual u32 MemoryPoolGetFlags(void* pPool) = 0;
    virtual void MemoryPoolFlushMappedRange(void* pPool, s64 offset, u64 size) = 0;
    virtual void MemoryPoolInvalidateMappedRange(void* pPool, s64 offset, u64 size) = 0;
    /// A pool's builder as the engine's texel copies fill it: the NVN device, the defaults, the storage, the flags
    virtual void MemoryPoolBuilderFill(void* pBuilder, void* pNvnDevice, void* pMemory, u64 size, u32 flags) = 0;
    virtual bool MemoryPoolInitialize(void* pPool, const void* pBuilder) = 0;
    /// A pool's builder as agl fills it (agl_memory_pool_init, agl_memory_pool_create): the defaults, the NVN device, the
    /// flags, the storage
    virtual void MemoryPoolBuilderSet(void* pBuilder, void* pNvnDevice, u32 flags, void* pMemory, u64 size) = 0;
    /// The pool's CPU address (the start of its storage as the CPU maps it)
    virtual void* MemoryPoolMap(void* pPool) = 0;
    /// The GPU address of the pool's start, as its buffers see it (nvnMemoryPoolGetBufferAddress)
    virtual u64 MemoryPoolGetBufferAddress(const void* pPool) = 0;
    /// The pool's size (nvnMemoryPoolGetSize)
    virtual u64 MemoryPoolGetSize(const void* pPool) = 0;
    /// nvnMemoryPoolSetDebugLabel
    virtual void MemoryPoolSetDebugLabel(void* pPool, const char* pLabel) = 0;
    /// nvnMemoryPoolMapVirtual: the requests' (NVNmappingRequest, 0x28 bytes each) physical ranges mapped into a virtual
    /// pool
    virtual void MemoryPoolMapVirtual(void* pPool, s32 count, const void* pRequests) = 0;

    // Buffer
    virtual void BufferInit(void* pBuffer, const void* pDevice, void* pPool, s64 offset, u64 size) = 0;
    /// A buffer's builder as the engine's texel copies fill it: the NVN device, the defaults, the storage
    virtual void BufferBuilderFill(void* pBuilder, void* pNvnDevice, void* pPool, s64 offset, u64 size) = 0;
    virtual bool BufferInitialize(void* pBuffer, const void* pBuilder) = 0;
    virtual void BufferFinalize(void* pBuffer) = 0;
    virtual u64 BufferGetAddress(const void* pBuffer) = 0;
    virtual void* BufferMap(const void* pBuffer) = 0;
    virtual void BufferFlushMappedRange(const void* pBuffer, s64 offset, u64 size) = 0;
    virtual void BufferInvalidateMappedRange(const void* pBuffer, s64 offset, u64 size) = 0;

    // Texture & TextureView
    virtual void TextureCalcSizes(const void* pDevice, const TextureDesc& desc, u64* pSize, u64* pAlign,
                                  u64* pZCullSize, u32* pFlags) = 0;
    virtual bool TextureInit(void* pTexture, const void* pDevice, const TextureDesc& desc, void* pPool, s64 offset) = 0;
    virtual void TextureFinalize(void* pTexture) = 0;
    /// The backend's texture builder of the description (NVN's: an NVNtextureBuilder)
    virtual void TextureBuilderFill(void* pBuilder, const void* pDevice, const TextureDesc& desc) = 0;
    virtual u64 TextureBuilderGetZCullStorageSize(const void* pBuilder) = 0;
    /// The virtual pool class a texture of the builder needs
    virtual s32 TextureBuilderGetStorageClass(const NvnTextureBuilderObject* pBuilder) = 0;
    virtual u32 TextureGetTarget(const void* pTexture) = 0;
    virtual s32 TextureGetWidth(const void* pTexture) = 0;
    virtual s32 TextureGetHeight(const void* pTexture) = 0;
    virtual s32 TextureGetDepth(const void* pTexture) = 0;
    virtual u32 TextureGetFormat(const void* pTexture) = 0;
    virtual u32 TextureGetFlags(const void* pTexture) = 0;
    virtual u64 TextureGetAddress(const void* pTexture) = 0;
    virtual void TextureWriteTexels(const void* pTexture, const void* pView, const CopyRegion* pRegion,
                                  const void* pTexels) = 0;
    virtual void TextureReadTexels(const void* pTexture, const void* pView, const CopyRegion* pRegion, void* pTexels) = 0;
    virtual void TextureFlushTexels(const void* pTexture, const void* pView, const CopyRegion* pRegion) = 0;
    virtual void TextureInvalidateTexels(const void* pTexture, const void* pView, const CopyRegion* pRegion) = 0;

    virtual void TextureViewSetDefaults(void* pView) = 0;
    virtual void TextureViewSetTarget(void* pView, u32 target) = 0;
    virtual void TextureViewSetFormat(void* pView, u32 format) = 0;
    virtual void TextureViewSetLevels(void* pView, s32 base, s32 count) = 0;
    virtual void TextureViewSetLayers(void* pView, s32 first, s32 count) = 0;
    virtual void TextureViewSetSwizzle(void* pView, u32 r, u32 g, u32 b, u32 a) = 0;
    virtual void TextureViewSetDepthStencilMode(void* pView, u32 mode) = 0;
    virtual bool TextureViewGetLevels(const void* pView, s32* pBase, s32* pCount) = 0;
    virtual bool TextureViewGetLayers(const void* pView, s32* pFirst, s32* pCount) = 0;
    virtual bool TextureViewGetTarget(const void* pView, u32* pTarget) = 0;

    // Sampler & descriptor pools
    virtual bool SamplerInit(void* pSampler, const void* pDevice, const SamplerDesc& desc) = 0;
    virtual void SamplerFinalize(void* pSampler) = 0;
    virtual void RegisterTexture(void* pPool, s32 id, const void* pTexture, const void* pView) = 0;
    virtual void RegisterSampler(void* pPool, s32 id, const void* pSampler) = 0;
    /// An NVN sampler builder's procs, one each (nn::gfx's SamplerImpl fills it with them), and an NVN sampler's getters
    virtual void SamplerBuilderSetDevice(void* pBuilder, void* pNvnDevice) = 0;
    virtual void SamplerBuilderSetDefaults(void* pBuilder) = 0;
    virtual void SamplerBuilderSetMinMagFilter(void* pBuilder, u32 minFilter, u32 magFilter) = 0;
    virtual void SamplerBuilderSetWrapMode(void* pBuilder, u32 s, u32 t, u32 r) = 0;
    virtual void SamplerBuilderSetLodClamp(void* pBuilder, f32 minLod, f32 maxLod) = 0;
    virtual void SamplerBuilderSetLodBias(void* pBuilder, f32 bias) = 0;
    virtual void SamplerBuilderSetCompare(void* pBuilder, u32 mode, u32 func) = 0;
    virtual void SamplerBuilderSetBorderColor(void* pBuilder, const f32* pColor) = 0;
    virtual void SamplerBuilderSetMaxAnisotropy(void* pBuilder, f32 maxAnisotropy) = 0;
    virtual void SamplerBuilderSetReductionFilter(void* pBuilder, u32 filter) = 0;
    virtual bool SamplerInitialize(void* pSampler, const void* pBuilder) = 0;
    virtual void SamplerGetMinMagFilter(const void* pSampler, u32* pMin, u32* pMag) = 0;
    virtual void SamplerGetWrapMode(const void* pSampler, u32* pS, u32* pT, u32* pR) = 0;
    virtual void SamplerGetLodClamp(const void* pSampler, f32* pMin, f32* pMax) = 0;
    virtual f32 SamplerGetLodBias(const void* pSampler) = 0;
    virtual void SamplerGetCompare(const void* pSampler, u32* pMode, u32* pFunc) = 0;
    virtual void SamplerGetBorderColor(const void* pSampler, f32* pColor) = 0;
    virtual f32 SamplerGetMaxAnisotropy(const void* pSampler) = 0;
    virtual u32 SamplerGetReductionFilter(const void* pSampler) = 0;
    /// The pools' descriptors in a memory pool, from the offset on
    virtual bool SamplerPoolInitialize(void* pPool, void* pMemoryPool, s64 offset, s32 count) = 0;
    virtual bool TexturePoolInitialize(void* pPool, void* pMemoryPool, s64 offset, s32 count) = 0;
    /// A sampler of the filters alone, its builder filled as the engine's descriptor pools fill it (desc_pools_create): the
    /// defaults, the filters, the NVN device
    virtual bool SamplerInitFiltered(void* pSampler, void* pNvnDevice, u32 minFilter, u32 magFilter) = 0;

    // Shader program
    virtual bool ProgramInit(void* pProgram, const void* pDevice) = 0;
    virtual void ProgramFinalize(void* pProgram) = 0;
    virtual bool ProgramSetShaders(void* pProgram, s32 count, const void* pShaders) = 0;
    /// nvnProgramSetShadersExt: 0x18-byte stage records (code address, control, a third word)
    virtual bool ProgramSetShadersExt(void* pProgram, s32 count, const void* pShaders) = 0;
    /// An NVN program builder's procs, one each, and the program made of it (its NVNboolean as NVN gives it)
    virtual void ProgramBuilderSetDefaults(void* pBuilder) = 0;
    virtual void ProgramBuilderSetDevice(void* pBuilder, void* pNvnDevice) = 0;
    virtual void ProgramBuilderSetShaders(void* pBuilder, s32 count, const void* pShaders) = 0;
    virtual u8 ProgramInitializeFromBuilder(void* pProgram, const void* pBuilder) = 0;
    /// An NVN memory pool builder's procs, one each, for a caller whose order no fill above has
    virtual void MemoryPoolBuilderSetDevice(void* pBuilder, void* pNvnDevice) = 0;
    virtual void MemoryPoolBuilderSetDefaults(void* pBuilder) = 0;
    virtual void MemoryPoolBuilderSetFlags(void* pBuilder, u32 flags) = 0;
    virtual void MemoryPoolBuilderSetStorage(void* pBuilder, void* pMemory, u64 size) = 0;
    /// An NVN texture builder's procs, one each, and the texture made of it, for a caller whose order TextureBuilderFill
    /// does not have (the display's buffers)
    virtual void TextureBuilderSetDevice(void* pBuilder, void* pNvnDevice) = 0;
    virtual void TextureBuilderSetDefaults(void* pBuilder) = 0;
    virtual void TextureBuilderSetSize2D(void* pBuilder, s32 width, s32 height) = 0;
    virtual void TextureBuilderSetTarget(void* pBuilder, u32 target) = 0;
    virtual void TextureBuilderSetFormat(void* pBuilder, u32 format) = 0;
    virtual void TextureBuilderSetFlags(void* pBuilder, u32 flags) = 0;
    virtual void TextureBuilderSetStorage(void* pBuilder, void* pNvnPool, s64 offset) = 0;
    virtual u64 TextureBuilderGetStorageSize(const void* pBuilder) = 0;
    virtual u64 TextureBuilderGetStorageAlignment(const void* pBuilder) = 0;
    virtual bool TextureInitialize(void* pTexture, const void* pBuilder) = 0;
    /// The rest of an NVN texture builder's procs, for nn::gfx's builder of a texture's info (SetUpTextureBuilder)
    virtual void TextureBuilderSetWidth(void* pBuilder, s32 width) = 0;
    virtual void TextureBuilderSetHeight(void* pBuilder, s32 height) = 0;
    virtual void TextureBuilderSetDepth(void* pBuilder, s32 depth) = 0;
    virtual void TextureBuilderSetLevels(void* pBuilder, s32 levels) = 0;
    virtual void TextureBuilderSetSamples(void* pBuilder, s32 samples) = 0;
    virtual void TextureBuilderSetStride(void* pBuilder, s64 stride) = 0;
    virtual void TextureBuilderSetPackagedTextureLayout(void* pBuilder, const void* pLayout) = 0;
    virtual void TextureBuilderSetSwizzle(void* pBuilder, u32 r, u32 g, u32 b, u32 a) = 0;
    virtual void TextureBuilderSetDepthStencilMode(void* pBuilder, u32 mode) = 0;

    // The fixed-function states' native objects (gfx_StateInfo.cpp builds them)
    virtual void BlendStateSetDefaults(void*) {}
    virtual void BlendStateSetBlendTarget(void*, s32) {}
    virtual void BlendStateSetBlendFunc(void*, u32, u32, u32, u32) {}
    virtual void BlendStateSetBlendEquation(void*, u32, u32) {}
    virtual void ColorStateSetDefaults(void*) {}
    virtual void ColorStateSetBlendEnable(void*, s32, u32) {}
    virtual void ColorStateSetLogicOp(void*, u32) {}
    virtual void ChannelMaskStateSetDefaults(void*) {}
    virtual void ChannelMaskStateSetChannelMask(void*, s32, u32, u32, u32, u32) {}
    virtual void DepthStencilStateSetDefaults(void*) {}
    virtual void DepthStencilStateSetDepthTestEnable(void*, u32) {}
    virtual void DepthStencilStateSetDepthWriteEnable(void*, u32) {}
    virtual void DepthStencilStateSetDepthFunc(void*, u32) {}
    virtual void DepthStencilStateSetStencilTestEnable(void*, u32) {}
    virtual void DepthStencilStateSetStencilFunc(void*, u32, u32) {}
    virtual void DepthStencilStateSetStencilOp(void*, u32, u32, u32, u32) {}
    virtual void PolygonStateSetDefaults(void*) {}
    virtual void PolygonStateSetCullFace(void*, u32) {}
    virtual void PolygonStateSetFrontFace(void*, u32) {}
    virtual void PolygonStateSetPolygonMode(void*, u32) {}
    virtual void PolygonStateSetPolygonOffsetEnables(void*, u32) {}
    virtual void MultisampleStateSetDefaults(void*) {}
    virtual void MultisampleStateSetMultisampleEnable(void*, u32) {}
    virtual void MultisampleStateSetSamples(void*, s32) {}
    virtual void MultisampleStateSetAlphaToCoverageEnable(void*, u32) {}
    virtual void VertexStreamStateSetDefaults(void*) {}
    virtual void VertexStreamStateSetStride(void*, s64) {}
    virtual void VertexStreamStateSetDivisor(void*, s32) {}
    virtual void VertexAttribStateSetDefaults(void*) {}
    virtual void VertexAttribStateSetFormat(void*, u32, s64) {}
    virtual void VertexAttribStateSetStreamIndex(void*, s32) {}

    // Queue & Sync & Event & Window
    virtual void QueueSubmitCommands(void* pQueue, s32 count, const u64* pHandles) = 0;
    virtual void QueueFlush(void* pQueue) = 0;
    virtual void QueueFinish(void* pQueue) = 0;
    virtual void QueueFenceSync(void* pQueue, void* pSync, u32 condition, u32 flags) = 0;
    virtual void QueueWaitSync(void* pQueue, const void* pSync) {}
    virtual void QueuePresentTexture(void* pQueue, void* pWindow, s32 textureIndex) {}
    virtual bool SyncInit(void* pSync, void* pDevice) { return true; }
    virtual u32 SyncWait(const void* pSync, u64 timeout) = 0;
    /// nvnSyncInitialize on an NVN device
    virtual bool NvnSyncInitialize(NvnSyncObject* pSync, NvnDeviceObject* pNvnDevice) = 0;
    /// A queue's builder and nvnQueueInitialize
    virtual void QueueBuilderSetDevice(NvnQueueBuilderObject* pBuilder, NvnDeviceObject* pNvnDevice) = 0;
    virtual void QueueBuilderSetDefaults(NvnQueueBuilderObject* pBuilder) = 0;
    virtual void QueueBuilderSetFlags(NvnQueueBuilderObject* pBuilder, QueueFlags flags) = 0;
    virtual void QueueBuilderSetCommandMemorySize(NvnQueueBuilderObject* pBuilder, s64 size) = 0;
    virtual void QueueBuilderSetComputeMemorySize(NvnQueueBuilderObject* pBuilder, s64 size) = 0;
    virtual void QueueBuilderSetControlMemorySize(NvnQueueBuilderObject* pBuilder, s64 size) = 0;
    virtual s64 QueueBuilderGetQueueMemorySize(const NvnQueueBuilderObject* pBuilder) = 0;
    virtual void QueueBuilderSetQueueMemory(NvnQueueBuilderObject* pBuilder, u8* pMemory, s64 size) = 0;
    virtual void QueueBuilderSetPrimaryQueue(NvnQueueBuilderObject* pBuilder, NvnQueueObject* pQueue) = 0;
    virtual bool QueueInitialize(NvnQueueObject* pQueue, const NvnQueueBuilderObject* pBuilder) = 0;
    /// An event's builder: its word at the offset of the pool; nvnEventInitialize
    virtual void EventBuilderSetDefaults(NvnEventBuilderObject* pBuilder) = 0;
    virtual void EventBuilderSetStorage(NvnEventBuilderObject* pBuilder, const NvnMemoryPoolObject* pPool, s64 offset) = 0;
    virtual bool EventInitialize(NvnEventObject* pEvent, const NvnEventBuilderObject* pBuilder) = 0;
    /// nvnBootstrapLoader: the NVN proc of the name (0: none)
    virtual u64 BootstrapLoader(const char* pName) = 0;
    /// An NVN device's builder, its flags, and the device made of it (nvnDeviceInitialize: whether it was)
    virtual void DeviceBuilderSetDefaults(NvnDeviceBuilderObject* pBuilder) = 0;
    virtual void DeviceBuilderSetFlags(NvnDeviceBuilderObject* pBuilder, DeviceFlag flags) = 0;
    virtual bool DeviceInitialize(NvnDeviceObject* pDevice, const NvnDeviceBuilderObject* pBuilder) = 0;
    /// NVN's debug layer's callback (the game's code), for the device and for all
    virtual void DeviceInstallDebugCallback(NvnDeviceObject* pDevice, engine::GuestCode callback, u64 userData,
                                            bool enable) = 0;
    virtual void InstallGlobalDebugCallback(engine::GuestCode callback, u64 userData) = 0;
    /// nvnQueueFinalize, nvnEventFinalize and nvnSyncFinalize
    virtual void QueueFinalize(NvnQueueObject* pQueue) = 0;
    virtual void EventFinalize(NvnEventObject* pEvent) = 0;
    virtual void NvnSyncFinalize(NvnSyncObject* pSync) = 0;
    virtual void EventSignal(void* pEvent, u32 mode, u32 value) {}
    virtual u32 EventGetValue(const void* pEvent) { return 0; }
    virtual u64 DeviceGetTimestampInNanoseconds(const void* pDevice, const void* pCounterData) { return 0; }
    virtual bool WindowInit(void* pWindow, const void* pDevice, const WindowDesc& desc) { return true; }
    virtual void WindowFinalize(void* pWindow) {}
    virtual u32 WindowAcquireTexture(void* pWindow, void* pSync, s32* pTextureIndex) { return 0; }
    virtual void WindowSetCrop(void* pWindow, s32 x, s32 y, s32 width, s32 height) {}
    virtual void WindowSetNumActiveTextures(void* pWindow, s32 numActiveTextures) {}
    virtual void WindowSetPresentInterval(void* pWindow, s32 presentInterval) {}
};

ResourceBackend& GetResourceBackend();
void SetResourceBackend(ResourceBackend* pBackend);

}  // namespace nn::gfx
