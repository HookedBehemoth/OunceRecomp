#include "nn/gfx/gfx_NvnBackend.h"

#include "nn/gfx/gfx_Buffer.h"
#include "nvn/nvn_Enum.h"
#include "nvn/nvn_Procs.h"

namespace nn::gfx {
namespace {


class NvnBackend final : public CommandBufferBackend {
public:
    void BindBlendState(NvnCommandBufferObject* pCmd, const BlendTargetState* pState) override {
        nvn::CommandBufferBindBlendState(pCmd, &pState->nvn);
    }
    void BindChannelMaskState(NvnCommandBufferObject* pCmd, const NvnChannelMaskStateObject* pState) override {
        nvn::CommandBufferBindChannelMaskState(pCmd, pState);
    }
    void BindColorState(NvnCommandBufferObject* pCmd, const NvnColorStateObject* pState) override { nvn::CommandBufferBindColorState(pCmd, pState); }
    void SetBlendColor(NvnCommandBufferObject* pCmd, const f32 rgba[4]) override { nvn::CommandBufferSetBlendColor(pCmd, rgba); }
    void BindDepthStencilState(NvnCommandBufferObject* pCmd, const NvnDepthStencilStateObject* pState) override {
        nvn::CommandBufferBindDepthStencilState(pCmd, pState);
    }
    void SetStencilValueMask(NvnCommandBufferObject* pCmd, u32 faces, u32 mask) override {
        nvn::CommandBufferSetStencilValueMask(pCmd, faces, mask);
    }
    void SetStencilMask(NvnCommandBufferObject* pCmd, u32 faces, u32 mask) override { nvn::CommandBufferSetStencilMask(pCmd, faces, mask); }
    void SetStencilRef(NvnCommandBufferObject* pCmd, u32 faces, u32 ref) override {
        nvn::CommandBufferSetStencilRef(pCmd, faces, static_cast<s32>(ref));
    }
    void SetDepthBounds(NvnCommandBufferObject* pCmd, bool enable, f32 nearValue, f32 farValue) override {
        nvn::CommandBufferSetDepthBounds(pCmd, enable, nearValue, farValue);
    }
    void BindPolygonState(NvnCommandBufferObject* pCmd, const NvnPolygonStateObject* pState) override { nvn::CommandBufferBindPolygonState(pCmd, pState); }
    void SetPolygonOffsetClamp(NvnCommandBufferObject* pCmd, f32 factor, f32 units, f32 clamp) override {
        nvn::CommandBufferSetPolygonOffsetClamp(pCmd, factor, units, clamp);
    }
    void BindMultisampleState(NvnCommandBufferObject* pCmd, const NvnMultisampleStateObject* pState) override {
        nvn::CommandBufferBindMultisampleState(pCmd, pState);
    }
    void SetSampleMask(NvnCommandBufferObject* pCmd, u32 mask) override { nvn::CommandBufferSetSampleMask(pCmd, mask); }
    void SetDepthClamp(NvnCommandBufferObject* pCmd, bool enable) override { nvn::CommandBufferSetDepthClamp(pCmd, enable); }
    void SetRasterizerDiscard(NvnCommandBufferObject* pCmd, bool enable) override {
        nvn::CommandBufferSetRasterizerDiscard(pCmd, enable);
    }
    void SetConservativeRasterEnable(NvnCommandBufferObject* pCmd, bool enable) override {
        nvn::CommandBufferSetConservativeRasterEnable(pCmd, enable);
    }

    void BindProgram(NvnCommandBufferObject* pCmd, const NvnProgramObject* pProgram, u32 stages) override {
        nvn::CommandBufferBindProgram(pCmd, pProgram, stages);
    }
    void BindVertexAttribState(NvnCommandBufferObject* pCmd, s32 count, const NvnVertexAttribStateObject* pAttribs) override {
        nvn::CommandBufferBindVertexAttribState(pCmd, count, pAttribs);
    }
    void BindVertexStreamState(NvnCommandBufferObject* pCmd, s32 count, const NvnVertexStreamStateObject* pStreams) override {
        nvn::CommandBufferBindVertexStreamState(pCmd, count, pStreams);
    }
    void BindVertexBuffer(NvnCommandBufferObject* pCmd, s32 index, u64 address, usize size) override {
        nvn::CommandBufferBindVertexBuffer(pCmd, index, address, size);
    }
    void BindUniformBuffer(NvnCommandBufferObject* pCmd, u32 stage, s32 slot, u64 address, usize size) override {
        nvn::CommandBufferBindUniformBuffer(pCmd, stage, slot, address, size);
    }
    void BindStorageBuffer(NvnCommandBufferObject* pCmd, u32 stage, s32 slot, u64 address, usize size) override {
        nvn::CommandBufferBindStorageBuffer(pCmd, stage, slot, address, size);
    }

    /// The engine's device object begins with NVN's
    u64 GetTextureHandle(const Device* pDevice, u32 texture, u32 sampler) override {
        return nvn::DeviceGetTextureHandle(GetNvnDevice(pDevice), static_cast<s32>(texture),
                                            static_cast<s32>(sampler));
    }
    void BindTexture(NvnCommandBufferObject* pCmd, u32 stage, s32 slot, u64 handle) override {
        nvn::CommandBufferBindTexture(pCmd, stage, slot, handle);
    }

    void DrawArraysInstanced(NvnCommandBufferObject* pCmd, u32 primitive, s32 first, s32 count, s32 instances, s32 baseInstance) override {
        nvn::CommandBufferDrawArraysInstanced(pCmd, primitive, first, count, baseInstance, instances);
    }
    void DrawElementsInstanced(NvnCommandBufferObject* pCmd, u32 primitive, u32 indexType, u64 address, s32 count, s32 baseVertex, s32 instances, s32 baseInstance) override {
        nvn::CommandBufferDrawElementsInstanced(pCmd, primitive, indexType, count, address, baseVertex, baseInstance,
                                                 instances);
    }
    void DrawElements(NvnCommandBufferObject* pCmd, u32 primitive, u32 indexType, u64 address, s32 count) override {
        nvn::CommandBufferDrawElements(pCmd, primitive, indexType, count, address);
    }

    void CallCommands(NvnCommandBufferObject* pCmd, const u64* pList) override {
        if (pList) nvn::CommandBufferCallCommands(pCmd, 1, pList);
    }
    void CallCommandLists(NvnCommandBufferObject* pCmd, s32 count, const u64* pHandles) override {
        nvn::CommandBufferCallCommands(pCmd, count, pHandles);
    }
    void DrawMeshTasks(NvnCommandBufferObject* pCmd, u32 first, u32 count) override {
        nvn::CommandBufferDrawMeshTasks(pCmd, first, count);
    }
    void ResetCounter(NvnCommandBufferObject* pCmd) override { nvn::CommandBufferResetCounter(pCmd, 1); }
    void ResetCounter(NvnCommandBufferObject* pCmd, u32 type) override { nvn::CommandBufferResetCounter(pCmd, type); }
    void SetPointSize(NvnCommandBufferObject* pCmd, f32 size) override { nvn::CommandBufferSetPointSize(pCmd, size); }
    void SetLineWidth(NvnCommandBufferObject* pCmd, f32 width) override { nvn::CommandBufferSetLineWidth(pCmd, width); }
    void ReportCounter(NvnCommandBufferObject* pCmd, u64 address) override { nvn::CommandBufferReportCounter(pCmd, 1, address); }
    void ReportCounter(NvnCommandBufferObject* pCmd, u32 type, u64 address) override {
        nvn::CommandBufferReportCounter(pCmd, type, address);
    }
    void SetRenderEnable(NvnCommandBufferObject* pCmd, bool enable) override {
        nvn::CommandBufferSetRenderEnable(pCmd, enable ? 1u : 0u);
    }
    void SetRenderEnableConditional(NvnCommandBufferObject* pCmd, u32 mode, u64 address) override {
        nvn::CommandBufferSetRenderEnableConditional(pCmd, mode, address);
    }
    void SetGeometryMode(NvnCommandBufferObject* pCmd, u8 mode) override {
        nvn::CommandBufferSetGeometryProcessingMode(pCmd, mode);
    }
    void DispatchCompute(NvnCommandBufferObject* pCmd, s32 x, s32 y, s32 z) override {
        nvn::CommandBufferDispatchCompute(pCmd, x, y, z);
    }
    void Barrier(NvnCommandBufferObject* pCmd, u32 bits) override { nvn::CommandBufferBarrier(pCmd, bits); }
    void DispatchComputeIndirect(NvnCommandBufferObject* pCmd, u64 indirectAddress) override {
        nvn::CommandBufferDispatchComputeIndirect(pCmd, indirectAddress);
    }
    void DrawMeshTasksIndirect(NvnCommandBufferObject* pCmd, u64 indirectAddress) override {
        nvn::CommandBufferDrawMeshTasksIndirect(pCmd, indirectAddress);
    }
    void SetTiledCacheAction(NvnCommandBufferObject* pCmd, u32 action) override {
        nvn::CommandBufferSetTiledCacheAction(pCmd, action);
    }
    void SetPrimitiveRestart(NvnCommandBufferObject* pCmd, bool enable, u32 index) override {
        nvn::CommandBufferSetPrimitiveRestart(pCmd, enable ? 1u : 0u, index);
    }
    void SetTiledCacheTileSize(NvnCommandBufferObject* pCmd, u32 width, u32 height) override {
        nvn::CommandBufferSetTiledCacheTileSize(pCmd, width, height);
    }

    // Pass & target scoping
    void BeginRendering(NvnCommandBufferObject* pCmd, const RenderingInfo& info) override {
        const NvnTextureObject* colorTextures[RenderingInfo::MaxColorAttachments] = {};
        const NvnTextureViewObject* colorViews[RenderingInfo::MaxColorAttachments] = {};
        for (s32 i = 0; i < info.colorAttachmentCount; ++i) {
            colorTextures[i] = info.colorAttachments[i].pTexture;
            colorViews[i] = info.colorAttachments[i].pView;
        }
        nvn::CommandBufferSetRenderTargets(pCmd, info.colorAttachmentCount, colorTextures, colorViews,
                                            info.depthAttachment.pTexture, info.depthAttachment.pView);
        if (info.renderAreaWidth > 0 && info.renderAreaHeight > 0) {
            nvn::CommandBufferSetScissor(pCmd, info.renderAreaX, info.renderAreaY,
                                          static_cast<u32>(info.renderAreaWidth),
                                          static_cast<u32>(info.renderAreaHeight));
            nvn::CommandBufferSetViewport(pCmd, info.renderAreaX, info.renderAreaY,
                                           static_cast<u32>(info.renderAreaWidth),
                                           static_cast<u32>(info.renderAreaHeight));
        }
        for (s32 i = 0; i < info.colorAttachmentCount; ++i) {
            if (info.colorAttachments[i].pTexture && info.colorAttachments[i].loadOp == LoadOp_Clear) {
                nvn::CommandBufferClearColor(pCmd, i, info.colorAttachments[i].clearColor, ClearColorMask_Rgba);
            }
        }
        if (info.depthAttachment.pTexture) {
            const bool clearDepth = info.depthAttachment.depthLoadOp == LoadOp_Clear;
            const bool clearStencil = info.depthAttachment.stencilLoadOp == LoadOp_Clear;
            if (clearDepth || clearStencil) {
                nvn::CommandBufferClearDepthStencil(pCmd, info.depthAttachment.clearDepth, clearDepth ? 1u : 0u,
                                                     static_cast<s32>(info.depthAttachment.clearStencil),
                                                     clearStencil ? 0xff : 0);
            }
        }
    }
    void EndRendering(NvnCommandBufferObject*) override {}
    void SetRenderTargets(NvnCommandBufferObject* pCmd, s32 count, const NvnTextureObject* const* ppTextures, const NvnTextureViewObject* const* ppViews, const NvnTextureObject* pDepthTexture, const NvnTextureViewObject* pDepthView) override {
        nvn::CommandBufferSetRenderTargets(pCmd, count, ppTextures, ppViews, pDepthTexture, pDepthView);
    }
    void BeginSecondary(NvnCommandBufferObject* pCmd, const SecondaryInheritanceInfo& info) override {
        nvn::CommandBufferSetRecordingMode(pCmd, info.recordingMode);
    }
    void EndSecondary(NvnCommandBufferObject*) override {}
    void SetRecordingMode(NvnCommandBufferObject* pCmd, u32 mode) override { nvn::CommandBufferSetRecordingMode(pCmd, mode); }
    void SetComputeOverlapMode(NvnCommandBufferObject* pCmd, u32 mode) override {
        nvn::CommandBufferSetComputeOverlapMode(pCmd, mode);
    }

    // Viewports, scissors, depth range
    void SetViewport(NvnCommandBufferObject* pCmd, s32 x, s32 y, s32 width, s32 height) override {
        nvn::CommandBufferSetViewport(pCmd, x, y, static_cast<u32>(width), static_cast<u32>(height));
    }
    void SetViewports(NvnCommandBufferObject* pCmd, s32 first, s32 count, const f32* pRects) override {
        nvn::CommandBufferSetViewports(pCmd, first, count, pRects);
    }
    void SetDepthRange(NvnCommandBufferObject* pCmd, f32 nearValue, f32 farValue) override {
        nvn::CommandBufferSetDepthRange(pCmd, nearValue, farValue);
    }
    void SetDepthRanges(NvnCommandBufferObject* pCmd, s32 first, s32 count, const f32* pRanges) override {
        nvn::CommandBufferSetDepthRanges(pCmd, first, count, pRanges);
    }
    void SetScissor(NvnCommandBufferObject* pCmd, s32 x, s32 y, s32 width, s32 height) override {
        nvn::CommandBufferSetScissor(pCmd, x, y, static_cast<u32>(width), static_cast<u32>(height));
    }
    void SetScissors(NvnCommandBufferObject* pCmd, s32 first, s32 count, const s32* pRects) override {
        nvn::CommandBufferSetScissors(pCmd, first, count, pRects);
    }

    // Additional draws
    void DrawArrays(NvnCommandBufferObject* pCmd, u32 nvnPrimitive, s32 first, s32 count) override {
        nvn::CommandBufferDrawArrays(pCmd, nvnPrimitive, first, count);
    }
    void DrawElementsIndirect(NvnCommandBufferObject* pCmd, u32 nvnPrimitive, u32 nvnIndexType, u64 indexAddress, u64 indirectAddress) override {
        nvn::CommandBufferDrawElementsIndirect(pCmd, nvnPrimitive, nvnIndexType, indexAddress, indirectAddress);
    }

    // Copies and clears
    void CopyTextureToTexture(NvnCommandBufferObject* pCmd, const NvnTextureObject* pFrom, const NvnTextureViewObject* pFromView, const CopyRegion* pFromRegion, const NvnTextureObject* pTo, const NvnTextureViewObject* pToView, const CopyRegion* pToRegion, u32 flags) override {
        nvn::CommandBufferCopyTextureToTexture(pCmd, pFrom, pFromView, pFromRegion, pTo, pToView, pToRegion, flags);
    }
    void CopyTextureToBuffer(NvnCommandBufferObject* pCmd, const NvnTextureObject* pFrom, const NvnTextureViewObject* pFromView, const CopyRegion* pFromRegion, u64 toAddress, u32 flags) override {
        nvn::CommandBufferCopyTextureToBuffer(pCmd, pFrom, pFromView, pFromRegion, toAddress, flags);
    }
    void CopyBufferToTexture(NvnCommandBufferObject* pCmd, u64 fromAddress, const NvnTextureObject* pTo, const NvnTextureViewObject* pToView, const CopyRegion* pToRegion, u32 flags) override {
        nvn::CommandBufferCopyBufferToTexture(pCmd, fromAddress, pTo, pToView, pToRegion, flags);
    }
    void ClearColor(NvnCommandBufferObject* pCmd, s32 index, const f32* pColor, u32 mask) override {
        nvn::CommandBufferClearColor(pCmd, index, pColor, mask);
    }
    void ClearDepthStencil(NvnCommandBufferObject* pCmd, f32 depth, u32 depthMask, s32 stencil, u32 stencilMask) override {
        nvn::CommandBufferClearDepthStencil(pCmd, depth, depthMask, stencil, static_cast<s32>(stencilMask));
    }
    void ClearTexture(NvnCommandBufferObject* pCmd, const NvnTextureObject* pTexture, const NvnTextureViewObject* pView, const CopyRegion* pRegion, const f32* pColor, u32 mask) override {
        nvn::CommandBufferClearTexture(pCmd, pTexture, pView, pRegion, pColor, mask);
    }
    void ClearBuffer(NvnCommandBufferObject* pCmd, u64 address, u64 size, u32 value) override {
        nvn::CommandBufferClearBuffer(pCmd, address, size, value);
    }
    void UpdateUniformBuffer(NvnCommandBufferObject* pCmd, u64 address, u64 size, s64 offset, u64 dataSize, const void* pData) override {
        nvn::CommandBufferUpdateUniformBuffer(pCmd, address, size, offset, dataSize, pData);
    }

    // Push constants, deferred/batch/image binds, shading rate
    void PushComputeConstants(NvnCommandBufferObject* pCmd, u32 unk, s32 offset, u32 size, const void* pData) override {
        nvn::CommandBufferPushComputeConstants(pCmd, unk, offset, size, pData);
    }
    void BindTextures(NvnCommandBufferObject* pCmd, u32 nvnStage, s32 first, s32 count, const u64* pHandles) override {
        nvn::CommandBufferBindTextures(pCmd, nvnStage, first, count, pHandles);
    }
    void BindTexturesDeferred(NvnCommandBufferObject* pCmd, u32 nvnStage, s32 first, s32 count, const u64* pHandles) override {
        nvn::CommandBufferBindTexturesDeferred(pCmd, nvnStage, first, count, pHandles);
    }
    void BindStorageBuffers(NvnCommandBufferObject* pCmd, u32 nvnStage, s32 first, s32 count, const BufferRange* pRanges) override {
        nvn::CommandBufferBindStorageBuffers(pCmd, nvnStage, first, count, pRanges);
    }
    u64 GetImageHandle(const Device* pDevice, s32 textureId) override {
        return nvn::DeviceGetImageHandle(GetNvnDevice(pDevice), textureId);
    }
    void BindImage(NvnCommandBufferObject* pCmd, u32 nvnStage, s32 slot, u64 handle) override {
        nvn::CommandBufferBindImage(pCmd, nvnStage, slot, handle);
    }
    void BindImages(NvnCommandBufferObject* pCmd, u32 nvnStage, s32 first, s32 count, const u64* pHandles) override {
        nvn::CommandBufferBindImages(pCmd, nvnStage, first, count, pHandles);
    }
    void BindShadingRateImage(NvnCommandBufferObject* pCmd, const NvnTextureObject* pTexture, u32 level) override {
        nvn::CommandBufferBindShadingRateImage(pCmd, pTexture, level);
    }
    void SetShadingRatePaletteMode(NvnCommandBufferObject* pCmd, u32 mode) override {
        nvn::CommandBufferSetShadingRatePaletteMode(pCmd, mode);
    }
    void ShadingRateImagePalette(NvnCommandBufferObject* pCmd, u32 viewport, u32 count, const void* pRates) override {
        nvn::CommandBufferShadingRateImagePalette(pCmd, viewport, count, pRates);
    }
    void SetConservativeRasterMode(NvnCommandBufferObject* pCmd, u32 mode, u32 bits) override {
        nvn::CommandBufferSetConservativeRasterMode(pCmd, mode, bits);
    }

    // Events & counters
    void SignalEvent(NvnCommandBufferObject* pCmd, NvnEventObject* pEvent, u32 mode, u32 stages, u32 flags, u32 value) override {
        nvn::CommandBufferSignalEvent(pCmd, pEvent, mode, stages, flags, value);
    }
    void WaitEvent(NvnCommandBufferObject* pCmd, NvnEventObject* pEvent, u32 mode, u32 value) override {
        nvn::CommandBufferWaitEvent(pCmd, pEvent, mode, value);
    }
    void ReportValue(NvnCommandBufferObject* pCmd, u32 value, u64 address) override {
        nvn::CommandBufferReportValue(pCmd, value, address);
    }

    // CommandBuffer lifecycle & memory
    bool InitializeNative(NvnCommandBufferObject* pCmd, NvnDeviceObject* pNvnDevice) override {
        return nvn::CommandBufferInitialize(pCmd, pNvnDevice) != 0;
    }
    void FinalizeNative(NvnCommandBufferObject* pCmd) override { nvn::CommandBufferFinalize(pCmd); }
    void AddControlMemory(NvnCommandBufferObject* pCmd, void* pMemory, u64 size) override {
        nvn::CommandBufferAddControlMemory(pCmd, pMemory, size);
    }
    void AddCommandMemory(NvnCommandBufferObject* pCmd, NvnMemoryPoolObject* pPool, u64 offset, u64 size) override {
        nvn::CommandBufferAddCommandMemory(pCmd, pPool, offset, size);
    }
    void BeginRecording(NvnCommandBufferObject* pCmd) override { nvn::CommandBufferBeginRecording(pCmd); }
    u64 EndRecording(NvnCommandBufferObject* pCmd) override { return nvn::CommandBufferEndRecording(pCmd); }
    u64 GetControlMemoryUsed(NvnCommandBufferObject* pCmd) override { return nvn::CommandBufferGetControlMemoryUsed(pCmd); }
    u64 GetCommandMemoryUsed(NvnCommandBufferObject* pCmd) override { return nvn::CommandBufferGetCommandMemoryUsed(pCmd); }
    void SetMemoryCallback(NvnCommandBufferObject* pCmd, const void* pCallback) override {
        nvn::CommandBufferSetMemoryCallback(pCmd, pCallback);
    }
    void SetMemoryCallbackData(NvnCommandBufferObject* pCmd, void* pData) override {
        nvn::CommandBufferSetMemoryCallbackData(pCmd, pData);
    }
    void SetCommandMemoryCallbackEnabled(NvnCommandBufferObject* pCmd, bool enable) override {
        nvn::CommandBufferSetCommandMemoryCallbackEnabled(pCmd, enable ? 1u : 0u);
    }
    void SetTexturePool(NvnCommandBufferObject* pCmd, const NvnTexturePoolObject* pPool) override { nvn::CommandBufferSetTexturePool(pCmd, pPool); }
    void SetSamplerPool(NvnCommandBufferObject* pCmd, const NvnSamplerPoolObject* pPool) override { nvn::CommandBufferSetSamplerPool(pCmd, pPool); }
    void SetShaderScratchMemory(NvnCommandBufferObject* pCmd, NvnMemoryPoolObject* pPool, s64 offset, u64 size) override {
        nvn::CommandBufferSetShaderScratchMemory(pCmd, pPool, offset, size);
    }
    void SetComputeWorkloadPriority(NvnCommandBufferObject* pCmd, u32 priority) override {
        nvn::CommandBufferSetComputeWorkloadPriority(pCmd, priority);
    }

    void BindBlendDesc(NvnCommandBufferObject* pCmd, const BlendDesc& desc) override {
        NvnBlendStateObject blend = {};
        NvnColorStateObject color = {};
        nvn::BlendStateSetDefaults(&blend);
        nvn::ColorStateSetDefaults(&color);
        for (s32 t = 0; t < BlendDesc::MaxTargets; ++t) {
            if (((desc.blendEnableMask >> t) & 1u) == 0) continue;
            const BlendTargetDesc& target = desc.targets[t];
            nvn::ColorStateSetBlendEnable(&color, t, 1);
            nvn::BlendStateSetBlendTarget(&blend, t);
            nvn::BlendStateSetBlendFunc(&blend, target.srcColor, target.dstColor, target.srcAlpha, target.dstAlpha);
            nvn::BlendStateSetBlendEquation(&blend, target.colorEquation, target.alphaEquation);
            nvn::CommandBufferBindBlendState(pCmd, &blend);
        }
        nvn::ColorStateSetLogicOp(&color, desc.logicOp);
        nvn::CommandBufferBindColorState(pCmd, &color);
    }
    void BindChannelMasks(NvnCommandBufferObject* pCmd, u32 colorMask) override {
        NvnChannelMaskStateObject channels = {};
        for (s32 t = 0; t < BlendDesc::MaxTargets; ++t) {
            const u32 mask = colorMask >> (4 * t);
            nvn::ChannelMaskStateSetChannelMask(&channels, t, mask & 1u, (mask >> 1) & 1u, (mask >> 2) & 1u,
                                                 (mask >> 3) & 1u);
        }
        nvn::CommandBufferBindChannelMaskState(pCmd, &channels);
    }
    void BindDepthStencilDesc(NvnCommandBufferObject* pCmd, const DepthStencilDesc& desc) override {
        NvnDepthStencilStateObject depthStencil = {};
        nvn::DepthStencilStateSetDepthTestEnable(&depthStencil, desc.depthTest);
        nvn::DepthStencilStateSetDepthWriteEnable(&depthStencil, desc.depthWrite);
        nvn::DepthStencilStateSetDepthFunc(&depthStencil, desc.depthFunc);
        nvn::DepthStencilStateSetStencilTestEnable(&depthStencil, desc.stencilTest);
        nvn::DepthStencilStateSetStencilFunc(&depthStencil, 3u, desc.stencilFunc);
        nvn::DepthStencilStateSetStencilOp(&depthStencil, 3u, desc.stencilFail, desc.stencilDepthFail,
                                            desc.stencilDepthPass);
        nvn::CommandBufferBindDepthStencilState(pCmd, &depthStencil);
    }
    void BindPolygonDesc(NvnCommandBufferObject* pCmd, const PolygonDesc& desc) override {
        NvnPolygonStateObject polygon = {};
        nvn::PolygonStateSetCullFace(&polygon, desc.cullMode);
        nvn::PolygonStateSetFrontFace(&polygon, desc.frontFace);
        nvn::PolygonStateSetPolygonMode(&polygon, desc.polygonMode);
        nvn::PolygonStateSetPolygonOffsetEnables(&polygon, desc.offsetEnables);
        nvn::CommandBufferBindPolygonState(pCmd, &polygon);
    }
};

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

    void QueueSubmitCommands(NvnQueueObject* pQueue, s32 count, const u64* pHandles) override {
        nvn::QueueSubmitCommands(pQueue, count, pHandles);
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

NvnBackend g_NvnBackend;
CommandBufferBackend* g_pCommandBackend = &g_NvnBackend;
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

NvnCommandBuffer::NvnCommandBuffer(NvnCommandBufferObject* pNativeCommandBuffer, Device* pDevice) {
    SetDevice(pDevice);
    SetNativeCommandBuffer(pNativeCommandBuffer);
    SetBackend(&g_NvnBackend);
}

}  // namespace nn::gfx
