#include "nn/gfx/gfx_NvnBackend.h"

#include "nn/gfx/gfx_Buffer.h"
#include "nvn/nvn_Enum.h"
#include "nvn/nvn_Procs.h"
#include "vk_list_api.h"

namespace nn::gfx {
namespace {

class NvnResourceBackend final : public ResourceBackend {
public:
    void BlendStateSetDefaults(NvnBlendStateObject* pState) override { nvn::BlendStateSetDefaults(pState); }
    void BlendStateSetBlendTarget(NvnBlendStateObject* pState, s32 target) override { nvn::BlendStateSetBlendTarget(pState, target); }
    void BlendStateSetBlendFunc(NvnBlendStateObject* pState, u32 srcColor, u32 dstColor, u32 srcAlpha, u32 dstAlpha) override { nvn::BlendStateSetBlendFunc(pState, srcColor, dstColor, srcAlpha, dstAlpha); }
    void BlendStateSetBlendEquation(NvnBlendStateObject* pState, u32 color, u32 alpha) override { nvn::BlendStateSetBlendEquation(pState, color, alpha); }
    void ColorStateSetDefaults(NvnColorStateObject* pState) override { nvn::ColorStateSetDefaults(pState); }
    void ColorStateSetBlendEnable(NvnColorStateObject* pState, s32 target, u32 enable) override { nvn::ColorStateSetBlendEnable(pState, target, enable); }
    void ColorStateSetLogicOp(NvnColorStateObject* pState, u32 op) override { nvn::ColorStateSetLogicOp(pState, op); }
    void ChannelMaskStateSetDefaults(NvnChannelMaskStateObject* pState) override { nvn::ChannelMaskStateSetDefaults(pState); }
    void ChannelMaskStateSetChannelMask(NvnChannelMaskStateObject* pState, s32 target, u32 r, u32 g, u32 b, u32 a) override { nvn::ChannelMaskStateSetChannelMask(pState, target, r, g, b, a); }
    void DepthStencilStateSetDefaults(NvnDepthStencilStateObject* pState) override { nvn::DepthStencilStateSetDefaults(pState); }
    void DepthStencilStateSetDepthTestEnable(NvnDepthStencilStateObject* pState, u32 enable) override { nvn::DepthStencilStateSetDepthTestEnable(pState, enable); }
    void DepthStencilStateSetDepthWriteEnable(NvnDepthStencilStateObject* pState, u32 enable) override { nvn::DepthStencilStateSetDepthWriteEnable(pState, enable); }
    void DepthStencilStateSetDepthFunc(NvnDepthStencilStateObject* pState, u32 func) override { nvn::DepthStencilStateSetDepthFunc(pState, func); }
    void DepthStencilStateSetStencilTestEnable(NvnDepthStencilStateObject* pState, u32 enable) override { nvn::DepthStencilStateSetStencilTestEnable(pState, enable); }
    void DepthStencilStateSetStencilFunc(NvnDepthStencilStateObject* pState, u32 faces, u32 func) override { nvn::DepthStencilStateSetStencilFunc(pState, faces, func); }
    void DepthStencilStateSetStencilOp(NvnDepthStencilStateObject* pState, u32 faces, u32 fail, u32 depthFail, u32 depthPass) override { nvn::DepthStencilStateSetStencilOp(pState, faces, fail, depthFail, depthPass); }
    void PolygonStateSetDefaults(NvnPolygonStateObject* pState) override { nvn::PolygonStateSetDefaults(pState); }
    void PolygonStateSetCullFace(NvnPolygonStateObject* pState, u32 face) override { nvn::PolygonStateSetCullFace(pState, face); }
    void PolygonStateSetFrontFace(NvnPolygonStateObject* pState, u32 face) override { nvn::PolygonStateSetFrontFace(pState, face); }
    void PolygonStateSetPolygonMode(NvnPolygonStateObject* pState, u32 mode) override { nvn::PolygonStateSetPolygonMode(pState, mode); }
    void PolygonStateSetPolygonOffsetEnables(NvnPolygonStateObject* pState, u32 enables) override { nvn::PolygonStateSetPolygonOffsetEnables(pState, enables); }
    void MultisampleStateSetDefaults(NvnMultisampleStateObject* pState) override { nvn::MultisampleStateSetDefaults(pState); }
    void MultisampleStateSetMultisampleEnable(NvnMultisampleStateObject* pState, u32 enable) override { nvn::MultisampleStateSetMultisampleEnable(pState, enable); }
    void MultisampleStateSetSamples(NvnMultisampleStateObject* pState, s32 samples) override { nvn::MultisampleStateSetSamples(pState, samples); }
    void MultisampleStateSetAlphaToCoverageEnable(NvnMultisampleStateObject* pState, u32 enable) override { nvn::MultisampleStateSetAlphaToCoverageEnable(pState, enable); }
    void VertexStreamStateSetDefaults(NvnVertexStreamStateObject* pState) override { nvn::VertexStreamStateSetDefaults(pState); }
    void VertexStreamStateSetStride(NvnVertexStreamStateObject* pState, s64 stride) override { nvn::VertexStreamStateSetStride(pState, stride); }
    void VertexStreamStateSetDivisor(NvnVertexStreamStateObject* pState, s32 divisor) override { nvn::VertexStreamStateSetDivisor(pState, divisor); }
    void VertexAttribStateSetDefaults(NvnVertexAttribStateObject* pState) override { nvn::VertexAttribStateSetDefaults(pState); }
    void VertexAttribStateSetFormat(NvnVertexAttribStateObject* pState, u32 format, s64 offset) override { nvn::VertexAttribStateSetFormat(pState, format, offset); }
    void VertexAttribStateSetStreamIndex(NvnVertexAttribStateObject* pState, s32 index) override { nvn::VertexAttribStateSetStreamIndex(pState, index); }

    u32 GetDeviceInteger(const Device* pDevice, u32 info) override {
        s32 value = 0;
        nvn::DeviceGetInteger(GetNvnDevice(pDevice), info, &value);
        return static_cast<u32>(value);
    }
    void NvnDeviceGetInteger(const NvnDeviceObject* pNvnDevice, u32 info, s32* pValue) override {
        nvn::DeviceGetInteger(pNvnDevice, info, pValue);
    }
    bool NvnDeviceRegisterFastClearColor(NvnDeviceObject* pNvnDevice, const f32* pColor, nvn::Format format) override {
        return (nvn::DeviceRegisterFastClearColor(pNvnDevice, pColor, nn::util::ToUnderlying(format)) & 0xffu) == 1u;
    }
    void NvnDeviceSetWindowOriginMode(NvnDeviceObject* pNvnDevice, WindowOriginMode mode) override {
        nvn::DeviceSetWindowOriginMode(pNvnDevice, static_cast<u32>(mode));
    }
    void NvnDeviceSetDepthMode(NvnDeviceObject* pNvnDevice, DepthMode mode) override {
        nvn::DeviceSetDepthMode(pNvnDevice, static_cast<u32>(mode));
    }
    u64 GetTextureHandle(const Device* pDevice, s32 textureId, s32 samplerId) override {
        return nvn::DeviceGetTextureHandle(GetNvnDevice(pDevice), textureId, samplerId);
    }
    u64 GetImageHandle(const Device* pDevice, s32 textureId) override {
        return nvn::DeviceGetImageHandle(GetNvnDevice(pDevice), textureId);
    }

    void MemoryPoolBuilderFill(NvnMemoryPoolBuilderObject* pBuilder, NvnDeviceObject* pNvnDevice, void* pMemory, u64 size, nvn::MemoryPoolFlags flags) override {
        nvn::MemoryPoolBuilderSetDevice(pBuilder, pNvnDevice);
        nvn::MemoryPoolBuilderSetDefaults(pBuilder);
        nvn::MemoryPoolBuilderSetStorage(pBuilder, pMemory, size);
        nvn::MemoryPoolBuilderSetFlags(pBuilder, nn::util::ToUnderlying(flags));
    }
    bool MemoryPoolInitialize(NvnMemoryPoolObject* pPool, const NvnMemoryPoolBuilderObject* pBuilder) override {
        return nvn::MemoryPoolInitialize(pPool, pBuilder) != 0;
    }
    void MemoryPoolBuilderSet(NvnMemoryPoolBuilderObject* pBuilder, NvnDeviceObject* pNvnDevice,
                              nvn::MemoryPoolFlags flags, void* pMemory, u64 size) override {
        nvn::MemoryPoolBuilderSetDefaults(pBuilder);
        nvn::MemoryPoolBuilderSetDevice(pBuilder, pNvnDevice);
        nvn::MemoryPoolBuilderSetFlags(pBuilder, nn::util::ToUnderlying(flags));
        nvn::MemoryPoolBuilderSetStorage(pBuilder, pMemory, size);
    }
    void* MemoryPoolMap(NvnMemoryPoolObject* pPool) override { return nvn::MemoryPoolMap(pPool); }
    void MemoryPoolFinalize(NvnMemoryPoolObject* pPool) override { nvn::MemoryPoolFinalize(pPool); }
    u64 MemoryPoolGetBufferAddress(const NvnMemoryPoolObject* pPool) override { return nvn::MemoryPoolGetBufferAddress(pPool); }
    u64 MemoryPoolGetSize(const NvnMemoryPoolObject* pPool) override { return nvn::MemoryPoolGetSize(pPool); }
    void MemoryPoolSetDebugLabel(NvnMemoryPoolObject* pPool, const char* pLabel) override { nvn::MemoryPoolSetDebugLabel(pPool, pLabel); }
    void MemoryPoolMapVirtual(NvnMemoryPoolObject* pPool, s32 count, const void* pRequests) override {
        // (the result not looked at, as the game does not)
        nvn::MemoryPoolMapVirtual(pPool, count, pRequests);
    }
    nvn::MemoryPoolFlags MemoryPoolGetFlags(NvnMemoryPoolObject* pPool) override { return static_cast<nvn::MemoryPoolFlags>(nvn::MemoryPoolGetFlags(pPool)); }
    void MemoryPoolFlushMappedRange(NvnMemoryPoolObject* pPool, s64 offset, u64 size) override {
        nvn::MemoryPoolFlushMappedRange(pPool, offset, size);
    }
    void MemoryPoolInvalidateMappedRange(NvnMemoryPoolObject* pPool, s64 offset, u64 size) override {
        nvn::MemoryPoolInvalidateMappedRange(pPool, offset, size);
    }

    void BufferInit(NvnBufferObject* pBuffer, const Device* pDevice, NvnMemoryPoolObject* pPool, s64 offset, u64 size) override {
        NvnObjectStorage<NvnBufferBuilderObject, 0x100> room = {};   // (the room the backend gives it)
        NvnBufferBuilderObject& builder = room.object;
        nvn::BufferBuilderSetDefaults(&builder);
        nvn::BufferBuilderSetDevice(&builder, GetNvnDevice(pDevice));
        nvn::BufferBuilderSetStorage(&builder, pPool, offset, size);
        nvn::BufferInitialize(pBuffer, &builder);
    }
    void BufferBuilderFill(NvnBufferBuilderObject* pBuilder, NvnDeviceObject* pNvnDevice, NvnMemoryPoolObject* pPool, s64 offset, u64 size) override {
        nvn::BufferBuilderSetDevice(pBuilder, pNvnDevice);
        nvn::BufferBuilderSetDefaults(pBuilder);
        nvn::BufferBuilderSetStorage(pBuilder, pPool, offset, size);
    }
    bool BufferInitialize(NvnBufferObject* pBuffer, const NvnBufferBuilderObject* pBuilder) override {
        return nvn::BufferInitialize(pBuffer, pBuilder) != 0;
    }
    void BufferFinalize(NvnBufferObject* pBuffer) override { nvn::BufferFinalize(pBuffer); }
    u64 BufferGetAddress(const NvnBufferObject* pBuffer) override { return nvn::BufferGetAddress(pBuffer); }
    void* BufferMap(const NvnBufferObject* pBuffer) override { return nvn::BufferMap(pBuffer); }
    void BufferFlushMappedRange(const NvnBufferObject* pBuffer, s64 offset, u64 size) override {
        nvn::BufferFlushMappedRange(pBuffer, offset, size);
    }
    void BufferInvalidateMappedRange(const NvnBufferObject* pBuffer, s64 offset, u64 size) override {
        nvn::BufferInvalidateMappedRange(pBuffer, offset, size);
    }

    void TextureCalcSizes(const Device* pDevice, const TextureDesc& desc, u64* pSize, u64* pAlign, u64* pZCullSize, u32* pFlags) override {
        NvnObjectStorage<NvnTextureBuilderObject, 0x100> room = {};   // (the room the backend gives it)
        NvnTextureBuilderObject& builder = room.object;
        FillTextureBuilder(&builder, pDevice, desc);
        if (pSize) *pSize = nvn::TextureBuilderGetStorageSize(&builder);
        if (pAlign) *pAlign = nvn::TextureBuilderGetStorageAlignment(&builder);
        if (pZCullSize) *pZCullSize = nvn::TextureBuilderGetZCullStorageSize(&builder);
        if (pFlags) *pFlags = nvn::TextureBuilderGetFlags(&builder);
    }
    void TextureBuilderFill(NvnTextureBuilderObject* pBuilder, const Device* pDevice, const TextureDesc& desc) override {
        FillNvnTextureBuilder(pBuilder, pDevice, desc);
    }
    u64 TextureBuilderGetZCullStorageSize(const NvnTextureBuilderObject* pBuilder) override { return nvn::TextureBuilderGetZCullStorageSize(pBuilder); }
    s32 TextureBuilderGetStorageClass(const NvnTextureBuilderObject* pBuilder) override { return nvn::TextureBuilderGetStorageClass(pBuilder); }
    bool TextureInit(NvnTextureObject* pTexture, const Device* pDevice, const TextureDesc& desc, NvnMemoryPoolObject* pPool, s64 offset) override {
        NvnObjectStorage<NvnTextureBuilderObject, 0x100> room = {};   // (the room the backend gives it)
        NvnTextureBuilderObject& builder = room.object;
        FillTextureBuilder(&builder, pDevice, desc);
        nvn::TextureBuilderSetStorage(&builder, pPool, offset);
        return nvn::TextureInitialize(pTexture, &builder) != 0;
    }
    void TextureFinalize(NvnTextureObject* pTexture) override { nvn::TextureFinalize(pTexture); }
    nvn::TextureTarget TextureGetTarget(const NvnTextureObject* pTexture) override {
        return static_cast<nvn::TextureTarget>(nvn::TextureGetTarget(pTexture));
    }
    s32 TextureGetWidth(const NvnTextureObject* pTexture) override { return nvn::TextureGetWidth(pTexture); }
    s32 TextureGetHeight(const NvnTextureObject* pTexture) override { return nvn::TextureGetHeight(pTexture); }
    s32 TextureGetDepth(const NvnTextureObject* pTexture) override { return nvn::TextureGetDepth(pTexture); }
    nvn::Format TextureGetFormat(const NvnTextureObject* pTexture) override { return static_cast<nvn::Format>(nvn::TextureGetFormat(pTexture)); }
    nvn::TextureFlags TextureGetFlags(const NvnTextureObject* pTexture) override { return static_cast<nvn::TextureFlags>(nvn::TextureGetFlags(pTexture)); }
    u64 TextureGetAddress(const NvnTextureObject* pTexture) override { return nvn::TextureGetTextureAddress(pTexture); }
    void TextureWriteTexels(const NvnTextureObject* pTexture, const NvnTextureViewObject* pView, const CopyRegion* pRegion, const void* pTexels) override {
        nvn::TextureWriteTexels(pTexture, pView, pRegion, pTexels);
    }
    void TextureReadTexels(const NvnTextureObject* pTexture, const NvnTextureViewObject* pView, const CopyRegion* pRegion, void* pTexels) override {
        nvn::TextureReadTexels(pTexture, pView, pRegion, pTexels);
    }
    void TextureFlushTexels(const NvnTextureObject* pTexture, const NvnTextureViewObject* pView, const CopyRegion* pRegion) override {
        nvn::TextureFlushTexels(pTexture, pView, pRegion);
    }
    void TextureInvalidateTexels(const NvnTextureObject* pTexture, const NvnTextureViewObject* pView, const CopyRegion* pRegion) override {
        nvn::TextureInvalidateTexels(pTexture, pView, pRegion);
    }

    void TextureViewSetDefaults(NvnTextureViewObject* pView) override { nvn::TextureViewSetDefaults(pView); }
    void TextureViewSetTarget(NvnTextureViewObject* pView, u32 target) override { nvn::TextureViewSetTarget(pView, target); }
    void TextureViewSetFormat(NvnTextureViewObject* pView, nvn::Format format) override { nvn::TextureViewSetFormat(pView, nn::util::ToUnderlying(format)); }
    void TextureViewSetLevels(NvnTextureViewObject* pView, s32 base, s32 count) override {
        nvn::TextureViewSetLevels(pView, base, count);
    }
    void TextureViewSetLayers(NvnTextureViewObject* pView, s32 first, s32 count) override {
        nvn::TextureViewSetLayers(pView, first, count);
    }
    void TextureViewSetSwizzle(NvnTextureViewObject* pView, u32 r, u32 g, u32 b, u32 a) override {
        nvn::TextureViewSetSwizzle(pView, r, g, b, a);
    }
    void TextureViewSetDepthStencilMode(NvnTextureViewObject* pView, u32 mode) override {
        nvn::TextureViewSetDepthStencilMode(pView, mode);
    }
    bool TextureViewGetLevels(const NvnTextureViewObject* pView, s32* pBase, s32* pCount) override {
        return nvn::TextureViewGetLevels(pView, pBase, pCount) != 0;
    }
    bool TextureViewGetLayers(const NvnTextureViewObject* pView, s32* pFirst, s32* pCount) override {
        return nvn::TextureViewGetLayers(pView, pFirst, pCount) != 0;
    }
    bool TextureViewGetTarget(const NvnTextureViewObject* pView, nvn::TextureTarget* pTarget) override {
        // (the C entry point writes the enum's u32)
        return nvn::TextureViewGetTarget(pView, reinterpret_cast<uint32_t*>(pTarget)) != 0;
    }

    bool SamplerInit(NvnSamplerObject* pSampler, const Device* pDevice, const SamplerDesc& desc) override {
        NvnObjectStorage<NvnSamplerBuilderObject, 0x100> room = {};   // (the room the backend gives it)
        NvnSamplerBuilderObject& builder = room.object;
        nvn::SamplerBuilderSetDevice(&builder, GetNvnDevice(pDevice));
        nvn::SamplerBuilderSetDefaults(&builder);
        nvn::SamplerBuilderSetMinMagFilter(&builder, desc.minFilter, desc.magFilter);
        nvn::SamplerBuilderSetWrapMode(&builder, desc.wrapS, desc.wrapT, desc.wrapR);
        nvn::SamplerBuilderSetLodClamp(&builder, desc.minLod, desc.maxLod);
        nvn::SamplerBuilderSetLodBias(&builder, desc.lodBias);
        nvn::SamplerBuilderSetCompare(&builder, desc.compareMode, desc.compareFunc);
        nvn::SamplerBuilderSetBorderColor(&builder, desc.borderColor);
        nvn::SamplerBuilderSetMaxAnisotropy(&builder, desc.maxAnisotropy);
        nvn::SamplerBuilderSetReductionFilter(&builder, desc.reductionFilter);
        return nvn::SamplerInitialize(pSampler, &builder) != 0;
    }
    void SamplerFinalize(NvnSamplerObject* pSampler) override { nvn::SamplerFinalize(pSampler); }
    void RegisterTexture(NvnTexturePoolObject* pPool, s32 id, const NvnTextureObject* pTexture, const NvnTextureViewObject* pView) override {
        nvn::TexturePoolRegisterTexture(pPool, id, pTexture, pView);
    }
    void RegisterSampler(NvnSamplerPoolObject* pPool, s32 id, const NvnSamplerObject* pSampler) override {
        nvn::SamplerPoolRegisterSampler(pPool, id, pSampler);
    }
    void SamplerBuilderSetDevice(NvnSamplerBuilderObject* pBuilder, NvnDeviceObject* pNvnDevice) override { nvn::SamplerBuilderSetDevice(pBuilder, pNvnDevice); }
    void SamplerBuilderSetDefaults(NvnSamplerBuilderObject* pBuilder) override { nvn::SamplerBuilderSetDefaults(pBuilder); }
    void SamplerBuilderSetMinMagFilter(NvnSamplerBuilderObject* pBuilder, u32 minFilter, u32 magFilter) override {
        nvn::SamplerBuilderSetMinMagFilter(pBuilder, minFilter, magFilter);
    }
    void SamplerBuilderSetWrapMode(NvnSamplerBuilderObject* pBuilder, u32 s, u32 t, u32 r) override { nvn::SamplerBuilderSetWrapMode(pBuilder, s, t, r); }
    void SamplerBuilderSetLodClamp(NvnSamplerBuilderObject* pBuilder, f32 minLod, f32 maxLod) override {
        nvn::SamplerBuilderSetLodClamp(pBuilder, minLod, maxLod);
    }
    void SamplerBuilderSetLodBias(NvnSamplerBuilderObject* pBuilder, f32 bias) override { nvn::SamplerBuilderSetLodBias(pBuilder, bias); }
    void SamplerBuilderSetCompare(NvnSamplerBuilderObject* pBuilder, u32 mode, u32 func) override { nvn::SamplerBuilderSetCompare(pBuilder, mode, func); }
    void SamplerBuilderSetBorderColor(NvnSamplerBuilderObject* pBuilder, const f32* pColor) override { nvn::SamplerBuilderSetBorderColor(pBuilder, pColor); }
    void SamplerBuilderSetMaxAnisotropy(NvnSamplerBuilderObject* pBuilder, f32 maxAnisotropy) override {
        nvn::SamplerBuilderSetMaxAnisotropy(pBuilder, maxAnisotropy);
    }
    void SamplerBuilderSetReductionFilter(NvnSamplerBuilderObject* pBuilder, u32 filter) override { nvn::SamplerBuilderSetReductionFilter(pBuilder, filter); }
    bool SamplerInitialize(NvnSamplerObject* pSampler, const NvnSamplerBuilderObject* pBuilder) override { return nvn::SamplerInitialize(pSampler, pBuilder) != 0; }
    void SamplerGetMinMagFilter(const NvnSamplerObject* pSampler, u32* pMin, u32* pMag) override { nvn::SamplerGetMinMagFilter(pSampler, pMin, pMag); }
    void SamplerGetWrapMode(const NvnSamplerObject* pSampler, u32* pS, u32* pT, u32* pR) override { nvn::SamplerGetWrapMode(pSampler, pS, pT, pR); }
    void SamplerGetLodClamp(const NvnSamplerObject* pSampler, f32* pMin, f32* pMax) override { nvn::SamplerGetLodClamp(pSampler, pMin, pMax); }
    f32 SamplerGetLodBias(const NvnSamplerObject* pSampler) override { return nvn::SamplerGetLodBias(pSampler); }
    void SamplerGetCompare(const NvnSamplerObject* pSampler, u32* pMode, u32* pFunc) override { nvn::SamplerGetCompare(pSampler, pMode, pFunc); }
    void SamplerGetBorderColor(const NvnSamplerObject* pSampler, f32* pColor) override { nvn::SamplerGetBorderColor(pSampler, pColor); }
    f32 SamplerGetMaxAnisotropy(const NvnSamplerObject* pSampler) override { return nvn::SamplerGetMaxAnisotropy(pSampler); }
    u32 SamplerGetReductionFilter(const NvnSamplerObject* pSampler) override { return nvn::SamplerGetReductionFilter(pSampler); }
    bool SamplerPoolInitialize(NvnSamplerPoolObject* pPool, NvnMemoryPoolObject* pMemoryPool, s64 offset, s32 count) override {
        return nvn::SamplerPoolInitialize(pPool, pMemoryPool, offset, count) != 0;
    }
    bool TexturePoolInitialize(NvnTexturePoolObject* pPool, NvnMemoryPoolObject* pMemoryPool, s64 offset, s32 count) override {
        return nvn::TexturePoolInitialize(pPool, pMemoryPool, offset, count) != 0;
    }
    bool SamplerInitFiltered(NvnSamplerObject* pSampler, NvnDeviceObject* pNvnDevice, u32 minFilter, u32 magFilter) override {
        NvnObjectStorage<NvnSamplerBuilderObject, 0x100> room = {};   // (the room the backend gives it)
        NvnSamplerBuilderObject& builder = room.object;
        nvn::SamplerBuilderSetDefaults(&builder);
        nvn::SamplerBuilderSetMinMagFilter(&builder, minFilter, magFilter);
        nvn::SamplerBuilderSetDevice(&builder, pNvnDevice);
        return nvn::SamplerInitialize(pSampler, &builder) != 0;
    }

    bool ProgramInit(NvnProgramObject* pProgram, const Device* pDevice) override {
        return nvn::ProgramInitialize(pProgram, GetNvnDevice(pDevice)) != 0;
    }
    void ProgramFinalize(NvnProgramObject* pProgram) override { nvn::ProgramFinalize(pProgram); }
    bool ProgramSetShaders(NvnProgramObject* pProgram, s32 count, const NvnShaderData* pShaders) override {
        return nvn::ProgramSetShaders(pProgram, count, pShaders) != 0;
    }
    bool ProgramSetShadersExt(NvnProgramObject* pProgram, s32 count, const void* pShaders) override {
        return nvn::ProgramSetShadersExt(pProgram, count, pShaders) != 0;
    }
    void ProgramBuilderSetDefaults(NvnProgramBuilderObject* pBuilder) override { nvn::ProgramBuilderSetDefaults(pBuilder); }
    void ProgramBuilderSetDevice(NvnProgramBuilderObject* pBuilder, NvnDeviceObject* pNvnDevice) override {
        nvn::ProgramBuilderSetDevice(pBuilder, pNvnDevice);
    }
    void ProgramBuilderSetShaders(NvnProgramBuilderObject* pBuilder, s32 count, const NvnShaderData* pShaders) override {
        nvn::ProgramBuilderSetShaders(pBuilder, count, pShaders);
    }
    u8 ProgramInitializeFromBuilder(NvnProgramObject* pProgram, const NvnProgramBuilderObject* pBuilder) override {
        return nvn::ProgramInitializeFromBuilder(pProgram, pBuilder);
    }
    void MemoryPoolBuilderSetDevice(NvnMemoryPoolBuilderObject* pBuilder, NvnDeviceObject* pNvnDevice) override {
        nvn::MemoryPoolBuilderSetDevice(pBuilder, pNvnDevice);
    }
    void MemoryPoolBuilderSetDefaults(NvnMemoryPoolBuilderObject* pBuilder) override { nvn::MemoryPoolBuilderSetDefaults(pBuilder); }
    void TextureBuilderSetDevice(NvnTextureBuilderObject* pBuilder, NvnDeviceObject* pNvnDevice) override { nvn::TextureBuilderSetDevice(pBuilder, pNvnDevice); }
    void TextureBuilderSetDefaults(NvnTextureBuilderObject* pBuilder) override { nvn::TextureBuilderSetDefaults(pBuilder); }
    void TextureBuilderSetSize2D(NvnTextureBuilderObject* pBuilder, s32 width, s32 height) override {
        nvn::TextureBuilderSetSize2D(pBuilder, width, height);
    }
    void TextureBuilderSetTarget(NvnTextureBuilderObject* pBuilder, u32 target) override { nvn::TextureBuilderSetTarget(pBuilder, target); }
    void TextureBuilderSetFormat(NvnTextureBuilderObject* pBuilder, nvn::Format format) override { nvn::TextureBuilderSetFormat(pBuilder, nn::util::ToUnderlying(format)); }
    void TextureBuilderSetFlags(NvnTextureBuilderObject* pBuilder, nvn::TextureFlags flags) override { nvn::TextureBuilderSetFlags(pBuilder, nn::util::ToUnderlying(flags)); }
    void TextureBuilderSetStorage(NvnTextureBuilderObject* pBuilder, NvnMemoryPoolObject* pNvnPool, s64 offset) override {
        nvn::TextureBuilderSetStorage(pBuilder, pNvnPool, offset);
    }
    u64 TextureBuilderGetStorageSize(const NvnTextureBuilderObject* pBuilder) override { return nvn::TextureBuilderGetStorageSize(pBuilder); }
    u64 TextureBuilderGetStorageAlignment(const NvnTextureBuilderObject* pBuilder) override {
        return nvn::TextureBuilderGetStorageAlignment(pBuilder);
    }
    bool TextureInitialize(NvnTextureObject* pTexture, const NvnTextureBuilderObject* pBuilder) override {
        return nvn::TextureInitialize(pTexture, pBuilder) != 0;
    }
    void TextureBuilderSetWidth(NvnTextureBuilderObject* pBuilder, s32 width) override { nvn::TextureBuilderSetWidth(pBuilder, width); }
    void TextureBuilderSetHeight(NvnTextureBuilderObject* pBuilder, s32 height) override { nvn::TextureBuilderSetHeight(pBuilder, height); }
    void TextureBuilderSetDepth(NvnTextureBuilderObject* pBuilder, s32 depth) override { nvn::TextureBuilderSetDepth(pBuilder, depth); }
    void TextureBuilderSetLevels(NvnTextureBuilderObject* pBuilder, s32 levels) override { nvn::TextureBuilderSetLevels(pBuilder, levels); }
    void TextureBuilderSetSamples(NvnTextureBuilderObject* pBuilder, s32 samples) override {
        nvn::TextureBuilderSetSamples(pBuilder, samples);
    }
    void TextureBuilderSetStride(NvnTextureBuilderObject* pBuilder, s64 stride) override { nvn::TextureBuilderSetStride(pBuilder, stride); }
    void TextureBuilderSetPackagedTextureLayout(NvnTextureBuilderObject* pBuilder, const NvnPackagedTextureLayoutObject* pLayout) override {
        nvn::TextureBuilderSetPackagedTextureLayout(pBuilder, pLayout);
    }
    void TextureBuilderSetSwizzle(NvnTextureBuilderObject* pBuilder, u32 r, u32 g, u32 b, u32 a) override {
        nvn::TextureBuilderSetSwizzle(pBuilder, r, g, b, a);
    }
    void TextureBuilderSetDepthStencilMode(NvnTextureBuilderObject* pBuilder, u32 mode) override { nvn::TextureBuilderSetDepthStencilMode(pBuilder, mode); }
    void MemoryPoolBuilderSetFlags(NvnMemoryPoolBuilderObject* pBuilder, nvn::MemoryPoolFlags flags) override { nvn::MemoryPoolBuilderSetFlags(pBuilder, nn::util::ToUnderlying(flags)); }
    void MemoryPoolBuilderSetStorage(NvnMemoryPoolBuilderObject* pBuilder, void* pMemory, u64 size) override {
        nvn::MemoryPoolBuilderSetStorage(pBuilder, pMemory, size);
    }

    void QueueSubmitCommands(NvnQueueObject* pQueue, s32 count, NativeCommandList* const* ppLists) override {
        nvn::QueueSubmitCommands(pQueue, count, reinterpret_cast<const uint64_t*>(ppLists));   // (a list is its handle)
    }
    void QueueFlush(NvnQueueObject* pQueue) override { nvn::QueueFlush(pQueue); }
    void QueueFinish(NvnQueueObject* pQueue) override { nvn::QueueFinish(pQueue); }
    void QueueFenceSync(NvnQueueObject* pQueue, NvnSyncObject* pSync, u32 condition, u32 flags) override {
        nvn::QueueFenceSync(pQueue, pSync, condition, flags);
    }
    void QueueWaitSync(NvnQueueObject* pQueue, const NvnSyncObject* pSync) override { nvn::QueueWaitSync(pQueue, pSync); }
    void QueuePresentTexture(NvnQueueObject* pQueue, NvnWindowObject* pWindow, s32 textureIndex) override {
        nvn::QueuePresentTexture(pQueue, pWindow, textureIndex);
    }
    bool SyncInit(NvnSyncObject* pSync, Device* pDevice) override { return nvn::SyncInitialize(pSync, GetNvnDevice(pDevice)) != 0; }
    u32 SyncWait(const NvnSyncObject* pSync, u64 timeout) override { return nvn::SyncWait(pSync, timeout); }
    bool NvnSyncInitialize(NvnSyncObject* pSync, NvnDeviceObject* pNvnDevice) override { return nvn::SyncInitialize(pSync, pNvnDevice) != 0; }
    void QueueBuilderSetDevice(NvnQueueBuilderObject* pBuilder, NvnDeviceObject* pNvnDevice) override {
        nvn::QueueBuilderSetDevice(pBuilder, pNvnDevice);
    }
    void QueueBuilderSetDefaults(NvnQueueBuilderObject* pBuilder) override { nvn::QueueBuilderSetDefaults(pBuilder); }
    void QueueBuilderSetFlags(NvnQueueBuilderObject* pBuilder, QueueFlags flags) override {
        nvn::QueueBuilderSetFlags(pBuilder, static_cast<s32>(flags));
    }
    void QueueBuilderSetCommandMemorySize(NvnQueueBuilderObject* pBuilder, s64 size) override {
        nvn::QueueBuilderSetCommandMemorySize(pBuilder, size);
    }
    void QueueBuilderSetComputeMemorySize(NvnQueueBuilderObject* pBuilder, s64 size) override {
        nvn::QueueBuilderSetComputeMemorySize(pBuilder, size);
    }
    void QueueBuilderSetControlMemorySize(NvnQueueBuilderObject* pBuilder, s64 size) override {
        nvn::QueueBuilderSetControlMemorySize(pBuilder, size);
    }
    s64 QueueBuilderGetQueueMemorySize(const NvnQueueBuilderObject* pBuilder) override {
        return nvn::QueueBuilderGetQueueMemorySize(pBuilder);
    }
    void QueueBuilderSetQueueMemory(NvnQueueBuilderObject* pBuilder, u8* pMemory, s64 size) override {
        nvn::QueueBuilderSetQueueMemory(pBuilder, pMemory, size);
    }
    void QueueBuilderSetPrimaryQueue(NvnQueueBuilderObject* pBuilder, NvnQueueObject* pQueue) override {
        nvn::QueueBuilderSetPrimaryQueue(pBuilder, pQueue);
    }
    bool QueueInitialize(NvnQueueObject* pQueue, const NvnQueueBuilderObject* pBuilder) override {
        return nvn::QueueInitialize(pQueue, pBuilder) != 0;
    }
    void EventBuilderSetDefaults(NvnEventBuilderObject* pBuilder) override { nvn::EventBuilderSetDefaults(pBuilder); }
    void EventBuilderSetStorage(NvnEventBuilderObject* pBuilder, const NvnMemoryPoolObject* pPool, s64 offset) override {
        nvn::EventBuilderSetStorage(pBuilder, pPool, offset);
    }
    bool EventInitialize(NvnEventObject* pEvent, const NvnEventBuilderObject* pBuilder) override {
        return nvn::EventInitialize(pEvent, pBuilder) != 0;
    }
    u64 BootstrapLoader(const char* pName) override { return nvn::BootstrapLoader(pName); }
    void DeviceBuilderSetDefaults(NvnDeviceBuilderObject* pBuilder) override { nvn::DeviceBuilderSetDefaults(pBuilder); }
    void DeviceBuilderSetFlags(NvnDeviceBuilderObject* pBuilder, DeviceFlag flags) override {
        nvn::DeviceBuilderSetFlags(pBuilder, nn::util::ToUnderlying(flags));
    }
    bool DeviceInitialize(NvnDeviceObject* pDevice, const NvnDeviceBuilderObject* pBuilder) override {
        return nvn::DeviceInitialize(pDevice, pBuilder) != 0;
    }
    void DeviceInstallDebugCallback(NvnDeviceObject* pDevice, engine::GuestCode callback, u64 userData,
                                    bool enable) override {
        nvn::DeviceInstallDebugCallback(pDevice, static_cast<u64>(callback), userData, enable ? 1u : 0u);
    }
    void InstallGlobalDebugCallback(engine::GuestCode callback, u64 userData) override {
        nvn::InstallGlobalDebugCallback(static_cast<u64>(callback), userData);
    }
    void QueueFinalize(NvnQueueObject* pQueue) override { nvn::QueueFinalize(pQueue); }
    void EventFinalize(NvnEventObject* pEvent) override { nvn::EventFinalize(pEvent); }
    void NvnSyncFinalize(NvnSyncObject* pSync) override { nvn::SyncFinalize(pSync); }
    void EventSignal(NvnEventObject* pEvent, u32 mode, u32 value) override { nvn::EventSignal(pEvent, mode, value); }
    u32 EventGetValue(const NvnEventObject* pEvent) override { return nvn::EventGetValue(pEvent); }
    u64 DeviceGetTimestampInNanoseconds(const Device* pDevice, const void* pCounterData) override {
        return nvn::DeviceGetTimestampInNanoseconds(GetNvnDevice(pDevice), pCounterData);
    }
    bool WindowInit(NvnWindowObject* pWindow, const Device* pDevice, const WindowDesc& desc) override {
        NvnObjectStorage<NvnWindowBuilderObject, 0x80> room = {};   // (the room the backend gives it)
        NvnWindowBuilderObject& builder = room.object;
        nvn::WindowBuilderSetDefaults(&builder);
        nvn::WindowBuilderSetDevice(&builder, GetNvnDevice(pDevice));
        nvn::WindowBuilderSetNativeWindow(&builder, desc.pNativeWindow);
        nvn::WindowBuilderSetTextures(&builder, desc.numTextures, desc.ppTextures);
        nvn::WindowBuilderSetNumActiveTextures(&builder, desc.numActiveTextures);
        nvn::WindowBuilderSetPresentInterval(&builder, desc.presentInterval);
        return nvn::WindowInitialize(pWindow, &builder) != 0;
    }
    void WindowFinalize(NvnWindowObject* pWindow) override { nvn::WindowFinalize(pWindow); }
    u32 WindowAcquireTexture(NvnWindowObject* pWindow, NvnSyncObject* pSync, s32* pTextureIndex) override {
        return nvn::WindowAcquireTexture(pWindow, pSync, pTextureIndex);
    }
    void WindowSetCrop(NvnWindowObject* pWindow, s32 x, s32 y, s32 width, s32 height) override {
        nvn::WindowSetCrop(pWindow, x, y, width, height);
    }
    void WindowSetNumActiveTextures(NvnWindowObject* pWindow, s32 numActiveTextures) override {
        nvn::WindowSetNumActiveTextures(pWindow, numActiveTextures);
    }
    void WindowSetPresentInterval(NvnWindowObject* pWindow, s32 presentInterval) override {
        nvn::WindowSetPresentInterval(pWindow, presentInterval);
    }

private:
    static void FillTextureBuilder(NvnTextureBuilderObject* pBuilder, const Device* pDevice, const TextureDesc& desc) {
        FillNvnTextureBuilder(pBuilder, pDevice, desc);
    }
};

NvnResourceBackend g_NvnResourceBackend;
ResourceBackend* g_pResourceBackend = &g_NvnResourceBackend;

}  // namespace

void FillNvnTextureBuilder(NvnTextureBuilderObject* pBuilder, const Device* pDevice, const TextureDesc& desc) {
    nvn::TextureBuilderSetDevice(pBuilder, GetNvnDevice(pDevice));
    nvn::TextureBuilderSetDefaults(pBuilder);
    nvn::TextureBuilderSetTarget(pBuilder, nn::util::ToUnderlying(desc.target));
    nvn::TextureBuilderSetWidth(pBuilder, desc.width);
    nvn::TextureBuilderSetHeight(pBuilder, desc.height);
    if (desc.depth > 1 || desc.target == nvn::TextureTarget::Target3d || desc.target == nvn::TextureTarget::Target2dArray ||
        desc.target == nvn::TextureTarget::Target2dMultisampleArray || desc.target == nvn::TextureTarget::TargetCubemapArray) {
        nvn::TextureBuilderSetDepth(pBuilder, desc.depth);
    }
    nvn::TextureBuilderSetLevels(pBuilder, desc.levels);
    nvn::TextureBuilderSetFormat(pBuilder, nn::util::ToUnderlying(desc.format));
    if (desc.samples > 0) nvn::TextureBuilderSetSamples(pBuilder, desc.samples);
    if (desc.depthStencilMode != nvn::TextureDepthStencilMode::Depth) {
        nvn::TextureBuilderSetDepthStencilMode(pBuilder, nn::util::ToUnderlying(desc.depthStencilMode));
    }
    if (desc.flags != nvn::TextureFlags::None) nvn::TextureBuilderSetFlags(pBuilder, nn::util::ToUnderlying(desc.flags));
    if (desc.stride != 0) nvn::TextureBuilderSetStride(pBuilder, desc.stride);
    if (desc.hasSwizzle) {
        nvn::TextureBuilderSetSwizzle(pBuilder, nn::util::ToUnderlying(desc.swizzle[0]), nn::util::ToUnderlying(desc.swizzle[1]),
                                      nn::util::ToUnderlying(desc.swizzle[2]), nn::util::ToUnderlying(desc.swizzle[3]));
    }
}

ResourceBackend& GetNvnResourceBackend() { return g_NvnResourceBackend; }
ResourceBackend& GetResourceBackend() { return *g_pResourceBackend; }
void SetResourceBackend(ResourceBackend* pBackend) {
    g_pResourceBackend = pBackend ? pBackend : &g_NvnResourceBackend;
}

// The command buffer's life and memory, and its lists: the runtime's (runtime/nvn_native.c), whose handle of a list is the
// renderer's list
bool CommandBuffer::InitializeNative(NvnDeviceObject* pNvnDevice) const {
    return nvn::CommandBufferInitialize(m_pNativeCommandBuffer, pNvnDevice) != 0;
}
void CommandBuffer::FinalizeNative() const { nvn::CommandBufferFinalize(m_pNativeCommandBuffer); }
void CommandBuffer::AddControlMemory(void* pMemory, u64 size) const {
    nvn::CommandBufferAddControlMemory(m_pNativeCommandBuffer, pMemory, size);
}
void CommandBuffer::AddCommandMemory(NvnMemoryPoolObject* pPool, u64 offset, u64 size) const {
    nvn::CommandBufferAddCommandMemory(m_pNativeCommandBuffer, pPool, offset, size);
}
void CommandBuffer::BeginRecording(const CommandListInfo& info) const {
    const gpu_list_info list = {
        .kind = nn::util::ToUnderlying(info.kind),
        .load_kind = nn::util::ToUnderlying(info.loadKind),
        .lr = 0,
        .pass_key = reinterpret_cast<u64>(info.pPassKey),
    };
    nvn::CommandBufferBeginRecording(m_pNativeCommandBuffer, &list);
}
void CommandBuffer::ContinueRecording() const { nvn::CommandBufferBeginRecording(m_pNativeCommandBuffer, nullptr); }
CommandListRef CommandBuffer::EndRecording() const {
    return CommandListRef(reinterpret_cast<NativeCommandList*>(nvn::CommandBufferEndRecording(m_pNativeCommandBuffer)));
}
u64 CommandBuffer::GetControlMemoryUsed() const { return nvn::CommandBufferGetControlMemoryUsed(m_pNativeCommandBuffer); }
u64 CommandBuffer::GetCommandMemoryUsed() const { return nvn::CommandBufferGetCommandMemoryUsed(m_pNativeCommandBuffer); }
void CommandBuffer::SetMemoryCallback(const void* pCallback) const {
    nvn::CommandBufferSetMemoryCallback(m_pNativeCommandBuffer, pCallback);
}
void CommandBuffer::SetMemoryCallbackData(void* pData) const { nvn::CommandBufferSetMemoryCallbackData(m_pNativeCommandBuffer, pData); }
void CommandBuffer::SetCommandMemoryCallbackEnabled(bool enable) const {
    nvn::CommandBufferSetCommandMemoryCallbackEnabled(m_pNativeCommandBuffer, enable ? 1u : 0u);
}

}  // namespace nn::gfx
