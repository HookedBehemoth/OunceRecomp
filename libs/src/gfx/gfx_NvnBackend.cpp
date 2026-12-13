#include "nn/gfx/gfx_NvnBackend.h"

#include "nn/gfx/gfx_Buffer.h"
#include "nvn/nvn_Enum.h"
#include "nvn/nvn_Procs.h"

namespace nn::gfx {
namespace {


struct NvnBuilder {
    alignas(8) u8 data[0x100] = {};
};

class NvnBackend final : public CommandBufferBackend {
public:
    void BindBlendState(void* pCmd, const BlendTargetState* pState) override {
        nvn::CommandBufferBindBlendState(pCmd, pState);
    }
    void BindChannelMaskState(void* pCmd, const void* pState) override {
        nvn::CommandBufferBindChannelMaskState(pCmd, pState);
    }
    void BindColorState(void* pCmd, const void* pState) override { nvn::CommandBufferBindColorState(pCmd, pState); }
    void SetBlendColor(void* pCmd, const f32 rgba[4]) override { nvn::CommandBufferSetBlendColor(pCmd, rgba); }
    void BindDepthStencilState(void* pCmd, const void* pState) override {
        nvn::CommandBufferBindDepthStencilState(pCmd, pState);
    }
    void SetStencilValueMask(void* pCmd, u32 faces, u32 mask) override {
        nvn::CommandBufferSetStencilValueMask(pCmd, faces, mask);
    }
    void SetStencilMask(void* pCmd, u32 faces, u32 mask) override { nvn::CommandBufferSetStencilMask(pCmd, faces, mask); }
    void SetStencilRef(void* pCmd, u32 faces, u32 ref) override {
        nvn::CommandBufferSetStencilRef(pCmd, faces, static_cast<s32>(ref));
    }
    void SetDepthBounds(void* pCmd, bool enable, f32 nearValue, f32 farValue) override {
        nvn::CommandBufferSetDepthBounds(pCmd, enable, nearValue, farValue);
    }
    void BindPolygonState(void* pCmd, const void* pState) override { nvn::CommandBufferBindPolygonState(pCmd, pState); }
    void SetPolygonOffsetClamp(void* pCmd, f32 factor, f32 units, f32 clamp) override {
        nvn::CommandBufferSetPolygonOffsetClamp(pCmd, factor, units, clamp);
    }
    void BindMultisampleState(void* pCmd, const void* pState) override {
        nvn::CommandBufferBindMultisampleState(pCmd, pState);
    }
    void SetSampleMask(void* pCmd, u32 mask) override { nvn::CommandBufferSetSampleMask(pCmd, mask); }
    void SetDepthClamp(void* pCmd, bool enable) override { nvn::CommandBufferSetDepthClamp(pCmd, enable); }
    void SetRasterizerDiscard(void* pCmd, bool enable) override {
        nvn::CommandBufferSetRasterizerDiscard(pCmd, enable);
    }
    void SetConservativeRasterEnable(void* pCmd, bool enable) override {
        nvn::CommandBufferSetConservativeRasterEnable(pCmd, enable);
    }

    void BindProgram(void* pCmd, const void* pProgram, u32 stages) override {
        nvn::CommandBufferBindProgram(pCmd, pProgram, stages);
    }
    void BindVertexAttribState(void* pCmd, s32 count, const void* pAttribs) override {
        nvn::CommandBufferBindVertexAttribState(pCmd, count, pAttribs);
    }
    void BindVertexStreamState(void* pCmd, s32 count, const void* pStreams) override {
        nvn::CommandBufferBindVertexStreamState(pCmd, count, pStreams);
    }
    void BindVertexBuffer(void* pCmd, s32 index, u64 address, usize size) override {
        nvn::CommandBufferBindVertexBuffer(pCmd, index, address, size);
    }
    void BindUniformBuffer(void* pCmd, u32 stage, s32 slot, u64 address, usize size) override {
        nvn::CommandBufferBindUniformBuffer(pCmd, stage, slot, address, size);
    }
    void BindStorageBuffer(void* pCmd, u32 stage, s32 slot, u64 address, usize size) override {
        nvn::CommandBufferBindStorageBuffer(pCmd, stage, slot, address, size);
    }

    /// The engine's device object begins with NVN's
    u64 GetTextureHandle(void* pDevice, u32 texture, u32 sampler) override {
        return nvn::DeviceGetTextureHandle(GetNvnDevice(pDevice), static_cast<s32>(texture),
                                            static_cast<s32>(sampler));
    }
    void BindTexture(void* pCmd, u32 stage, s32 slot, u64 handle) override {
        nvn::CommandBufferBindTexture(pCmd, stage, slot, handle);
    }

    void DrawArraysInstanced(void* pCmd, u32 primitive, s32 first, s32 count, s32 instances,
                             s32 baseInstance) override {
        nvn::CommandBufferDrawArraysInstanced(pCmd, primitive, first, count, baseInstance, instances);
    }
    void DrawElementsInstanced(void* pCmd, u32 primitive, u32 indexType, u64 address, s32 count, s32 baseVertex,
                               s32 instances, s32 baseInstance) override {
        nvn::CommandBufferDrawElementsInstanced(pCmd, primitive, indexType, count, address, baseVertex, baseInstance,
                                                 instances);
    }
    void DrawElements(void* pCmd, u32 primitive, u32 indexType, u64 address, s32 count) override {
        nvn::CommandBufferDrawElements(pCmd, primitive, indexType, count, address);
    }

    void CallCommands(void* pCmd, const u64* pList) override {
        if (pList) nvn::CommandBufferCallCommands(pCmd, 1, pList);
    }
    void CallCommandLists(void* pCmd, s32 count, const u64* pHandles) override {
        nvn::CommandBufferCallCommands(pCmd, count, pHandles);
    }
    void DrawMeshTasks(void* pCmd, u32 first, u32 count) override {
        nvn::CommandBufferDrawMeshTasks(pCmd, first, count);
    }
    void ResetCounter(void* pCmd) override { nvn::CommandBufferResetCounter(pCmd, 1); }
    void ResetCounter(void* pCmd, u32 type) override { nvn::CommandBufferResetCounter(pCmd, type); }
    void SetPointSize(void* pCmd, f32 size) override { nvn::CommandBufferSetPointSize(pCmd, size); }
    void SetLineWidth(void* pCmd, f32 width) override { nvn::CommandBufferSetLineWidth(pCmd, width); }
    void ReportCounter(void* pCmd, u64 address) override { nvn::CommandBufferReportCounter(pCmd, 1, address); }
    void ReportCounter(void* pCmd, u32 type, u64 address) override {
        nvn::CommandBufferReportCounter(pCmd, type, address);
    }
    void SetRenderEnable(void* pCmd, bool enable) override {
        nvn::CommandBufferSetRenderEnable(pCmd, enable ? 1u : 0u);
    }
    void SetRenderEnableConditional(void* pCmd, u32 mode, u64 address) override {
        nvn::CommandBufferSetRenderEnableConditional(pCmd, mode, address);
    }
    void SetGeometryMode(void* pCmd, u8 mode) override {
        nvn::CommandBufferSetGeometryProcessingMode(pCmd, mode);
    }
    void DispatchCompute(void* pCmd, s32 x, s32 y, s32 z) override {
        nvn::CommandBufferDispatchCompute(pCmd, x, y, z);
    }
    void Barrier(void* pCmd, u32 bits) override { nvn::CommandBufferBarrier(pCmd, bits); }
    void DispatchComputeIndirect(void* pCmd, u64 indirectAddress) override {
        nvn::CommandBufferDispatchComputeIndirect(pCmd, indirectAddress);
    }
    void DrawMeshTasksIndirect(void* pCmd, u64 indirectAddress) override {
        nvn::CommandBufferDrawMeshTasksIndirect(pCmd, indirectAddress);
    }
    void SetTiledCacheAction(void* pCmd, u32 action) override {
        nvn::CommandBufferSetTiledCacheAction(pCmd, action);
    }
    void SetPrimitiveRestart(void* pCmd, bool enable, u32 index) override {
        nvn::CommandBufferSetPrimitiveRestart(pCmd, enable ? 1u : 0u, index);
    }
    void SetTiledCacheTileSize(void* pCmd, u32 width, u32 height) override {
        nvn::CommandBufferSetTiledCacheTileSize(pCmd, width, height);
    }

    // Pass & target scoping
    void BeginRendering(void* pCmd, const RenderingInfo& info) override {
        const void* colorTextures[RenderingInfo::MaxColorAttachments] = {};
        const void* colorViews[RenderingInfo::MaxColorAttachments] = {};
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
    void EndRendering(void*) override {}
    void SetRenderTargets(void* pCmd, s32 count, const void* const* ppTextures, const void* const* ppViews,
                          const void* pDepthTexture, const void* pDepthView) override {
        nvn::CommandBufferSetRenderTargets(pCmd, count, ppTextures, ppViews, pDepthTexture, pDepthView);
    }
    void BeginSecondary(void* pCmd, const SecondaryInheritanceInfo& info) override {
        nvn::CommandBufferSetRecordingMode(pCmd, info.recordingMode);
    }
    void EndSecondary(void*) override {}
    void SetRecordingMode(void* pCmd, u32 mode) override { nvn::CommandBufferSetRecordingMode(pCmd, mode); }
    void SetComputeOverlapMode(void* pCmd, u32 mode) override {
        nvn::CommandBufferSetComputeOverlapMode(pCmd, mode);
    }

    // Viewports, scissors, depth range
    void SetViewport(void* pCmd, s32 x, s32 y, s32 width, s32 height) override {
        nvn::CommandBufferSetViewport(pCmd, x, y, static_cast<u32>(width), static_cast<u32>(height));
    }
    void SetViewports(void* pCmd, s32 first, s32 count, const f32* pRects) override {
        nvn::CommandBufferSetViewports(pCmd, first, count, pRects);
    }
    void SetDepthRange(void* pCmd, f32 nearValue, f32 farValue) override {
        nvn::CommandBufferSetDepthRange(pCmd, nearValue, farValue);
    }
    void SetDepthRanges(void* pCmd, s32 first, s32 count, const f32* pRanges) override {
        nvn::CommandBufferSetDepthRanges(pCmd, first, count, pRanges);
    }
    void SetScissor(void* pCmd, s32 x, s32 y, s32 width, s32 height) override {
        nvn::CommandBufferSetScissor(pCmd, x, y, static_cast<u32>(width), static_cast<u32>(height));
    }
    void SetScissors(void* pCmd, s32 first, s32 count, const s32* pRects) override {
        nvn::CommandBufferSetScissors(pCmd, first, count, pRects);
    }

    // Additional draws
    void DrawArrays(void* pCmd, u32 nvnPrimitive, s32 first, s32 count) override {
        nvn::CommandBufferDrawArrays(pCmd, nvnPrimitive, first, count);
    }
    void DrawElementsIndirect(void* pCmd, u32 nvnPrimitive, u32 nvnIndexType, u64 indexAddress,
                              u64 indirectAddress) override {
        nvn::CommandBufferDrawElementsIndirect(pCmd, nvnPrimitive, nvnIndexType, indexAddress, indirectAddress);
    }

    // Copies and clears
    void CopyTextureToTexture(void* pCmd, const void* pFrom, const void* pFromView, const CopyRegion* pFromRegion,
                              const void* pTo, const void* pToView, const CopyRegion* pToRegion, u32 flags) override {
        nvn::CommandBufferCopyTextureToTexture(pCmd, pFrom, pFromView, pFromRegion, pTo, pToView, pToRegion, flags);
    }
    void CopyTextureToBuffer(void* pCmd, const void* pFrom, const void* pFromView, const CopyRegion* pFromRegion,
                             u64 toAddress, u32 flags) override {
        nvn::CommandBufferCopyTextureToBuffer(pCmd, pFrom, pFromView, pFromRegion, toAddress, flags);
    }
    void CopyBufferToTexture(void* pCmd, u64 fromAddress, const void* pTo, const void* pToView, const CopyRegion* pToRegion,
                             u32 flags) override {
        nvn::CommandBufferCopyBufferToTexture(pCmd, fromAddress, pTo, pToView, pToRegion, flags);
    }
    void ClearColor(void* pCmd, s32 index, const f32* pColor, u32 mask) override {
        nvn::CommandBufferClearColor(pCmd, index, pColor, mask);
    }
    void ClearDepthStencil(void* pCmd, f32 depth, u32 depthMask, s32 stencil, u32 stencilMask) override {
        nvn::CommandBufferClearDepthStencil(pCmd, depth, depthMask, stencil, static_cast<s32>(stencilMask));
    }
    void ClearTexture(void* pCmd, const void* pTexture, const void* pView, const CopyRegion* pRegion,
                      const f32* pColor, u32 mask) override {
        nvn::CommandBufferClearTexture(pCmd, pTexture, pView, pRegion, pColor, mask);
    }
    void ClearBuffer(void* pCmd, u64 address, u64 size, u32 value) override {
        nvn::CommandBufferClearBuffer(pCmd, address, size, value);
    }
    void UpdateUniformBuffer(void* pCmd, u64 address, u64 size, s64 offset, u64 dataSize,
                             const void* pData) override {
        nvn::CommandBufferUpdateUniformBuffer(pCmd, address, size, offset, dataSize, pData);
    }

    // Push constants, deferred/batch/image binds, shading rate
    void PushComputeConstants(void* pCmd, u32 unk, s32 offset, u32 size, const void* pData) override {
        nvn::CommandBufferPushComputeConstants(pCmd, unk, offset, size, pData);
    }
    void BindTextures(void* pCmd, u32 nvnStage, s32 first, s32 count, const u64* pHandles) override {
        nvn::CommandBufferBindTextures(pCmd, nvnStage, first, count, pHandles);
    }
    void BindTexturesDeferred(void* pCmd, u32 nvnStage, s32 first, s32 count, const u64* pHandles) override {
        nvn::CommandBufferBindTexturesDeferred(pCmd, nvnStage, first, count, pHandles);
    }
    void BindStorageBuffers(void* pCmd, u32 nvnStage, s32 first, s32 count, const BufferRange* pRanges) override {
        nvn::CommandBufferBindStorageBuffers(pCmd, nvnStage, first, count, pRanges);
    }
    u64 GetImageHandle(void* pDevice, s32 textureId) override {
        return nvn::DeviceGetImageHandle(GetNvnDevice(pDevice), textureId);
    }
    void BindImage(void* pCmd, u32 nvnStage, s32 slot, u64 handle) override {
        nvn::CommandBufferBindImage(pCmd, nvnStage, slot, handle);
    }
    void BindImages(void* pCmd, u32 nvnStage, s32 first, s32 count, const u64* pHandles) override {
        nvn::CommandBufferBindImages(pCmd, nvnStage, first, count, pHandles);
    }
    void BindShadingRateImage(void* pCmd, const void* pTexture, u32 level) override {
        nvn::CommandBufferBindShadingRateImage(pCmd, pTexture, level);
    }
    void SetShadingRatePaletteMode(void* pCmd, u32 mode) override {
        nvn::CommandBufferSetShadingRatePaletteMode(pCmd, mode);
    }
    void ShadingRateImagePalette(void* pCmd, u32 viewport, u32 count, const void* pRates) override {
        nvn::CommandBufferShadingRateImagePalette(pCmd, viewport, count, pRates);
    }
    void SetConservativeRasterMode(void* pCmd, u32 mode, u32 bits) override {
        nvn::CommandBufferSetConservativeRasterMode(pCmd, mode, bits);
    }

    // Events & counters
    void SignalEvent(void* pCmd, void* pEvent, u32 mode, u32 stages, u32 flags, u32 value) override {
        nvn::CommandBufferSignalEvent(pCmd, pEvent, mode, stages, flags, value);
    }
    void WaitEvent(void* pCmd, void* pEvent, u32 mode, u32 value) override {
        nvn::CommandBufferWaitEvent(pCmd, pEvent, mode, value);
    }
    void ReportValue(void* pCmd, u32 value, u64 address) override {
        nvn::CommandBufferReportValue(pCmd, value, address);
    }

    // CommandBuffer lifecycle & memory
    bool InitializeNative(void* pCmd, void* pDevice) override {
        return nvn::CommandBufferInitialize(pCmd, pDevice) != 0;
    }
    void FinalizeNative(void* pCmd) override { nvn::CommandBufferFinalize(pCmd); }
    void AddControlMemory(void* pCmd, void* pMemory, u64 size) override {
        nvn::CommandBufferAddControlMemory(pCmd, pMemory, size);
    }
    void AddCommandMemory(void* pCmd, void* pPool, u64 offset, u64 size) override {
        nvn::CommandBufferAddCommandMemory(pCmd, pPool, offset, size);
    }
    void BeginRecording(void* pCmd) override { nvn::CommandBufferBeginRecording(pCmd); }
    u64 EndRecording(void* pCmd) override { return nvn::CommandBufferEndRecording(pCmd); }
    u64 GetControlMemoryUsed(void* pCmd) override { return nvn::CommandBufferGetControlMemoryUsed(pCmd); }
    u64 GetCommandMemoryUsed(void* pCmd) override { return nvn::CommandBufferGetCommandMemoryUsed(pCmd); }
    void SetMemoryCallback(void* pCmd, const void* pCallback) override {
        nvn::CommandBufferSetMemoryCallback(pCmd, pCallback);
    }
    void SetMemoryCallbackData(void* pCmd, void* pData) override {
        nvn::CommandBufferSetMemoryCallbackData(pCmd, pData);
    }
    void SetCommandMemoryCallbackEnabled(void* pCmd, bool enable) override {
        nvn::CommandBufferSetCommandMemoryCallbackEnabled(pCmd, enable ? 1u : 0u);
    }
    void SetTexturePool(void* pCmd, const void* pPool) override { nvn::CommandBufferSetTexturePool(pCmd, pPool); }
    void SetSamplerPool(void* pCmd, const void* pPool) override { nvn::CommandBufferSetSamplerPool(pCmd, pPool); }
    void SetShaderScratchMemory(void* pCmd, void* pPool, s64 offset, u64 size) override {
        nvn::CommandBufferSetShaderScratchMemory(pCmd, pPool, offset, size);
    }
    void SetComputeWorkloadPriority(void* pCmd, u32 priority) override {
        nvn::CommandBufferSetComputeWorkloadPriority(pCmd, priority);
    }

    void BindBlendDesc(void* pCmd, const BlendDesc& desc) override {
        u64 blend = 0;
        u32 color = 0;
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
    void BindChannelMasks(void* pCmd, u32 colorMask) override {
        u32 channels = 0;
        for (s32 t = 0; t < BlendDesc::MaxTargets; ++t) {
            const u32 mask = colorMask >> (4 * t);
            nvn::ChannelMaskStateSetChannelMask(&channels, t, mask & 1u, (mask >> 1) & 1u, (mask >> 2) & 1u,
                                                 (mask >> 3) & 1u);
        }
        nvn::CommandBufferBindChannelMaskState(pCmd, &channels);
    }
    void BindDepthStencilDesc(void* pCmd, const DepthStencilDesc& desc) override {
        u64 depthStencil = 0;
        nvn::DepthStencilStateSetDepthTestEnable(&depthStencil, desc.depthTest);
        nvn::DepthStencilStateSetDepthWriteEnable(&depthStencil, desc.depthWrite);
        nvn::DepthStencilStateSetDepthFunc(&depthStencil, desc.depthFunc);
        nvn::DepthStencilStateSetStencilTestEnable(&depthStencil, desc.stencilTest);
        nvn::DepthStencilStateSetStencilFunc(&depthStencil, 3u, desc.stencilFunc);
        nvn::DepthStencilStateSetStencilOp(&depthStencil, 3u, desc.stencilFail, desc.stencilDepthFail,
                                            desc.stencilDepthPass);
        nvn::CommandBufferBindDepthStencilState(pCmd, &depthStencil);
    }
    void BindPolygonDesc(void* pCmd, const PolygonDesc& desc) override {
        u32 polygon = 0;
        nvn::PolygonStateSetCullFace(&polygon, desc.cullMode);
        nvn::PolygonStateSetFrontFace(&polygon, desc.frontFace);
        nvn::PolygonStateSetPolygonMode(&polygon, desc.polygonMode);
        nvn::PolygonStateSetPolygonOffsetEnables(&polygon, desc.offsetEnables);
        nvn::CommandBufferBindPolygonState(pCmd, &polygon);
    }
};

class NvnResourceBackend final : public ResourceBackend {
public:
    void BlendStateSetDefaults(void* pState) override { nvn::BlendStateSetDefaults(pState); }
    void BlendStateSetBlendTarget(void* pState, s32 target) override { nvn::BlendStateSetBlendTarget(pState, target); }
    void BlendStateSetBlendFunc(void* pState, u32 srcColor, u32 dstColor, u32 srcAlpha, u32 dstAlpha) override { nvn::BlendStateSetBlendFunc(pState, srcColor, dstColor, srcAlpha, dstAlpha); }
    void BlendStateSetBlendEquation(void* pState, u32 color, u32 alpha) override { nvn::BlendStateSetBlendEquation(pState, color, alpha); }
    void ColorStateSetDefaults(void* pState) override { nvn::ColorStateSetDefaults(pState); }
    void ColorStateSetBlendEnable(void* pState, s32 target, u32 enable) override { nvn::ColorStateSetBlendEnable(pState, target, enable); }
    void ColorStateSetLogicOp(void* pState, u32 op) override { nvn::ColorStateSetLogicOp(pState, op); }
    void ChannelMaskStateSetDefaults(void* pState) override { nvn::ChannelMaskStateSetDefaults(pState); }
    void ChannelMaskStateSetChannelMask(void* pState, s32 target, u32 r, u32 g, u32 b, u32 a) override { nvn::ChannelMaskStateSetChannelMask(pState, target, r, g, b, a); }
    void DepthStencilStateSetDefaults(void* pState) override { nvn::DepthStencilStateSetDefaults(pState); }
    void DepthStencilStateSetDepthTestEnable(void* pState, u32 enable) override { nvn::DepthStencilStateSetDepthTestEnable(pState, enable); }
    void DepthStencilStateSetDepthWriteEnable(void* pState, u32 enable) override { nvn::DepthStencilStateSetDepthWriteEnable(pState, enable); }
    void DepthStencilStateSetDepthFunc(void* pState, u32 func) override { nvn::DepthStencilStateSetDepthFunc(pState, func); }
    void DepthStencilStateSetStencilTestEnable(void* pState, u32 enable) override { nvn::DepthStencilStateSetStencilTestEnable(pState, enable); }
    void DepthStencilStateSetStencilFunc(void* pState, u32 faces, u32 func) override { nvn::DepthStencilStateSetStencilFunc(pState, faces, func); }
    void DepthStencilStateSetStencilOp(void* pState, u32 faces, u32 fail, u32 depthFail, u32 depthPass) override { nvn::DepthStencilStateSetStencilOp(pState, faces, fail, depthFail, depthPass); }
    void PolygonStateSetDefaults(void* pState) override { nvn::PolygonStateSetDefaults(pState); }
    void PolygonStateSetCullFace(void* pState, u32 face) override { nvn::PolygonStateSetCullFace(pState, face); }
    void PolygonStateSetFrontFace(void* pState, u32 face) override { nvn::PolygonStateSetFrontFace(pState, face); }
    void PolygonStateSetPolygonMode(void* pState, u32 mode) override { nvn::PolygonStateSetPolygonMode(pState, mode); }
    void PolygonStateSetPolygonOffsetEnables(void* pState, u32 enables) override { nvn::PolygonStateSetPolygonOffsetEnables(pState, enables); }
    void MultisampleStateSetDefaults(void* pState) override { nvn::MultisampleStateSetDefaults(pState); }
    void MultisampleStateSetMultisampleEnable(void* pState, u32 enable) override { nvn::MultisampleStateSetMultisampleEnable(pState, enable); }
    void MultisampleStateSetSamples(void* pState, s32 samples) override { nvn::MultisampleStateSetSamples(pState, samples); }
    void MultisampleStateSetAlphaToCoverageEnable(void* pState, u32 enable) override { nvn::MultisampleStateSetAlphaToCoverageEnable(pState, enable); }
    void VertexStreamStateSetDefaults(void* pState) override { nvn::VertexStreamStateSetDefaults(pState); }
    void VertexStreamStateSetStride(void* pState, s64 stride) override { nvn::VertexStreamStateSetStride(pState, stride); }
    void VertexStreamStateSetDivisor(void* pState, s32 divisor) override { nvn::VertexStreamStateSetDivisor(pState, divisor); }
    void VertexAttribStateSetDefaults(void* pState) override { nvn::VertexAttribStateSetDefaults(pState); }
    void VertexAttribStateSetFormat(void* pState, u32 format, s64 offset) override { nvn::VertexAttribStateSetFormat(pState, format, offset); }
    void VertexAttribStateSetStreamIndex(void* pState, s32 index) override { nvn::VertexAttribStateSetStreamIndex(pState, index); }

    u32 GetDeviceInteger(const void* pDevice, u32 info) override {
        s32 value = 0;
        nvn::DeviceGetInteger(GetNvnDevice(pDevice), info, &value);
        return static_cast<u32>(value);
    }
    void NvnDeviceGetInteger(const void* pNvnDevice, u32 info, s32* pValue) override {
        nvn::DeviceGetInteger(pNvnDevice, info, pValue);
    }
    bool NvnDeviceRegisterFastClearColor(void* pNvnDevice, const f32* pColor, u32 nvnFormat) override {
        return (nvn::DeviceRegisterFastClearColor(pNvnDevice, pColor, nvnFormat) & 0xffu) == 1u;
    }
    void NvnDeviceSetWindowOriginMode(void* pNvnDevice, nn::gfx::WindowOriginMode mode) override {
        nvn::DeviceSetWindowOriginMode(pNvnDevice, static_cast<u32>(mode));
    }
    void NvnDeviceSetDepthMode(void* pNvnDevice, nn::gfx::DepthMode mode) override {
        nvn::DeviceSetDepthMode(pNvnDevice, static_cast<u32>(mode));
    }
    u64 GetTextureHandle(const void* pDevice, s32 textureId, s32 samplerId) override {
        return nvn::DeviceGetTextureHandle(GetNvnDevice(pDevice), textureId, samplerId);
    }
    u64 GetImageHandle(const void* pDevice, s32 textureId) override {
        return nvn::DeviceGetImageHandle(GetNvnDevice(pDevice), textureId);
    }

    void MemoryPoolBuilderFill(void* pBuilder, void* pNvnDevice, void* pMemory, u64 size, u32 flags) override {
        nvn::MemoryPoolBuilderSetDevice(pBuilder, pNvnDevice);
        nvn::MemoryPoolBuilderSetDefaults(pBuilder);
        nvn::MemoryPoolBuilderSetStorage(pBuilder, pMemory, size);
        nvn::MemoryPoolBuilderSetFlags(pBuilder, flags);
    }
    bool MemoryPoolInitialize(void* pPool, const void* pBuilder) override {
        return nvn::MemoryPoolInitialize(pPool, pBuilder) != 0;
    }
    void MemoryPoolBuilderSet(void* pBuilder, void* pNvnDevice, u32 flags, void* pMemory, u64 size) override {
        nvn::MemoryPoolBuilderSetDefaults(pBuilder);
        nvn::MemoryPoolBuilderSetDevice(pBuilder, pNvnDevice);
        nvn::MemoryPoolBuilderSetFlags(pBuilder, flags);
        nvn::MemoryPoolBuilderSetStorage(pBuilder, pMemory, size);
    }
    void* MemoryPoolMap(void* pPool) override { return nvn::MemoryPoolMap(pPool); }
    void MemoryPoolFinalize(void* pPool) override { nvn::MemoryPoolFinalize(pPool); }
    u64 MemoryPoolGetBufferAddress(const void* pPool) override { return nvn::MemoryPoolGetBufferAddress(pPool); }
    u64 MemoryPoolGetSize(const void* pPool) override { return nvn::MemoryPoolGetSize(pPool); }
    void MemoryPoolSetDebugLabel(void* pPool, const char* pLabel) override { nvn::MemoryPoolSetDebugLabel(pPool, pLabel); }
    void MemoryPoolMapVirtual(void* pPool, s32 count, const void* pRequests) override {
        // (the result not looked at, as the game does not)
        nvn::MemoryPoolMapVirtual(pPool, count, pRequests);
    }
    u32 MemoryPoolGetFlags(void* pPool) override { return nvn::MemoryPoolGetFlags(pPool); }
    void MemoryPoolFlushMappedRange(void* pPool, s64 offset, u64 size) override {
        nvn::MemoryPoolFlushMappedRange(pPool, offset, size);
    }
    void MemoryPoolInvalidateMappedRange(void* pPool, s64 offset, u64 size) override {
        nvn::MemoryPoolInvalidateMappedRange(pPool, offset, size);
    }

    void BufferInit(void* pBuffer, const void* pDevice, void* pPool, s64 offset, u64 size) override {
        NvnBuilder builder;
        nvn::BufferBuilderSetDefaults(builder.data);
        nvn::BufferBuilderSetDevice(builder.data, GetNvnDevice(pDevice));
        nvn::BufferBuilderSetStorage(builder.data, pPool, offset, size);
        nvn::BufferInitialize(pBuffer, builder.data);
    }
    void BufferBuilderFill(void* pBuilder, void* pNvnDevice, void* pPool, s64 offset, u64 size) override {
        nvn::BufferBuilderSetDevice(pBuilder, pNvnDevice);
        nvn::BufferBuilderSetDefaults(pBuilder);
        nvn::BufferBuilderSetStorage(pBuilder, pPool, offset, size);
    }
    bool BufferInitialize(void* pBuffer, const void* pBuilder) override {
        return nvn::BufferInitialize(pBuffer, pBuilder) != 0;
    }
    void BufferFinalize(void* pBuffer) override { nvn::BufferFinalize(pBuffer); }
    u64 BufferGetAddress(const void* pBuffer) override { return nvn::BufferGetAddress(pBuffer); }
    void* BufferMap(const void* pBuffer) override { return nvn::BufferMap(pBuffer); }
    void BufferFlushMappedRange(const void* pBuffer, s64 offset, u64 size) override {
        nvn::BufferFlushMappedRange(pBuffer, offset, size);
    }
    void BufferInvalidateMappedRange(const void* pBuffer, s64 offset, u64 size) override {
        nvn::BufferInvalidateMappedRange(pBuffer, offset, size);
    }

    void TextureCalcSizes(const void* pDevice, const TextureDesc& desc, u64* pSize, u64* pAlign, u64* pZCullSize,
                          u32* pFlags) override {
        NvnBuilder builder;
        FillTextureBuilder(builder.data, pDevice, desc);
        if (pSize) *pSize = nvn::TextureBuilderGetStorageSize(builder.data);
        if (pAlign) *pAlign = nvn::TextureBuilderGetStorageAlignment(builder.data);
        if (pZCullSize) *pZCullSize = nvn::TextureBuilderGetZCullStorageSize(builder.data);
        if (pFlags) *pFlags = nvn::TextureBuilderGetFlags(builder.data);
    }
    void TextureBuilderFill(void* pBuilder, const void* pDevice, const TextureDesc& desc) override {
        FillNvnTextureBuilder(pBuilder, pDevice, desc);
    }
    u64 TextureBuilderGetZCullStorageSize(const void* pBuilder) override { return nvn::TextureBuilderGetZCullStorageSize(pBuilder); }
    s32 TextureBuilderGetStorageClass(const NvnTextureBuilderObject* pBuilder) override { return nvn::TextureBuilderGetStorageClass(pBuilder); }
    bool TextureInit(void* pTexture, const void* pDevice, const TextureDesc& desc, void* pPool, s64 offset) override {
        NvnBuilder builder;
        FillTextureBuilder(builder.data, pDevice, desc);
        nvn::TextureBuilderSetStorage(builder.data, pPool, offset);
        return nvn::TextureInitialize(pTexture, builder.data) != 0;
    }
    void TextureFinalize(void* pTexture) override { nvn::TextureFinalize(pTexture); }
    u32 TextureGetTarget(const void* pTexture) override { return nvn::TextureGetTarget(pTexture); }
    s32 TextureGetWidth(const void* pTexture) override { return nvn::TextureGetWidth(pTexture); }
    s32 TextureGetHeight(const void* pTexture) override { return nvn::TextureGetHeight(pTexture); }
    s32 TextureGetDepth(const void* pTexture) override { return nvn::TextureGetDepth(pTexture); }
    u32 TextureGetFormat(const void* pTexture) override { return nvn::TextureGetFormat(pTexture); }
    u32 TextureGetFlags(const void* pTexture) override { return nvn::TextureGetFlags(pTexture); }
    u64 TextureGetAddress(const void* pTexture) override { return nvn::TextureGetTextureAddress(pTexture); }
    void TextureWriteTexels(const void* pTexture, const void* pView, const CopyRegion* pRegion,
                          const void* pTexels) override {
        nvn::TextureWriteTexels(pTexture, pView, pRegion, pTexels);
    }
    void TextureReadTexels(const void* pTexture, const void* pView, const CopyRegion* pRegion, void* pTexels) override {
        nvn::TextureReadTexels(pTexture, pView, pRegion, pTexels);
    }
    void TextureFlushTexels(const void* pTexture, const void* pView, const CopyRegion* pRegion) override {
        nvn::TextureFlushTexels(pTexture, pView, pRegion);
    }
    void TextureInvalidateTexels(const void* pTexture, const void* pView, const CopyRegion* pRegion) override {
        nvn::TextureInvalidateTexels(pTexture, pView, pRegion);
    }

    void TextureViewSetDefaults(void* pView) override { nvn::TextureViewSetDefaults(pView); }
    void TextureViewSetTarget(void* pView, u32 target) override { nvn::TextureViewSetTarget(pView, target); }
    void TextureViewSetFormat(void* pView, u32 format) override { nvn::TextureViewSetFormat(pView, format); }
    void TextureViewSetLevels(void* pView, s32 base, s32 count) override {
        nvn::TextureViewSetLevels(pView, base, count);
    }
    void TextureViewSetLayers(void* pView, s32 first, s32 count) override {
        nvn::TextureViewSetLayers(pView, first, count);
    }
    void TextureViewSetSwizzle(void* pView, u32 r, u32 g, u32 b, u32 a) override {
        nvn::TextureViewSetSwizzle(pView, r, g, b, a);
    }
    void TextureViewSetDepthStencilMode(void* pView, u32 mode) override {
        nvn::TextureViewSetDepthStencilMode(pView, mode);
    }
    bool TextureViewGetLevels(const void* pView, s32* pBase, s32* pCount) override {
        return nvn::TextureViewGetLevels(pView, pBase, pCount) != 0;
    }
    bool TextureViewGetLayers(const void* pView, s32* pFirst, s32* pCount) override {
        return nvn::TextureViewGetLayers(pView, pFirst, pCount) != 0;
    }
    bool TextureViewGetTarget(const void* pView, u32* pTarget) override {
        return nvn::TextureViewGetTarget(pView, pTarget) != 0;
    }

    bool SamplerInit(void* pSampler, const void* pDevice, const SamplerDesc& desc) override {
        NvnBuilder builder;
        nvn::SamplerBuilderSetDevice(builder.data, GetNvnDevice(pDevice));
        nvn::SamplerBuilderSetDefaults(builder.data);
        nvn::SamplerBuilderSetMinMagFilter(builder.data, desc.minFilter, desc.magFilter);
        nvn::SamplerBuilderSetWrapMode(builder.data, desc.wrapS, desc.wrapT, desc.wrapR);
        nvn::SamplerBuilderSetLodClamp(builder.data, desc.minLod, desc.maxLod);
        nvn::SamplerBuilderSetLodBias(builder.data, desc.lodBias);
        nvn::SamplerBuilderSetCompare(builder.data, desc.compareMode, desc.compareFunc);
        nvn::SamplerBuilderSetBorderColor(builder.data, desc.borderColor);
        nvn::SamplerBuilderSetMaxAnisotropy(builder.data, desc.maxAnisotropy);
        nvn::SamplerBuilderSetReductionFilter(builder.data, desc.reductionFilter);
        return nvn::SamplerInitialize(pSampler, builder.data) != 0;
    }
    void SamplerFinalize(void* pSampler) override { nvn::SamplerFinalize(pSampler); }
    void RegisterTexture(void* pPool, s32 id, const void* pTexture, const void* pView) override {
        nvn::TexturePoolRegisterTexture(pPool, id, pTexture, pView);
    }
    void RegisterSampler(void* pPool, s32 id, const void* pSampler) override {
        nvn::SamplerPoolRegisterSampler(pPool, id, pSampler);
    }
    void SamplerBuilderSetDevice(void* pBuilder, void* pNvnDevice) override { nvn::SamplerBuilderSetDevice(pBuilder, pNvnDevice); }
    void SamplerBuilderSetDefaults(void* pBuilder) override { nvn::SamplerBuilderSetDefaults(pBuilder); }
    void SamplerBuilderSetMinMagFilter(void* pBuilder, u32 minFilter, u32 magFilter) override {
        nvn::SamplerBuilderSetMinMagFilter(pBuilder, minFilter, magFilter);
    }
    void SamplerBuilderSetWrapMode(void* pBuilder, u32 s, u32 t, u32 r) override { nvn::SamplerBuilderSetWrapMode(pBuilder, s, t, r); }
    void SamplerBuilderSetLodClamp(void* pBuilder, f32 minLod, f32 maxLod) override {
        nvn::SamplerBuilderSetLodClamp(pBuilder, minLod, maxLod);
    }
    void SamplerBuilderSetLodBias(void* pBuilder, f32 bias) override { nvn::SamplerBuilderSetLodBias(pBuilder, bias); }
    void SamplerBuilderSetCompare(void* pBuilder, u32 mode, u32 func) override { nvn::SamplerBuilderSetCompare(pBuilder, mode, func); }
    void SamplerBuilderSetBorderColor(void* pBuilder, const f32* pColor) override { nvn::SamplerBuilderSetBorderColor(pBuilder, pColor); }
    void SamplerBuilderSetMaxAnisotropy(void* pBuilder, f32 maxAnisotropy) override {
        nvn::SamplerBuilderSetMaxAnisotropy(pBuilder, maxAnisotropy);
    }
    void SamplerBuilderSetReductionFilter(void* pBuilder, u32 filter) override { nvn::SamplerBuilderSetReductionFilter(pBuilder, filter); }
    bool SamplerInitialize(void* pSampler, const void* pBuilder) override { return nvn::SamplerInitialize(pSampler, pBuilder) != 0; }
    void SamplerGetMinMagFilter(const void* pSampler, u32* pMin, u32* pMag) override { nvn::SamplerGetMinMagFilter(pSampler, pMin, pMag); }
    void SamplerGetWrapMode(const void* pSampler, u32* pS, u32* pT, u32* pR) override { nvn::SamplerGetWrapMode(pSampler, pS, pT, pR); }
    void SamplerGetLodClamp(const void* pSampler, f32* pMin, f32* pMax) override { nvn::SamplerGetLodClamp(pSampler, pMin, pMax); }
    f32 SamplerGetLodBias(const void* pSampler) override { return nvn::SamplerGetLodBias(pSampler); }
    void SamplerGetCompare(const void* pSampler, u32* pMode, u32* pFunc) override { nvn::SamplerGetCompare(pSampler, pMode, pFunc); }
    void SamplerGetBorderColor(const void* pSampler, f32* pColor) override { nvn::SamplerGetBorderColor(pSampler, pColor); }
    f32 SamplerGetMaxAnisotropy(const void* pSampler) override { return nvn::SamplerGetMaxAnisotropy(pSampler); }
    u32 SamplerGetReductionFilter(const void* pSampler) override { return nvn::SamplerGetReductionFilter(pSampler); }
    bool SamplerPoolInitialize(void* pPool, void* pMemoryPool, s64 offset, s32 count) override {
        return nvn::SamplerPoolInitialize(pPool, pMemoryPool, offset, count) != 0;
    }
    bool TexturePoolInitialize(void* pPool, void* pMemoryPool, s64 offset, s32 count) override {
        return nvn::TexturePoolInitialize(pPool, pMemoryPool, offset, count) != 0;
    }
    bool SamplerInitFiltered(void* pSampler, void* pNvnDevice, u32 minFilter, u32 magFilter) override {
        NvnBuilder builder;
        nvn::SamplerBuilderSetDefaults(builder.data);
        nvn::SamplerBuilderSetMinMagFilter(builder.data, minFilter, magFilter);
        nvn::SamplerBuilderSetDevice(builder.data, pNvnDevice);
        return nvn::SamplerInitialize(pSampler, builder.data) != 0;
    }

    bool ProgramInit(void* pProgram, const void* pDevice) override {
        return nvn::ProgramInitialize(pProgram, GetNvnDevice(pDevice)) != 0;
    }
    void ProgramFinalize(void* pProgram) override { nvn::ProgramFinalize(pProgram); }
    bool ProgramSetShaders(void* pProgram, s32 count, const void* pShaders) override {
        return nvn::ProgramSetShaders(pProgram, count, pShaders) != 0;
    }
    bool ProgramSetShadersExt(void* pProgram, s32 count, const void* pShaders) override {
        return nvn::ProgramSetShadersExt(pProgram, count, pShaders) != 0;
    }
    void ProgramBuilderSetDefaults(void* pBuilder) override { nvn::ProgramBuilderSetDefaults(pBuilder); }
    void ProgramBuilderSetDevice(void* pBuilder, void* pNvnDevice) override {
        nvn::ProgramBuilderSetDevice(pBuilder, pNvnDevice);
    }
    void ProgramBuilderSetShaders(void* pBuilder, s32 count, const void* pShaders) override {
        nvn::ProgramBuilderSetShaders(pBuilder, count, pShaders);
    }
    u8 ProgramInitializeFromBuilder(void* pProgram, const void* pBuilder) override {
        return nvn::ProgramInitializeFromBuilder(pProgram, pBuilder);
    }
    void MemoryPoolBuilderSetDevice(void* pBuilder, void* pNvnDevice) override {
        nvn::MemoryPoolBuilderSetDevice(pBuilder, pNvnDevice);
    }
    void MemoryPoolBuilderSetDefaults(void* pBuilder) override { nvn::MemoryPoolBuilderSetDefaults(pBuilder); }
    void TextureBuilderSetDevice(void* pBuilder, void* pNvnDevice) override { nvn::TextureBuilderSetDevice(pBuilder, pNvnDevice); }
    void TextureBuilderSetDefaults(void* pBuilder) override { nvn::TextureBuilderSetDefaults(pBuilder); }
    void TextureBuilderSetSize2D(void* pBuilder, s32 width, s32 height) override {
        nvn::TextureBuilderSetSize2D(pBuilder, width, height);
    }
    void TextureBuilderSetTarget(void* pBuilder, u32 target) override { nvn::TextureBuilderSetTarget(pBuilder, target); }
    void TextureBuilderSetFormat(void* pBuilder, u32 format) override { nvn::TextureBuilderSetFormat(pBuilder, format); }
    void TextureBuilderSetFlags(void* pBuilder, u32 flags) override { nvn::TextureBuilderSetFlags(pBuilder, flags); }
    void TextureBuilderSetStorage(void* pBuilder, void* pNvnPool, s64 offset) override {
        nvn::TextureBuilderSetStorage(pBuilder, pNvnPool, offset);
    }
    u64 TextureBuilderGetStorageSize(const void* pBuilder) override { return nvn::TextureBuilderGetStorageSize(pBuilder); }
    u64 TextureBuilderGetStorageAlignment(const void* pBuilder) override {
        return nvn::TextureBuilderGetStorageAlignment(pBuilder);
    }
    bool TextureInitialize(void* pTexture, const void* pBuilder) override {
        return nvn::TextureInitialize(pTexture, pBuilder) != 0;
    }
    void TextureBuilderSetWidth(void* pBuilder, s32 width) override { nvn::TextureBuilderSetWidth(pBuilder, width); }
    void TextureBuilderSetHeight(void* pBuilder, s32 height) override { nvn::TextureBuilderSetHeight(pBuilder, height); }
    void TextureBuilderSetDepth(void* pBuilder, s32 depth) override { nvn::TextureBuilderSetDepth(pBuilder, depth); }
    void TextureBuilderSetLevels(void* pBuilder, s32 levels) override { nvn::TextureBuilderSetLevels(pBuilder, levels); }
    void TextureBuilderSetSamples(void* pBuilder, s32 samples) override {
        nvn::TextureBuilderSetSamples(pBuilder, samples);
    }
    void TextureBuilderSetStride(void* pBuilder, s64 stride) override { nvn::TextureBuilderSetStride(pBuilder, stride); }
    void TextureBuilderSetPackagedTextureLayout(void* pBuilder, const void* pLayout) override {
        nvn::TextureBuilderSetPackagedTextureLayout(pBuilder, pLayout);
    }
    void TextureBuilderSetSwizzle(void* pBuilder, u32 r, u32 g, u32 b, u32 a) override {
        nvn::TextureBuilderSetSwizzle(pBuilder, r, g, b, a);
    }
    void TextureBuilderSetDepthStencilMode(void* pBuilder, u32 mode) override { nvn::TextureBuilderSetDepthStencilMode(pBuilder, mode); }
    void MemoryPoolBuilderSetFlags(void* pBuilder, u32 flags) override { nvn::MemoryPoolBuilderSetFlags(pBuilder, flags); }
    void MemoryPoolBuilderSetStorage(void* pBuilder, void* pMemory, u64 size) override {
        nvn::MemoryPoolBuilderSetStorage(pBuilder, pMemory, size);
    }

    void QueueSubmitCommands(void* pQueue, s32 count, const u64* pHandles) override {
        nvn::QueueSubmitCommands(pQueue, count, pHandles);
    }
    void QueueFlush(void* pQueue) override { nvn::QueueFlush(pQueue); }
    void QueueFinish(void* pQueue) override { nvn::QueueFinish(pQueue); }
    void QueueFenceSync(void* pQueue, void* pSync, u32 condition, u32 flags) override {
        nvn::QueueFenceSync(pQueue, pSync, condition, flags);
    }
    void QueueWaitSync(void* pQueue, const void* pSync) override { nvn::QueueWaitSync(pQueue, pSync); }
    void QueuePresentTexture(void* pQueue, void* pWindow, s32 textureIndex) override {
        nvn::QueuePresentTexture(pQueue, pWindow, textureIndex);
    }
    bool SyncInit(void* pSync, void* pDevice) override { return nvn::SyncInitialize(pSync, GetNvnDevice(pDevice)) != 0; }
    u32 SyncWait(const void* pSync, u64 timeout) override { return nvn::SyncWait(pSync, timeout); }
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
    void EventSignal(void* pEvent, u32 mode, u32 value) override { nvn::EventSignal(pEvent, mode, value); }
    u32 EventGetValue(const void* pEvent) override { return nvn::EventGetValue(pEvent); }
    u64 DeviceGetTimestampInNanoseconds(const void* pDevice, const void* pCounterData) override {
        return nvn::DeviceGetTimestampInNanoseconds(GetNvnDevice(pDevice), pCounterData);
    }
    bool WindowInit(void* pWindow, const void* pDevice, const WindowDesc& desc) override {
        u8 builder[0x80] = {};
        nvn::WindowBuilderSetDefaults(builder);
        nvn::WindowBuilderSetDevice(builder, GetNvnDevice(pDevice));
        nvn::WindowBuilderSetNativeWindow(builder, desc.pNativeWindow);
        nvn::WindowBuilderSetTextures(builder, desc.numTextures, desc.ppTextures);
        nvn::WindowBuilderSetNumActiveTextures(builder, desc.numActiveTextures);
        nvn::WindowBuilderSetPresentInterval(builder, desc.presentInterval);
        return nvn::WindowInitialize(pWindow, builder) != 0;
    }
    void WindowFinalize(void* pWindow) override { nvn::WindowFinalize(pWindow); }
    u32 WindowAcquireTexture(void* pWindow, void* pSync, s32* pTextureIndex) override {
        return nvn::WindowAcquireTexture(pWindow, pSync, pTextureIndex);
    }
    void WindowSetCrop(void* pWindow, s32 x, s32 y, s32 width, s32 height) override {
        nvn::WindowSetCrop(pWindow, x, y, width, height);
    }
    void WindowSetNumActiveTextures(void* pWindow, s32 numActiveTextures) override {
        nvn::WindowSetNumActiveTextures(pWindow, numActiveTextures);
    }
    void WindowSetPresentInterval(void* pWindow, s32 presentInterval) override {
        nvn::WindowSetPresentInterval(pWindow, presentInterval);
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
    nvn::TextureBuilderSetDevice(pBuilder, GetNvnDevice(pDevice));
    nvn::TextureBuilderSetDefaults(pBuilder);
    nvn::TextureBuilderSetTarget(pBuilder, desc.target);
    nvn::TextureBuilderSetWidth(pBuilder, desc.width);
    nvn::TextureBuilderSetHeight(pBuilder, desc.height);
    if (desc.depth > 1 || desc.target == 2 || desc.target == 4 || desc.target == 6 || desc.target == 9) {
        nvn::TextureBuilderSetDepth(pBuilder, desc.depth);
    }
    nvn::TextureBuilderSetLevels(pBuilder, desc.levels);
    nvn::TextureBuilderSetFormat(pBuilder, desc.format);
    if (desc.samples > 0) nvn::TextureBuilderSetSamples(pBuilder, desc.samples);
    if (desc.depthStencilMode != 0) nvn::TextureBuilderSetDepthStencilMode(pBuilder, desc.depthStencilMode);
    if (desc.flags != 0) nvn::TextureBuilderSetFlags(pBuilder, desc.flags);
    if (desc.stride != 0) nvn::TextureBuilderSetStride(pBuilder, desc.stride);
    if (desc.hasSwizzle) {
        nvn::TextureBuilderSetSwizzle(pBuilder, desc.swizzle[0], desc.swizzle[1], desc.swizzle[2], desc.swizzle[3]);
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
