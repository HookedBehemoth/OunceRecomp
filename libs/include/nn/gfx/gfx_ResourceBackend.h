#pragma once

#include "engine/engine_Boundary.h"
#include "nn/gfx/gfx_CommandList.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/gfx/gfx_NvnObject.h"
#include "nvn/nvn_Object.h"
#include "nn/types.h"

namespace nn::gfx {

class Device;

class ResourceBackend {
public:
    virtual ~ResourceBackend() = default;

    // Device / descriptor handles
    virtual u32 GetDeviceInteger(const Device* pDevice, u32 info) = 0;
    /// nvnDeviceGetInteger of an NVN device: the value stays as it was where NVN writes none
    virtual void NvnDeviceGetInteger(const NvnDeviceObject* pNvnDevice, u32 info, s32* pValue) = 0;
    /// nvnDeviceRegisterFastClearColor: whether the colour is one of the device's fast clears of the NVN format
    virtual bool NvnDeviceRegisterFastClearColor(NvnDeviceObject* pNvnDevice, const f32* pColor, nvn::Format format) = 0;
    virtual void NvnDeviceSetWindowOriginMode(NvnDeviceObject* pNvnDevice, WindowOriginMode mode) = 0;
    virtual void NvnDeviceSetDepthMode(NvnDeviceObject* pNvnDevice, DepthMode mode) = 0;
    virtual u64 GetTextureHandle(const Device* pDevice, s32 textureId, s32 samplerId) = 0;
    virtual u64 GetImageHandle(const Device* pDevice, s32 textureId) = 0;

    // Memory pool
    virtual void MemoryPoolFinalize(NvnMemoryPoolObject* pPool) = 0;
    virtual nvn::MemoryPoolFlags MemoryPoolGetFlags(NvnMemoryPoolObject* pPool) = 0;
    virtual void MemoryPoolFlushMappedRange(NvnMemoryPoolObject* pPool, s64 offset, u64 size) = 0;
    virtual void MemoryPoolInvalidateMappedRange(NvnMemoryPoolObject* pPool, s64 offset, u64 size) = 0;
    /// A pool's builder as the engine's texel copies fill it: the NVN device, the defaults, the storage, the flags
    virtual void MemoryPoolBuilderFill(NvnMemoryPoolBuilderObject* pBuilder, NvnDeviceObject* pNvnDevice, void* pMemory, u64 size, nvn::MemoryPoolFlags flags) = 0;
    virtual bool MemoryPoolInitialize(NvnMemoryPoolObject* pPool, const NvnMemoryPoolBuilderObject* pBuilder) = 0;
    /// A pool's builder as agl fills it (agl_memory_pool_init, agl_memory_pool_create): the defaults, the NVN device, the
    /// flags, the storage
    virtual void MemoryPoolBuilderSet(NvnMemoryPoolBuilderObject* pBuilder, NvnDeviceObject* pNvnDevice, nvn::MemoryPoolFlags flags, void* pMemory, u64 size) = 0;
    /// The pool's CPU address (the start of its storage as the CPU maps it)
    virtual void* MemoryPoolMap(NvnMemoryPoolObject* pPool) = 0;
    /// The GPU address of the pool's start, as its buffers see it (nvnMemoryPoolGetBufferAddress)
    virtual u64 MemoryPoolGetBufferAddress(const NvnMemoryPoolObject* pPool) = 0;
    /// The pool's size (nvnMemoryPoolGetSize)
    virtual u64 MemoryPoolGetSize(const NvnMemoryPoolObject* pPool) = 0;
    /// nvnMemoryPoolSetDebugLabel
    virtual void MemoryPoolSetDebugLabel(NvnMemoryPoolObject* pPool, const char* pLabel) = 0;
    /// nvnMemoryPoolMapVirtual: the requests' (NVNmappingRequest, 0x28 bytes each) physical ranges mapped into a virtual
    /// pool
    virtual void MemoryPoolMapVirtual(NvnMemoryPoolObject* pPool, s32 count, const void* pRequests) = 0;

    // Buffer
    virtual void BufferInit(NvnBufferObject* pBuffer, const Device* pDevice, NvnMemoryPoolObject* pPool, s64 offset, u64 size) = 0;
    /// A buffer's builder as the engine's texel copies fill it: the NVN device, the defaults, the storage
    virtual void BufferBuilderFill(NvnBufferBuilderObject* pBuilder, NvnDeviceObject* pNvnDevice, NvnMemoryPoolObject* pPool, s64 offset, u64 size) = 0;
    virtual bool BufferInitialize(NvnBufferObject* pBuffer, const NvnBufferBuilderObject* pBuilder) = 0;
    virtual void BufferFinalize(NvnBufferObject* pBuffer) = 0;
    virtual u64 BufferGetAddress(const NvnBufferObject* pBuffer) = 0;
    virtual void* BufferMap(const NvnBufferObject* pBuffer) = 0;
    virtual void BufferFlushMappedRange(const NvnBufferObject* pBuffer, s64 offset, u64 size) = 0;
    virtual void BufferInvalidateMappedRange(const NvnBufferObject* pBuffer, s64 offset, u64 size) = 0;

    // Texture & TextureView
    virtual void TextureCalcSizes(const Device* pDevice, const TextureDesc& desc, u64* pSize, u64* pAlign,
                                  u64* pZCullSize, u32* pFlags) = 0;
    virtual bool TextureInit(NvnTextureObject* pTexture, const Device* pDevice, const TextureDesc& desc, NvnMemoryPoolObject* pPool, s64 offset) = 0;
    virtual void TextureFinalize(NvnTextureObject* pTexture) = 0;
    /// The backend's texture builder of the description (NVN's: an NVNtextureBuilder)
    virtual void TextureBuilderFill(NvnTextureBuilderObject* pBuilder, const Device* pDevice, const TextureDesc& desc) = 0;
    virtual u64 TextureBuilderGetZCullStorageSize(const NvnTextureBuilderObject* pBuilder) = 0;
    /// The virtual pool class a texture of the builder needs
    virtual s32 TextureBuilderGetStorageClass(const NvnTextureBuilderObject* pBuilder) = 0;
    virtual nvn::TextureTarget TextureGetTarget(const NvnTextureObject* pTexture) = 0;
    virtual s32 TextureGetWidth(const NvnTextureObject* pTexture) = 0;
    virtual s32 TextureGetHeight(const NvnTextureObject* pTexture) = 0;
    virtual s32 TextureGetDepth(const NvnTextureObject* pTexture) = 0;
    virtual nvn::Format TextureGetFormat(const NvnTextureObject* pTexture) = 0;
    virtual nvn::TextureFlags TextureGetFlags(const NvnTextureObject* pTexture) = 0;
    virtual u64 TextureGetAddress(const NvnTextureObject* pTexture) = 0;
    virtual void TextureWriteTexels(const NvnTextureObject* pTexture, const NvnTextureViewObject* pView, const CopyRegion* pRegion,
                                  const void* pTexels) = 0;
    virtual void TextureReadTexels(const NvnTextureObject* pTexture, const NvnTextureViewObject* pView, const CopyRegion* pRegion, void* pTexels) = 0;
    virtual void TextureFlushTexels(const NvnTextureObject* pTexture, const NvnTextureViewObject* pView, const CopyRegion* pRegion) = 0;
    virtual void TextureInvalidateTexels(const NvnTextureObject* pTexture, const NvnTextureViewObject* pView, const CopyRegion* pRegion) = 0;

    virtual void TextureViewSetDefaults(NvnTextureViewObject* pView) = 0;
    virtual void TextureViewSetTarget(NvnTextureViewObject* pView, u32 target) = 0;
    virtual void TextureViewSetFormat(NvnTextureViewObject* pView, nvn::Format format) = 0;
    virtual void TextureViewSetLevels(NvnTextureViewObject* pView, s32 base, s32 count) = 0;
    virtual void TextureViewSetLayers(NvnTextureViewObject* pView, s32 first, s32 count) = 0;
    virtual void TextureViewSetSwizzle(NvnTextureViewObject* pView, u32 r, u32 g, u32 b, u32 a) = 0;
    virtual void TextureViewSetDepthStencilMode(NvnTextureViewObject* pView, u32 mode) = 0;
    virtual bool TextureViewGetLevels(const NvnTextureViewObject* pView, s32* pBase, s32* pCount) = 0;
    virtual bool TextureViewGetLayers(const NvnTextureViewObject* pView, s32* pFirst, s32* pCount) = 0;
    virtual bool TextureViewGetTarget(const NvnTextureViewObject* pView, nvn::TextureTarget* pTarget) = 0;

    // Sampler & descriptor pools
    virtual bool SamplerInit(NvnSamplerObject* pSampler, const Device* pDevice, const SamplerDesc& desc) = 0;
    virtual void SamplerFinalize(NvnSamplerObject* pSampler) = 0;
    virtual void RegisterTexture(NvnTexturePoolObject* pPool, s32 id, const NvnTextureObject* pTexture, const NvnTextureViewObject* pView) = 0;
    virtual void RegisterSampler(NvnSamplerPoolObject* pPool, s32 id, const NvnSamplerObject* pSampler) = 0;
    /// An NVN sampler builder's procs, one each (nn::gfx's SamplerImpl fills it with them), and an NVN sampler's getters
    virtual void SamplerBuilderSetDevice(NvnSamplerBuilderObject* pBuilder, NvnDeviceObject* pNvnDevice) = 0;
    virtual void SamplerBuilderSetDefaults(NvnSamplerBuilderObject* pBuilder) = 0;
    virtual void SamplerBuilderSetMinMagFilter(NvnSamplerBuilderObject* pBuilder, u32 minFilter, u32 magFilter) = 0;
    virtual void SamplerBuilderSetWrapMode(NvnSamplerBuilderObject* pBuilder, u32 s, u32 t, u32 r) = 0;
    virtual void SamplerBuilderSetLodClamp(NvnSamplerBuilderObject* pBuilder, f32 minLod, f32 maxLod) = 0;
    virtual void SamplerBuilderSetLodBias(NvnSamplerBuilderObject* pBuilder, f32 bias) = 0;
    virtual void SamplerBuilderSetCompare(NvnSamplerBuilderObject* pBuilder, u32 mode, u32 func) = 0;
    virtual void SamplerBuilderSetBorderColor(NvnSamplerBuilderObject* pBuilder, const f32* pColor) = 0;
    virtual void SamplerBuilderSetMaxAnisotropy(NvnSamplerBuilderObject* pBuilder, f32 maxAnisotropy) = 0;
    virtual void SamplerBuilderSetReductionFilter(NvnSamplerBuilderObject* pBuilder, u32 filter) = 0;
    virtual bool SamplerInitialize(NvnSamplerObject* pSampler, const NvnSamplerBuilderObject* pBuilder) = 0;
    virtual void SamplerGetMinMagFilter(const NvnSamplerObject* pSampler, u32* pMin, u32* pMag) = 0;
    virtual void SamplerGetWrapMode(const NvnSamplerObject* pSampler, u32* pS, u32* pT, u32* pR) = 0;
    virtual void SamplerGetLodClamp(const NvnSamplerObject* pSampler, f32* pMin, f32* pMax) = 0;
    virtual f32 SamplerGetLodBias(const NvnSamplerObject* pSampler) = 0;
    virtual void SamplerGetCompare(const NvnSamplerObject* pSampler, u32* pMode, u32* pFunc) = 0;
    virtual void SamplerGetBorderColor(const NvnSamplerObject* pSampler, f32* pColor) = 0;
    virtual f32 SamplerGetMaxAnisotropy(const NvnSamplerObject* pSampler) = 0;
    virtual u32 SamplerGetReductionFilter(const NvnSamplerObject* pSampler) = 0;
    /// The pools' descriptors in a memory pool, from the offset on
    virtual bool SamplerPoolInitialize(NvnSamplerPoolObject* pPool, NvnMemoryPoolObject* pMemoryPool, s64 offset, s32 count) = 0;
    virtual bool TexturePoolInitialize(NvnTexturePoolObject* pPool, NvnMemoryPoolObject* pMemoryPool, s64 offset, s32 count) = 0;
    /// A sampler of the filters alone, its builder filled as the engine's descriptor pools fill it (desc_pools_create): the
    /// defaults, the filters, the NVN device
    virtual bool SamplerInitFiltered(NvnSamplerObject* pSampler, NvnDeviceObject* pNvnDevice, u32 minFilter, u32 magFilter) = 0;

    // Shader program
    virtual bool ProgramInit(NvnProgramObject* pProgram, const Device* pDevice) = 0;
    virtual void ProgramFinalize(NvnProgramObject* pProgram) = 0;
    virtual bool ProgramSetShaders(NvnProgramObject* pProgram, s32 count, const NvnShaderData* pShaders) = 0;
    /// nvnProgramSetShadersExt: 0x18-byte stage records (code address, control, a third word)
    virtual bool ProgramSetShadersExt(NvnProgramObject* pProgram, s32 count, const void* pShaders) = 0;
    /// An NVN program builder's procs, one each, and the program made of it (its NVNboolean as NVN gives it)
    virtual void ProgramBuilderSetDefaults(NvnProgramBuilderObject* pBuilder) = 0;
    virtual void ProgramBuilderSetDevice(NvnProgramBuilderObject* pBuilder, NvnDeviceObject* pNvnDevice) = 0;
    virtual void ProgramBuilderSetShaders(NvnProgramBuilderObject* pBuilder, s32 count, const NvnShaderData* pShaders) = 0;
    virtual u8 ProgramInitializeFromBuilder(NvnProgramObject* pProgram, const NvnProgramBuilderObject* pBuilder) = 0;
    /// An NVN memory pool builder's procs, one each, for a caller whose order no fill above has
    virtual void MemoryPoolBuilderSetDevice(NvnMemoryPoolBuilderObject* pBuilder, NvnDeviceObject* pNvnDevice) = 0;
    virtual void MemoryPoolBuilderSetDefaults(NvnMemoryPoolBuilderObject* pBuilder) = 0;
    virtual void MemoryPoolBuilderSetFlags(NvnMemoryPoolBuilderObject* pBuilder, nvn::MemoryPoolFlags flags) = 0;
    virtual void MemoryPoolBuilderSetStorage(NvnMemoryPoolBuilderObject* pBuilder, void* pMemory, u64 size) = 0;
    /// An NVN texture builder's procs, one each, and the texture made of it, for a caller whose order TextureBuilderFill
    /// does not have (the display's buffers)
    virtual void TextureBuilderSetDevice(NvnTextureBuilderObject* pBuilder, NvnDeviceObject* pNvnDevice) = 0;
    virtual void TextureBuilderSetDefaults(NvnTextureBuilderObject* pBuilder) = 0;
    virtual void TextureBuilderSetSize2D(NvnTextureBuilderObject* pBuilder, s32 width, s32 height) = 0;
    virtual void TextureBuilderSetTarget(NvnTextureBuilderObject* pBuilder, u32 target) = 0;
    virtual void TextureBuilderSetFormat(NvnTextureBuilderObject* pBuilder, nvn::Format format) = 0;
    virtual void TextureBuilderSetFlags(NvnTextureBuilderObject* pBuilder, nvn::TextureFlags flags) = 0;
    virtual void TextureBuilderSetStorage(NvnTextureBuilderObject* pBuilder, NvnMemoryPoolObject* pNvnPool, s64 offset) = 0;
    virtual u64 TextureBuilderGetStorageSize(const NvnTextureBuilderObject* pBuilder) = 0;
    virtual u64 TextureBuilderGetStorageAlignment(const NvnTextureBuilderObject* pBuilder) = 0;
    virtual bool TextureInitialize(NvnTextureObject* pTexture, const NvnTextureBuilderObject* pBuilder) = 0;
    /// The rest of an NVN texture builder's procs, for nn::gfx's builder of a texture's info (SetUpTextureBuilder)
    virtual void TextureBuilderSetWidth(NvnTextureBuilderObject* pBuilder, s32 width) = 0;
    virtual void TextureBuilderSetHeight(NvnTextureBuilderObject* pBuilder, s32 height) = 0;
    virtual void TextureBuilderSetDepth(NvnTextureBuilderObject* pBuilder, s32 depth) = 0;
    virtual void TextureBuilderSetLevels(NvnTextureBuilderObject* pBuilder, s32 levels) = 0;
    virtual void TextureBuilderSetSamples(NvnTextureBuilderObject* pBuilder, s32 samples) = 0;
    virtual void TextureBuilderSetStride(NvnTextureBuilderObject* pBuilder, s64 stride) = 0;
    virtual void TextureBuilderSetPackagedTextureLayout(NvnTextureBuilderObject* pBuilder, const NvnPackagedTextureLayoutObject* pLayout) = 0;
    virtual void TextureBuilderSetSwizzle(NvnTextureBuilderObject* pBuilder, u32 r, u32 g, u32 b, u32 a) = 0;
    virtual void TextureBuilderSetDepthStencilMode(NvnTextureBuilderObject* pBuilder, u32 mode) = 0;

    // The fixed-function states' native objects (gfx_StateInfo.cpp builds them)
    virtual void BlendStateSetDefaults(NvnBlendStateObject* ) {}
    virtual void BlendStateSetBlendTarget(NvnBlendStateObject* , s32) {}
    virtual void BlendStateSetBlendFunc(NvnBlendStateObject* , u32, u32, u32, u32) {}
    virtual void BlendStateSetBlendEquation(NvnBlendStateObject* , u32, u32) {}
    virtual void ColorStateSetDefaults(NvnColorStateObject* ) {}
    virtual void ColorStateSetBlendEnable(NvnColorStateObject* , s32, u32) {}
    virtual void ColorStateSetLogicOp(NvnColorStateObject* , u32) {}
    virtual void ChannelMaskStateSetDefaults(NvnChannelMaskStateObject* ) {}
    virtual void ChannelMaskStateSetChannelMask(NvnChannelMaskStateObject* , s32, u32, u32, u32, u32) {}
    virtual void DepthStencilStateSetDefaults(NvnDepthStencilStateObject* ) {}
    virtual void DepthStencilStateSetDepthTestEnable(NvnDepthStencilStateObject* , u32) {}
    virtual void DepthStencilStateSetDepthWriteEnable(NvnDepthStencilStateObject* , u32) {}
    virtual void DepthStencilStateSetDepthFunc(NvnDepthStencilStateObject* , u32) {}
    virtual void DepthStencilStateSetStencilTestEnable(NvnDepthStencilStateObject* , u32) {}
    virtual void DepthStencilStateSetStencilFunc(NvnDepthStencilStateObject* , u32, u32) {}
    virtual void DepthStencilStateSetStencilOp(NvnDepthStencilStateObject* , u32, u32, u32, u32) {}
    virtual void PolygonStateSetDefaults(NvnPolygonStateObject* ) {}
    virtual void PolygonStateSetCullFace(NvnPolygonStateObject* , u32) {}
    virtual void PolygonStateSetFrontFace(NvnPolygonStateObject* , u32) {}
    virtual void PolygonStateSetPolygonMode(NvnPolygonStateObject* , u32) {}
    virtual void PolygonStateSetPolygonOffsetEnables(NvnPolygonStateObject* , u32) {}
    virtual void MultisampleStateSetDefaults(NvnMultisampleStateObject* ) {}
    virtual void MultisampleStateSetMultisampleEnable(NvnMultisampleStateObject* , u32) {}
    virtual void MultisampleStateSetSamples(NvnMultisampleStateObject* , s32) {}
    virtual void MultisampleStateSetAlphaToCoverageEnable(NvnMultisampleStateObject* , u32) {}
    virtual void VertexStreamStateSetDefaults(NvnVertexStreamStateObject* ) {}
    virtual void VertexStreamStateSetStride(NvnVertexStreamStateObject* , s64) {}
    virtual void VertexStreamStateSetDivisor(NvnVertexStreamStateObject* , s32) {}
    virtual void VertexAttribStateSetDefaults(NvnVertexAttribStateObject* ) {}
    virtual void VertexAttribStateSetFormat(NvnVertexAttribStateObject* , u32, s64) {}
    virtual void VertexAttribStateSetStreamIndex(NvnVertexAttribStateObject* , s32) {}

    // Queue & Sync & Event & Window
    virtual void QueueSubmitCommands(NvnQueueObject* pQueue, s32 count, NativeCommandList* const* ppLists) = 0;
    virtual void QueueFlush(NvnQueueObject* pQueue) = 0;
    virtual void QueueFinish(NvnQueueObject* pQueue) = 0;
    virtual void QueueFenceSync(NvnQueueObject* pQueue, NvnSyncObject* pSync, u32 condition, u32 flags) = 0;
    virtual void QueueWaitSync(NvnQueueObject* pQueue, const NvnSyncObject* pSync) {}
    virtual void QueuePresentTexture(NvnQueueObject* pQueue, NvnWindowObject* pWindow, s32 textureIndex) {}
    virtual bool SyncInit(NvnSyncObject* pSync, Device* pDevice) { return true; }
    virtual u32 SyncWait(const NvnSyncObject* pSync, u64 timeout) = 0;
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
    virtual void EventSignal(NvnEventObject* pEvent, u32 mode, u32 value) {}
    virtual u32 EventGetValue(const NvnEventObject* pEvent) { return 0; }
    virtual u64 DeviceGetTimestampInNanoseconds(const Device* pDevice, const void* pCounterData) { return 0; }
    virtual bool WindowInit(NvnWindowObject* pWindow, const Device* pDevice, const WindowDesc& desc) { return true; }
    virtual void WindowFinalize(NvnWindowObject* pWindow) {}
    virtual u32 WindowAcquireTexture(NvnWindowObject* pWindow, NvnSyncObject* pSync, s32* pTextureIndex) { return 0; }
    virtual void WindowSetCrop(NvnWindowObject* pWindow, s32 x, s32 y, s32 width, s32 height) {}
    virtual void WindowSetNumActiveTextures(NvnWindowObject* pWindow, s32 numActiveTextures) {}
    virtual void WindowSetPresentInterval(NvnWindowObject* pWindow, s32 presentInterval) {}
};

ResourceBackend& GetResourceBackend();
void SetResourceBackend(ResourceBackend* pBackend);

}  // namespace nn::gfx
