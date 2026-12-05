#include "nn/gfx/gfx_NvnBackend.h"

#include "nn/gfx/gfx_Buffer.h"
#include "nvn/nvn_Enum.h"
#include "nvn/nvn_Procs.h"

namespace nn::gfx {
namespace {

const nvn::Procs& Nvn() { return nvn::GetProcs(); }

struct NvnBuilder {
    alignas(8) u8 data[0x100] = {};
};

class NvnBackend final : public CommandBufferBackend {
public:
    void BindBlendState(void* pCmd, const BlendTargetState* pState) override {
        Nvn().CommandBufferBindBlendState(pCmd, pState);
    }
    void BindChannelMaskState(void* pCmd, const void* pState) override {
        Nvn().CommandBufferBindChannelMaskState(pCmd, pState);
    }
    void BindColorState(void* pCmd, const void* pState) override { Nvn().CommandBufferBindColorState(pCmd, pState); }
    void SetBlendColor(void* pCmd, const f32 rgba[4]) override { Nvn().CommandBufferSetBlendColor(pCmd, rgba); }
    void BindDepthStencilState(void* pCmd, const void* pState) override {
        Nvn().CommandBufferBindDepthStencilState(pCmd, pState);
    }
    void SetStencilValueMask(void* pCmd, u32 faces, u32 mask) override {
        Nvn().CommandBufferSetStencilValueMask(pCmd, faces, mask);
    }
    void SetStencilMask(void* pCmd, u32 faces, u32 mask) override { Nvn().CommandBufferSetStencilMask(pCmd, faces, mask); }
    void SetStencilRef(void* pCmd, u32 faces, u32 ref) override {
        Nvn().CommandBufferSetStencilRef(pCmd, faces, static_cast<s32>(ref));
    }
    void SetDepthBounds(void* pCmd, bool enable, f32 nearValue, f32 farValue) override {
        Nvn().CommandBufferSetDepthBounds(pCmd, enable, nearValue, farValue);
    }
    void BindPolygonState(void* pCmd, const void* pState) override { Nvn().CommandBufferBindPolygonState(pCmd, pState); }
    void SetPolygonOffsetClamp(void* pCmd, f32 factor, f32 units, f32 clamp) override {
        Nvn().CommandBufferSetPolygonOffsetClamp(pCmd, factor, units, clamp);
    }
    void BindMultisampleState(void* pCmd, const void* pState) override {
        Nvn().CommandBufferBindMultisampleState(pCmd, pState);
    }
    void SetSampleMask(void* pCmd, u32 mask) override { Nvn().CommandBufferSetSampleMask(pCmd, mask); }
    void SetDepthClamp(void* pCmd, bool enable) override { Nvn().CommandBufferSetDepthClamp(pCmd, enable); }
    void SetRasterizerDiscard(void* pCmd, bool enable) override {
        Nvn().CommandBufferSetRasterizerDiscard(pCmd, enable);
    }
    void SetConservativeRasterEnable(void* pCmd, bool enable) override {
        Nvn().CommandBufferSetConservativeRasterEnable(pCmd, enable);
    }

    void BindProgram(void* pCmd, const void* pProgram, u32 stages) override {
        Nvn().CommandBufferBindProgram(pCmd, pProgram, stages);
    }
    void BindVertexAttribState(void* pCmd, s32 count, const void* pAttribs) override {
        Nvn().CommandBufferBindVertexAttribState(pCmd, count, pAttribs);
    }
    void BindVertexStreamState(void* pCmd, s32 count, const void* pStreams) override {
        Nvn().CommandBufferBindVertexStreamState(pCmd, count, pStreams);
    }
    void BindVertexBuffer(void* pCmd, s32 index, u64 address, usize size) override {
        Nvn().CommandBufferBindVertexBuffer(pCmd, index, address, size);
    }
    void BindUniformBuffer(void* pCmd, u32 stage, s32 slot, u64 address, usize size) override {
        Nvn().CommandBufferBindUniformBuffer(pCmd, stage, slot, address, size);
    }
    void BindStorageBuffer(void* pCmd, u32 stage, s32 slot, u64 address, usize size) override {
        Nvn().CommandBufferBindStorageBuffer(pCmd, stage, slot, address, size);
    }

    /// The engine's device object begins with NVN's
    u64 GetTextureHandle(void* pDevice, u32 texture, u32 sampler) override {
        return Nvn().DeviceGetTextureHandle(GetNvnDevice(pDevice), static_cast<s32>(texture),
                                            static_cast<s32>(sampler));
    }
    void BindTexture(void* pCmd, u32 stage, s32 slot, u64 handle) override {
        Nvn().CommandBufferBindTexture(pCmd, stage, slot, handle);
    }

    void DrawArraysInstanced(void* pCmd, u32 primitive, s32 first, s32 count, s32 instances,
                             s32 baseInstance) override {
        Nvn().CommandBufferDrawArraysInstanced(pCmd, primitive, first, count, baseInstance, instances);
    }
    void DrawElementsInstanced(void* pCmd, u32 primitive, u32 indexType, u64 address, s32 count, s32 baseVertex,
                               s32 instances, s32 baseInstance) override {
        Nvn().CommandBufferDrawElementsInstanced(pCmd, primitive, indexType, count, address, baseVertex, baseInstance,
                                                 instances);
    }

    void CallCommands(void* pCmd, const u64* pList) override {
        if (pList) Nvn().CommandBufferCallCommands(pCmd, 1, pList);
    }
    void CallCommandLists(void* pCmd, s32 count, const u64* pHandles) override {
        Nvn().CommandBufferCallCommands(pCmd, count, pHandles);
    }
    void DrawMeshTasks(void* pCmd, u32 first, u32 count) override {
        Nvn().CommandBufferDrawMeshTasks(pCmd, first, count);
    }
    void ResetCounter(void* pCmd) override { Nvn().CommandBufferResetCounter(pCmd, 1); }
    void ResetCounter(void* pCmd, u32 type) override { Nvn().CommandBufferResetCounter(pCmd, type); }
    void SetPointSize(void* pCmd, f32 size) override { Nvn().CommandBufferSetPointSize(pCmd, size); }
    void SetLineWidth(void* pCmd, f32 width) override { Nvn().CommandBufferSetLineWidth(pCmd, width); }
    void ReportCounter(void* pCmd, u64 address) override { Nvn().CommandBufferReportCounter(pCmd, 1, address); }
    void ReportCounter(void* pCmd, u32 type, u64 address) override {
        Nvn().CommandBufferReportCounter(pCmd, type, address);
    }
    void SetRenderEnable(void* pCmd, bool enable) override {
        Nvn().CommandBufferSetRenderEnable(pCmd, enable ? 1u : 0u);
    }
    void SetRenderEnableConditional(void* pCmd, u32 mode, u64 address) override {
        Nvn().CommandBufferSetRenderEnableConditional(pCmd, mode, address);
    }
    void SetGeometryMode(void* pCmd, u8 mode) override {
        Nvn().CommandBufferSetGeometryProcessingMode(pCmd, mode);
    }
    void DispatchCompute(void* pCmd, s32 x, s32 y, s32 z) override {
        Nvn().CommandBufferDispatchCompute(pCmd, x, y, z);
    }
    void Barrier(void* pCmd, u32 bits) override { Nvn().CommandBufferBarrier(pCmd, bits); }
    void DispatchComputeIndirect(void* pCmd, u64 indirectAddress) override {
        Nvn().CommandBufferDispatchComputeIndirect(pCmd, indirectAddress);
    }
    void DrawMeshTasksIndirect(void* pCmd, u64 indirectAddress) override {
        Nvn().CommandBufferDrawMeshTasksIndirect(pCmd, indirectAddress);
    }
    void SetTiledCacheAction(void* pCmd, u32 action) override {
        Nvn().CommandBufferSetTiledCacheAction(pCmd, action);
    }
    void SetPrimitiveRestart(void* pCmd, bool enable, u32 index) override {
        Nvn().CommandBufferSetPrimitiveRestart(pCmd, enable ? 1u : 0u, index);
    }
    void SetTiledCacheTileSize(void* pCmd, u32 width, u32 height) override {
        Nvn().CommandBufferSetTiledCacheTileSize(pCmd, width, height);
    }

    // Pass & target scoping
    void BeginRendering(void* pCmd, const RenderingInfo& info) override {
        const void* colorTextures[RenderingInfo::MaxColorAttachments] = {};
        const void* colorViews[RenderingInfo::MaxColorAttachments] = {};
        for (s32 i = 0; i < info.colorAttachmentCount; ++i) {
            colorTextures[i] = info.colorAttachments[i].pTexture;
            colorViews[i] = info.colorAttachments[i].pView;
        }
        Nvn().CommandBufferSetRenderTargets(pCmd, info.colorAttachmentCount, colorTextures, colorViews,
                                            info.depthAttachment.pTexture, info.depthAttachment.pView);
        if (info.renderAreaWidth > 0 && info.renderAreaHeight > 0) {
            Nvn().CommandBufferSetScissor(pCmd, info.renderAreaX, info.renderAreaY,
                                          static_cast<u32>(info.renderAreaWidth),
                                          static_cast<u32>(info.renderAreaHeight));
            Nvn().CommandBufferSetViewport(pCmd, info.renderAreaX, info.renderAreaY,
                                           static_cast<u32>(info.renderAreaWidth),
                                           static_cast<u32>(info.renderAreaHeight));
        }
        for (s32 i = 0; i < info.colorAttachmentCount; ++i) {
            if (info.colorAttachments[i].pTexture && info.colorAttachments[i].loadOp == LoadOp_Clear) {
                Nvn().CommandBufferClearColor(pCmd, i, info.colorAttachments[i].clearColor, ClearColorMask_Rgba);
            }
        }
        if (info.depthAttachment.pTexture) {
            const bool clearDepth = info.depthAttachment.depthLoadOp == LoadOp_Clear;
            const bool clearStencil = info.depthAttachment.stencilLoadOp == LoadOp_Clear;
            if (clearDepth || clearStencil) {
                Nvn().CommandBufferClearDepthStencil(pCmd, info.depthAttachment.clearDepth, clearDepth ? 1u : 0u,
                                                     static_cast<s32>(info.depthAttachment.clearStencil),
                                                     clearStencil ? 0xff : 0);
            }
        }
    }
    void EndRendering(void*) override {}
    void SetRenderTargets(void* pCmd, s32 count, const void* const* ppTextures, const void* const* ppViews,
                          const void* pDepthTexture, const void* pDepthView) override {
        Nvn().CommandBufferSetRenderTargets(pCmd, count, ppTextures, ppViews, pDepthTexture, pDepthView);
    }
    void BeginSecondary(void* pCmd, const SecondaryInheritanceInfo& info) override {
        Nvn().CommandBufferSetRecordingMode(pCmd, info.recordingMode);
    }
    void EndSecondary(void*) override {}
    void SetRecordingMode(void* pCmd, u32 mode) override { Nvn().CommandBufferSetRecordingMode(pCmd, mode); }
    void SetComputeOverlapMode(void* pCmd, u32 mode) override {
        Nvn().CommandBufferSetComputeOverlapMode(pCmd, mode);
    }

    // Viewports, scissors, depth range
    void SetViewport(void* pCmd, s32 x, s32 y, s32 width, s32 height) override {
        Nvn().CommandBufferSetViewport(pCmd, x, y, static_cast<u32>(width), static_cast<u32>(height));
    }
    void SetViewports(void* pCmd, s32 first, s32 count, const f32* pRects) override {
        Nvn().CommandBufferSetViewports(pCmd, first, count, pRects);
    }
    void SetDepthRange(void* pCmd, f32 nearValue, f32 farValue) override {
        Nvn().CommandBufferSetDepthRange(pCmd, nearValue, farValue);
    }
    void SetDepthRanges(void* pCmd, s32 first, s32 count, const f32* pRanges) override {
        Nvn().CommandBufferSetDepthRanges(pCmd, first, count, pRanges);
    }
    void SetScissor(void* pCmd, s32 x, s32 y, s32 width, s32 height) override {
        Nvn().CommandBufferSetScissor(pCmd, x, y, static_cast<u32>(width), static_cast<u32>(height));
    }
    void SetScissors(void* pCmd, s32 first, s32 count, const s32* pRects) override {
        Nvn().CommandBufferSetScissors(pCmd, first, count, pRects);
    }

    // Additional draws
    void DrawArrays(void* pCmd, u32 nvnPrimitive, s32 first, s32 count) override {
        Nvn().CommandBufferDrawArrays(pCmd, nvnPrimitive, first, count);
    }
    void DrawElementsIndirect(void* pCmd, u32 nvnPrimitive, u32 nvnIndexType, u64 indexAddress,
                              u64 indirectAddress) override {
        Nvn().CommandBufferDrawElementsIndirect(pCmd, nvnPrimitive, nvnIndexType, indexAddress, indirectAddress);
    }

    // Copies and clears
    void CopyTextureToTexture(void* pCmd, const void* pFrom, const void* pFromView, const CopyRegion* pFromRegion,
                              const void* pTo, const void* pToView, const CopyRegion* pToRegion, u32 flags) override {
        Nvn().CommandBufferCopyTextureToTexture(pCmd, pFrom, pFromView, pFromRegion, pTo, pToView, pToRegion, flags);
    }
    void ClearColor(void* pCmd, s32 index, const f32* pColor, u32 mask) override {
        Nvn().CommandBufferClearColor(pCmd, index, pColor, mask);
    }
    void ClearDepthStencil(void* pCmd, f32 depth, u32 depthMask, s32 stencil, u32 stencilMask) override {
        Nvn().CommandBufferClearDepthStencil(pCmd, depth, depthMask, stencil, static_cast<s32>(stencilMask));
    }
    void ClearTexture(void* pCmd, const void* pTexture, const void* pView, const CopyRegion* pRegion,
                      const f32* pColor, u32 mask) override {
        Nvn().CommandBufferClearTexture(pCmd, pTexture, pView, pRegion, pColor, mask);
    }
    void ClearBuffer(void* pCmd, u64 address, u64 size, u32 value) override {
        Nvn().CommandBufferClearBuffer(pCmd, address, size, value);
    }
    void UpdateUniformBuffer(void* pCmd, u64 address, u64 size, s64 offset, u64 dataSize,
                             const void* pData) override {
        Nvn().CommandBufferUpdateUniformBuffer(pCmd, address, size, offset, dataSize, pData);
    }

    // Push constants, deferred/batch/image binds, shading rate
    void PushComputeConstants(void* pCmd, u32 unk, s32 offset, u32 size, const void* pData) override {
        Nvn().CommandBufferPushComputeConstants(pCmd, unk, offset, size, pData);
    }
    void BindTextures(void* pCmd, u32 nvnStage, s32 first, s32 count, const u64* pHandles) override {
        Nvn().CommandBufferBindTextures(pCmd, nvnStage, first, count, pHandles);
    }
    void BindTexturesDeferred(void* pCmd, u32 nvnStage, s32 first, s32 count, const u64* pHandles) override {
        Nvn().CommandBufferBindTexturesDeferred(pCmd, nvnStage, first, count, pHandles);
    }
    void BindStorageBuffers(void* pCmd, u32 nvnStage, s32 first, s32 count, const BufferRange* pRanges) override {
        Nvn().CommandBufferBindStorageBuffers(pCmd, nvnStage, first, count, pRanges);
    }
    u64 GetImageHandle(void* pDevice, s32 textureId) override {
        return Nvn().DeviceGetImageHandle(GetNvnDevice(pDevice), textureId);
    }
    void BindImage(void* pCmd, u32 nvnStage, s32 slot, u64 handle) override {
        Nvn().CommandBufferBindImage(pCmd, nvnStage, slot, handle);
    }
    void BindImages(void* pCmd, u32 nvnStage, s32 first, s32 count, const u64* pHandles) override {
        Nvn().CommandBufferBindImages(pCmd, nvnStage, first, count, pHandles);
    }
    void BindShadingRateImage(void* pCmd, const void* pTexture, u32 level) override {
        Nvn().CommandBufferBindShadingRateImage(pCmd, pTexture, level);
    }
    void SetShadingRatePaletteMode(void* pCmd, u32 mode) override {
        Nvn().CommandBufferSetShadingRatePaletteMode(pCmd, mode);
    }
    void ShadingRateImagePalette(void* pCmd, u32 viewport, u32 count, const void* pRates) override {
        Nvn().CommandBufferShadingRateImagePalette(pCmd, viewport, count, pRates);
    }
    void SetConservativeRasterMode(void* pCmd, u32 mode, u32 bits) override {
        Nvn().CommandBufferSetConservativeRasterMode(pCmd, mode, bits);
    }

    // Events & counters
    void SignalEvent(void* pCmd, void* pEvent, u32 mode, u32 stages, u32 flags, u32 value) override {
        Nvn().CommandBufferSignalEvent(pCmd, pEvent, mode, stages, flags, value);
    }
    void WaitEvent(void* pCmd, void* pEvent, u32 mode, u32 value) override {
        Nvn().CommandBufferWaitEvent(pCmd, pEvent, mode, value);
    }
    void ReportValue(void* pCmd, u32 value, u64 address) override {
        Nvn().CommandBufferReportValue(pCmd, value, address);
    }

    // CommandBuffer lifecycle & memory
    bool InitializeNative(void* pCmd, void* pDevice) override {
        return Nvn().CommandBufferInitialize(pCmd, pDevice) != 0;
    }
    void FinalizeNative(void* pCmd) override { Nvn().CommandBufferFinalize(pCmd); }
    void AddControlMemory(void* pCmd, void* pMemory, u64 size) override {
        Nvn().CommandBufferAddControlMemory(pCmd, pMemory, size);
    }
    void AddCommandMemory(void* pCmd, void* pPool, u64 offset, u64 size) override {
        Nvn().CommandBufferAddCommandMemory(pCmd, pPool, offset, size);
    }
    void BeginRecording(void* pCmd) override { Nvn().CommandBufferBeginRecording(pCmd); }
    u64 EndRecording(void* pCmd) override { return Nvn().CommandBufferEndRecording(pCmd); }
    u64 GetControlMemoryUsed(void* pCmd) override { return Nvn().CommandBufferGetControlMemoryUsed(pCmd); }
    u64 GetCommandMemoryUsed(void* pCmd) override { return Nvn().CommandBufferGetCommandMemoryUsed(pCmd); }
    void SetMemoryCallback(void* pCmd, const void* pCallback) override {
        Nvn().CommandBufferSetMemoryCallback(pCmd, pCallback);
    }
    void SetMemoryCallbackData(void* pCmd, void* pData) override {
        Nvn().CommandBufferSetMemoryCallbackData(pCmd, pData);
    }
    void SetCommandMemoryCallbackEnabled(void* pCmd, bool enable) override {
        Nvn().CommandBufferSetCommandMemoryCallbackEnabled(pCmd, enable ? 1u : 0u);
    }
    void SetTexturePool(void* pCmd, const void* pPool) override { Nvn().CommandBufferSetTexturePool(pCmd, pPool); }
    void SetSamplerPool(void* pCmd, const void* pPool) override { Nvn().CommandBufferSetSamplerPool(pCmd, pPool); }
    void SetShaderScratchMemory(void* pCmd, void* pPool, s64 offset, u64 size) override {
        Nvn().CommandBufferSetShaderScratchMemory(pCmd, pPool, offset, size);
    }
    void SetComputeWorkloadPriority(void* pCmd, u32 priority) override {
        Nvn().CommandBufferSetComputeWorkloadPriority(pCmd, priority);
    }

    void BindBlendDesc(void* pCmd, const BlendDesc& desc) override {
        u64 blend = 0;
        u32 color = 0;
        Nvn().BlendStateSetDefaults(&blend);
        Nvn().ColorStateSetDefaults(&color);
        for (s32 t = 0; t < BlendDesc::MaxTargets; ++t) {
            if (((desc.blendEnableMask >> t) & 1u) == 0) continue;
            const BlendTargetDesc& target = desc.targets[t];
            Nvn().ColorStateSetBlendEnable(&color, t, 1);
            Nvn().BlendStateSetBlendTarget(&blend, t);
            Nvn().BlendStateSetBlendFunc(&blend, target.srcColor, target.dstColor, target.srcAlpha, target.dstAlpha);
            Nvn().BlendStateSetBlendEquation(&blend, target.colorEquation, target.alphaEquation);
            Nvn().CommandBufferBindBlendState(pCmd, &blend);
        }
        Nvn().ColorStateSetLogicOp(&color, desc.logicOp);
        Nvn().CommandBufferBindColorState(pCmd, &color);
    }
    void BindChannelMasks(void* pCmd, u32 colorMask) override {
        u32 channels = 0;
        for (s32 t = 0; t < BlendDesc::MaxTargets; ++t) {
            const u32 mask = colorMask >> (4 * t);
            Nvn().ChannelMaskStateSetChannelMask(&channels, t, mask & 1u, (mask >> 1) & 1u, (mask >> 2) & 1u,
                                                 (mask >> 3) & 1u);
        }
        Nvn().CommandBufferBindChannelMaskState(pCmd, &channels);
    }
    void BindDepthStencilDesc(void* pCmd, const DepthStencilDesc& desc) override {
        u64 depthStencil = 0;
        Nvn().DepthStencilStateSetDepthTestEnable(&depthStencil, desc.depthTest);
        Nvn().DepthStencilStateSetDepthWriteEnable(&depthStencil, desc.depthWrite);
        Nvn().DepthStencilStateSetDepthFunc(&depthStencil, desc.depthFunc);
        Nvn().DepthStencilStateSetStencilTestEnable(&depthStencil, desc.stencilTest);
        Nvn().DepthStencilStateSetStencilFunc(&depthStencil, 3u, desc.stencilFunc);
        Nvn().DepthStencilStateSetStencilOp(&depthStencil, 3u, desc.stencilFail, desc.stencilDepthFail,
                                            desc.stencilDepthPass);
        Nvn().CommandBufferBindDepthStencilState(pCmd, &depthStencil);
    }
    void BindPolygonDesc(void* pCmd, const PolygonDesc& desc) override {
        u32 polygon = 0;
        Nvn().PolygonStateSetCullFace(&polygon, desc.cullMode);
        Nvn().PolygonStateSetFrontFace(&polygon, desc.frontFace);
        Nvn().PolygonStateSetPolygonMode(&polygon, desc.polygonMode);
        Nvn().PolygonStateSetPolygonOffsetEnables(&polygon, desc.offsetEnables);
        Nvn().CommandBufferBindPolygonState(pCmd, &polygon);
    }
};

class NvnResourceBackend final : public ResourceBackend {
public:
    u32 GetDeviceInteger(const void* pDevice, u32 info) override {
        if (!Nvn().DeviceGetInteger) return 0;
        s32 value = 0;
        Nvn().DeviceGetInteger(GetNvnDevice(pDevice), info, &value);
        return static_cast<u32>(value);
    }
    u64 GetTextureHandle(const void* pDevice, s32 textureId, s32 samplerId) override {
        if (!Nvn().DeviceGetTextureHandle) return 0;
        return Nvn().DeviceGetTextureHandle(GetNvnDevice(pDevice), textureId, samplerId);
    }
    u64 GetImageHandle(const void* pDevice, s32 textureId) override {
        if (!Nvn().DeviceGetImageHandle) return 0;
        return Nvn().DeviceGetImageHandle(GetNvnDevice(pDevice), textureId);
    }

    void MemoryPoolInit(void* pPool, const void* pDevice, u32 flags, void* pMemory, u64 size) override {
        if (!Nvn().MemoryPoolInitialize) return;
        NvnBuilder builder;
        Nvn().MemoryPoolBuilderSetDefaults(builder.data);
        Nvn().MemoryPoolBuilderSetDevice(builder.data, GetNvnDevice(pDevice));
        Nvn().MemoryPoolBuilderSetFlags(builder.data, flags);
        Nvn().MemoryPoolBuilderSetStorage(builder.data, pMemory, size);
        Nvn().MemoryPoolInitialize(pPool, builder.data);
    }
    void MemoryPoolFinalize(void* pPool) override {
        if (Nvn().MemoryPoolFinalize) Nvn().MemoryPoolFinalize(pPool);
    }
    u32 MemoryPoolGetFlags(void* pPool) override {
        return Nvn().MemoryPoolGetFlags ? Nvn().MemoryPoolGetFlags(pPool) : 0;
    }
    void MemoryPoolFlushMappedRange(void* pPool, s64 offset, u64 size) override {
        if (Nvn().MemoryPoolFlushMappedRange) Nvn().MemoryPoolFlushMappedRange(pPool, offset, size);
    }
    void MemoryPoolInvalidateMappedRange(void* pPool, s64 offset, u64 size) override {
        if (Nvn().MemoryPoolInvalidateMappedRange) Nvn().MemoryPoolInvalidateMappedRange(pPool, offset, size);
    }

    void BufferInit(void* pBuffer, const void* pDevice, void* pPool, s64 offset, u64 size) override {
        if (!Nvn().BufferInitialize) return;
        NvnBuilder builder;
        Nvn().BufferBuilderSetDefaults(builder.data);
        Nvn().BufferBuilderSetDevice(builder.data, GetNvnDevice(pDevice));
        Nvn().BufferBuilderSetStorage(builder.data, pPool, offset, size);
        Nvn().BufferInitialize(pBuffer, builder.data);
    }
    void BufferFinalize(void* pBuffer) override {
        if (Nvn().BufferFinalize) Nvn().BufferFinalize(pBuffer);
    }
    u64 BufferGetAddress(const void* pBuffer) override {
        return Nvn().BufferGetAddress ? Nvn().BufferGetAddress(pBuffer) : 0;
    }
    void* BufferMap(const void* pBuffer) override { return Nvn().BufferMap ? Nvn().BufferMap(pBuffer) : nullptr; }
    void BufferFlushMappedRange(const void* pBuffer, s64 offset, u64 size) override {
        if (Nvn().BufferFlushMappedRange) Nvn().BufferFlushMappedRange(pBuffer, offset, size);
    }
    void BufferInvalidateMappedRange(const void* pBuffer, s64 offset, u64 size) override {
        if (Nvn().BufferInvalidateMappedRange) Nvn().BufferInvalidateMappedRange(pBuffer, offset, size);
    }

    void TextureCalcSizes(const void* pDevice, const TextureDesc& desc, u64* pSize, u64* pAlign, u64* pZCullSize,
                          u32* pFlags) override {
        NvnBuilder builder;
        FillTextureBuilder(builder.data, pDevice, desc);
        if (pSize) *pSize = Nvn().TextureBuilderGetStorageSize(builder.data);
        if (pAlign) *pAlign = Nvn().TextureBuilderGetStorageAlignment(builder.data);
        if (pZCullSize) *pZCullSize = Nvn().TextureBuilderGetZCullStorageSize(builder.data);
        if (pFlags) *pFlags = Nvn().TextureBuilderGetFlags(builder.data);
    }
    bool TextureInit(void* pTexture, const void* pDevice, const TextureDesc& desc, void* pPool, s64 offset) override {
        NvnBuilder builder;
        FillTextureBuilder(builder.data, pDevice, desc);
        Nvn().TextureBuilderSetStorage(builder.data, pPool, offset);
        return Nvn().TextureInitialize(pTexture, builder.data) != 0;
    }
    void TextureFinalize(void* pTexture) override { Nvn().TextureFinalize(pTexture); }
    u32 TextureGetTarget(const void* pTexture) override { return Nvn().TextureGetTarget(pTexture); }
    s32 TextureGetWidth(const void* pTexture) override { return Nvn().TextureGetWidth(pTexture); }
    s32 TextureGetHeight(const void* pTexture) override { return Nvn().TextureGetHeight(pTexture); }
    s32 TextureGetDepth(const void* pTexture) override { return Nvn().TextureGetDepth(pTexture); }
    u32 TextureGetFormat(const void* pTexture) override { return Nvn().TextureGetFormat(pTexture); }
    u32 TextureGetFlags(const void* pTexture) override { return Nvn().TextureGetFlags(pTexture); }
    u64 TextureGetAddress(const void* pTexture) override { return Nvn().TextureGetTextureAddress(pTexture); }
    void TextureWriteTexels(const void* pTexture, const void* pView, const CopyRegion* pRegion,
                          const void* pTexels) override {
        Nvn().TextureWriteTexels(pTexture, pView, pRegion, pTexels);
    }

    void TextureViewSetDefaults(void* pView) override { Nvn().TextureViewSetDefaults(pView); }
    void TextureViewSetTarget(void* pView, u32 target) override { Nvn().TextureViewSetTarget(pView, target); }
    void TextureViewSetFormat(void* pView, u32 format) override { Nvn().TextureViewSetFormat(pView, format); }
    void TextureViewSetLevels(void* pView, s32 base, s32 count) override {
        Nvn().TextureViewSetLevels(pView, base, count);
    }
    void TextureViewSetLayers(void* pView, s32 first, s32 count) override {
        Nvn().TextureViewSetLayers(pView, first, count);
    }
    void TextureViewSetSwizzle(void* pView, u32 r, u32 g, u32 b, u32 a) override {
        Nvn().TextureViewSetSwizzle(pView, r, g, b, a);
    }
    void TextureViewSetDepthStencilMode(void* pView, u32 mode) override {
        Nvn().TextureViewSetDepthStencilMode(pView, mode);
    }
    bool TextureViewGetLevels(const void* pView, s32* pBase, s32* pCount) override {
        return Nvn().TextureViewGetLevels(pView, pBase, pCount) != 0;
    }
    bool TextureViewGetLayers(const void* pView, s32* pFirst, s32* pCount) override {
        return Nvn().TextureViewGetLayers(pView, pFirst, pCount) != 0;
    }
    bool TextureViewGetTarget(const void* pView, u32* pTarget) override {
        return Nvn().TextureViewGetTarget(pView, pTarget) != 0;
    }

    bool SamplerInit(void* pSampler, const void* pDevice, const SamplerDesc& desc) override {
        NvnBuilder builder;
        Nvn().SamplerBuilderSetDevice(builder.data, GetNvnDevice(pDevice));
        Nvn().SamplerBuilderSetDefaults(builder.data);
        Nvn().SamplerBuilderSetMinMagFilter(builder.data, desc.minFilter, desc.magFilter);
        Nvn().SamplerBuilderSetWrapMode(builder.data, desc.wrapS, desc.wrapT, desc.wrapR);
        Nvn().SamplerBuilderSetLodClamp(builder.data, desc.minLod, desc.maxLod);
        Nvn().SamplerBuilderSetLodBias(builder.data, desc.lodBias);
        Nvn().SamplerBuilderSetCompare(builder.data, desc.compareMode, desc.compareFunc);
        Nvn().SamplerBuilderSetBorderColor(builder.data, desc.borderColor);
        Nvn().SamplerBuilderSetMaxAnisotropy(builder.data, desc.maxAnisotropy);
        Nvn().SamplerBuilderSetReductionFilter(builder.data, desc.reductionFilter);
        return Nvn().SamplerInitialize(pSampler, builder.data) != 0;
    }
    void SamplerFinalize(void* pSampler) override { Nvn().SamplerFinalize(pSampler); }
    void RegisterTexture(void* pPool, s32 id, const void* pTexture, const void* pView) override {
        Nvn().TexturePoolRegisterTexture(pPool, id, pTexture, pView);
    }
    void RegisterSampler(void* pPool, s32 id, const void* pSampler) override {
        Nvn().SamplerPoolRegisterSampler(pPool, id, pSampler);
    }

    bool ProgramInit(void* pProgram, const void* pDevice) override {
        return Nvn().ProgramInitialize(pProgram, GetNvnDevice(pDevice)) != 0;
    }
    void ProgramFinalize(void* pProgram) override { Nvn().ProgramFinalize(pProgram); }
    bool ProgramSetShaders(void* pProgram, s32 count, const void* pShaders) override {
        return Nvn().ProgramSetShaders(pProgram, count, pShaders) != 0;
    }

    void QueueSubmitCommands(void* pQueue, s32 count, const u64* pHandles) override {
        Nvn().QueueSubmitCommands(pQueue, count, pHandles);
    }
    void QueueFlush(void* pQueue) override { Nvn().QueueFlush(pQueue); }
    void QueueFinish(void* pQueue) override { Nvn().QueueFinish(pQueue); }
    void QueueFenceSync(void* pQueue, void* pSync, u32 condition, u32 flags) override {
        Nvn().QueueFenceSync(pQueue, pSync, condition, flags);
    }
    void QueueWaitSync(void* pQueue, const void* pSync) override { Nvn().QueueWaitSync(pQueue, pSync); }
    void QueuePresentTexture(void* pQueue, void* pWindow, s32 textureIndex) override {
        Nvn().QueuePresentTexture(pQueue, pWindow, textureIndex);
    }
    bool SyncInit(void* pSync, void* pDevice) override { return Nvn().SyncInitialize(pSync, GetNvnDevice(pDevice)) != 0; }
    u32 SyncWait(const void* pSync, u64 timeout) override { return Nvn().SyncWait(pSync, timeout); }
    void EventSignal(void* pEvent, u32 mode, u32 value) override { Nvn().EventSignal(pEvent, mode, value); }
    u32 EventGetValue(const void* pEvent) override { return Nvn().EventGetValue(pEvent); }
    u64 DeviceGetTimestampInNanoseconds(const void* pDevice, const void* pCounterData) override {
        return Nvn().DeviceGetTimestampInNanoseconds(GetNvnDevice(pDevice), pCounterData);
    }
    bool WindowInit(void* pWindow, const void* pDevice, const WindowDesc& desc) override {
        u8 builder[0x80] = {};
        const nvn::Procs& nvn = Nvn();
        nvn.WindowBuilderSetDefaults(builder);
        nvn.WindowBuilderSetDevice(builder, GetNvnDevice(pDevice));
        nvn.WindowBuilderSetNativeWindow(builder, desc.pNativeWindow);
        nvn.WindowBuilderSetTextures(builder, desc.numTextures, desc.ppTextures);
        nvn.WindowBuilderSetNumActiveTextures(builder, desc.numActiveTextures);
        nvn.WindowBuilderSetPresentInterval(builder, desc.presentInterval);
        return nvn.WindowInitialize(pWindow, builder) != 0;
    }
    void WindowFinalize(void* pWindow) override { Nvn().WindowFinalize(pWindow); }
    u32 WindowAcquireTexture(void* pWindow, void* pSync, s32* pTextureIndex) override {
        return Nvn().WindowAcquireTexture(pWindow, pSync, pTextureIndex);
    }
    void WindowSetCrop(void* pWindow, s32 x, s32 y, s32 width, s32 height) override {
        Nvn().WindowSetCrop(pWindow, x, y, width, height);
    }
    void WindowSetNumActiveTextures(void* pWindow, s32 numActiveTextures) override {
        Nvn().WindowSetNumActiveTextures(pWindow, numActiveTextures);
    }
    void WindowSetPresentInterval(void* pWindow, s32 presentInterval) override {
        Nvn().WindowSetPresentInterval(pWindow, presentInterval);
    }

private:
    static void FillTextureBuilder(void* pBuilder, const void* pDevice, const TextureDesc& desc) {
        FillNvnTextureBuilder(pBuilder, pDevice, desc);
    }
};

NvnBackend g_NvnBackend;
CommandBufferBackend* g_pCommandBackend = &g_NvnBackend;
NvnResourceBackend g_NvnResourceBackend;
ResourceBackend* g_pResourceBackend = &g_NvnResourceBackend;

}  // namespace

void FillNvnTextureBuilder(void* pBuilder, const void* pDevice, const TextureDesc& desc) {
    const nvn::Procs& nvn = Nvn();
    nvn.TextureBuilderSetDevice(pBuilder, GetNvnDevice(pDevice));
    nvn.TextureBuilderSetDefaults(pBuilder);
    nvn.TextureBuilderSetTarget(pBuilder, desc.target);
    nvn.TextureBuilderSetWidth(pBuilder, desc.width);
    nvn.TextureBuilderSetHeight(pBuilder, desc.height);
    if (desc.depth > 1 || desc.target == 2 || desc.target == 4 || desc.target == 6 || desc.target == 9) {
        nvn.TextureBuilderSetDepth(pBuilder, desc.depth);
    }
    nvn.TextureBuilderSetLevels(pBuilder, desc.levels);
    nvn.TextureBuilderSetFormat(pBuilder, desc.format);
    if (desc.samples > 0) nvn.TextureBuilderSetSamples(pBuilder, desc.samples);
    if (desc.depthStencilMode != 0) nvn.TextureBuilderSetDepthStencilMode(pBuilder, desc.depthStencilMode);
    if (desc.flags != 0) nvn.TextureBuilderSetFlags(pBuilder, desc.flags);
    if (desc.stride != 0) nvn.TextureBuilderSetStride(pBuilder, desc.stride);
    if (desc.hasSwizzle) {
        nvn.TextureBuilderSetSwizzle(pBuilder, desc.swizzle[0], desc.swizzle[1], desc.swizzle[2], desc.swizzle[3]);
    }
}

CommandBufferBackend& GetNvnBackend() { return g_NvnBackend; }
CommandBufferBackend& GetDefaultCommandBackend() { return *g_pCommandBackend; }
void SetDefaultCommandBackend(CommandBufferBackend* pBackend) {
    g_pCommandBackend = pBackend ? pBackend : &g_NvnBackend;
}
ResourceBackend& GetNvnResourceBackend() { return g_NvnResourceBackend; }
ResourceBackend& GetResourceBackend() { return *g_pResourceBackend; }
void SetResourceBackend(ResourceBackend* pBackend) {
    g_pResourceBackend = pBackend ? pBackend : &g_NvnResourceBackend;
}

NvnCommandBuffer::NvnCommandBuffer(const CommandBuffer& engine) {
    SetDevice(engine.GetDevice());
    SetNativeCommandBuffer(engine.GetNativeCommandBuffer());
    SetBackend(&g_NvnBackend);
}

NvnCommandBuffer::NvnCommandBuffer(void* pNativeCommandBuffer, void* pDevice) {
    SetDevice(pDevice);
    SetNativeCommandBuffer(pNativeCommandBuffer);
    SetBackend(&g_NvnBackend);
}

}  // namespace nn::gfx
