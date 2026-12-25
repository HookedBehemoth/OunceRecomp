#include "nn/gfx/gfx_CommandBuffer.h"

#include <new>

#include "engine/engine_System.h"
#include "gpu_cmd_api.h"
#include "vk_list_api.h"
#include "nn/gfx/gfx_ResourceBackend.h"
#include "nn/gfx/gfx_Texture.h"
#include "nn/util/util_BitUtil.h"

extern "C" {   // (runtime/hos.h)
void hos_log(const char* pFormat, ...);
void hos_bench_recording(int begin);
}

// The commands are the renderer's calls (renderer/api/gpu_cmd_api.h), on the open list of the command buffer

namespace nn::gfx {
namespace {

static_assert(sizeof(BufferRange) == sizeof(NVNbufferRange));
static_assert(sizeof(CopyRegion) == sizeof(NVNcopyRegion));

/// What a command buffer is, in the room of the engine's NVN object
struct Recording {
    void* pList = nullptr;       // the renderer's list being recorded, or none
    gpu_list_info info = {};     // what it is, or the last one was
};
static_assert(sizeof(Recording) <= sizeof(NvnCommandBufferObject));

Recording& GetRecording(NvnCommandBufferObject* pCmd) { return *reinterpret_cast<Recording*>(pCmd); }

/// The command buffer's open list, for a command
void* Record(NvnCommandBufferObject* pCmd) {
    if (__builtin_expect(g_pBeforeCommand != nullptr, 0)) g_pBeforeCommand();
    return GetRecording(pCmd).pList;
}

// The renderer's names of the objects (rx_nvn.h)
const nvn_tex* ToRenderer(const NvnTextureObject* p) { return reinterpret_cast<const nvn_tex*>(p); }
const nvn_view* ToRenderer(const NvnTextureViewObject* p) { return reinterpret_cast<const nvn_view*>(p); }
const NVNcopyRegion* ToRenderer(const CopyRegion* p) { return reinterpret_cast<const NVNcopyRegion*>(p); }
u64 AddressOf(const NvnEventObject* p) { return reinterpret_cast<const nvn_event*>(p)->gpu; }

constexpr s32 kComputeStage = 5;   // NVN_SHADER_STAGE_COMPUTE

constexpr s32 kDrawElementsIndirectStride = 20;   // (of a command's arguments)

enum StencilValue : s32 { StencilValue_ValueMask, StencilValue_Mask, StencilValue_Ref };

}  // namespace

void (*g_pBeforeCommand)() = nullptr;

// ---- Recording

void CommandBuffer::InitializeNative() const { new (m_pNativeCommandBuffer) Recording(); }

void CommandBuffer::FinalizeNative() const {
    Recording& recording = GetRecording(m_pNativeCommandBuffer);
    if (recording.pList != nullptr) gpu_list_released(recording.pList);   // (begun and not ended)
    recording.pList = nullptr;
}

void CommandBuffer::BeginRecording(const CommandListInfo& info) const {
    GetRecording(m_pNativeCommandBuffer).info = {
        .kind = nn::util::ToUnderlying(info.kind),
        .load_kind = nn::util::ToUnderlying(info.loadKind),
        .lr = 0,
        .pass_key = reinterpret_cast<u64>(info.pPassKey),
    };
    ContinueRecording();
}

void CommandBuffer::ContinueRecording() const {
    Recording& recording = GetRecording(m_pNativeCommandBuffer);
    if (recording.pList != nullptr) engine::Fatal("nn::gfx::CommandBuffer: a list begun while one is recorded");
    hos_bench_recording(1);
    recording.pList = gpu_list_begin(&recording.info);
}

CommandListRef CommandBuffer::EndRecording() const {
    Recording& recording = GetRecording(m_pNativeCommandBuffer);
    void* pList = recording.pList;
    recording.pList = nullptr;
    if (pList != nullptr) gpu_list_end(pList);
    hos_bench_recording(0);
    return CommandListRef(static_cast<NativeCommandList*>(pList));
}

void* CommandBuffer::GetOpenList() const { return m_pNativeCommandBuffer != nullptr ? GetRecording(m_pNativeCommandBuffer).pList : nullptr; }

// ---- State

void CommandBuffer::SetBlendState(const BlendState* pBlendState) const {
    if (!pBlendState) return;

    for (const BlendTargetState& target : pBlendState->GetTargetStates()) {
        gpu_bind_blend_state(Record(m_pNativeCommandBuffer), reinterpret_cast<const nvn_blend_st*>(&target.nvn));
    }
    gpu_bind_channel_mask_state(Record(m_pNativeCommandBuffer),
                                reinterpret_cast<const nvn_chmask_st*>(pBlendState->GetChannelMaskState()));
    gpu_bind_color_state(Record(m_pNativeCommandBuffer),
                         reinterpret_cast<const nvn_color_st*>(pBlendState->GetColorState()));
    SetBlendColor(pBlendState->GetBlendConstant());
}

void CommandBuffer::SetDepthStencilState(const DepthStencilState* pDepthStencilState) const {
    if (!pDepthStencilState) return;

    gpu_bind_depth_stencil_state(Record(m_pNativeCommandBuffer),
                                 reinterpret_cast<const nvn_ds_st*>(pDepthStencilState->GetDepthStencilState()));
    SetStencilValueMask(3u, pDepthStencilState->GetStencilValueMask());
    SetStencilMask(3u, pDepthStencilState->GetStencilMask());
    SetStencilRef(2u, pDepthStencilState->GetStencilRefBack());
    SetStencilRef(1u, pDepthStencilState->GetStencilRefFront());
}

void CommandBuffer::SetRasterizerState(const RasterizerState* pRasterizerState) const {
    if (!pRasterizerState) return;

    gpu_bind_polygon_state(Record(m_pNativeCommandBuffer),
                           reinterpret_cast<const nvn_poly_st*>(pRasterizerState->GetPolygonState()));
    SetPolygonOffsetClamp(pRasterizerState->GetSlopeScaledDepthBias(), pRasterizerState->GetDepthBias(),
                          pRasterizerState->GetDepthBiasClamp());
    gpu_bind_multisample_state(Record(m_pNativeCommandBuffer),
                               reinterpret_cast<const nvn_ms_st*>(pRasterizerState->GetMultisampleState()));
    SetDepthClamp(!pRasterizerState->IsDepthClipEnabled());
    gpu_set_rasterizer_discard(Record(m_pNativeCommandBuffer), !pRasterizerState->IsRasterEnabled());
}

void CommandBuffer::BindBlendDesc(const BlendDesc& desc) const {
    for (s32 t = 0; t < BlendDesc::MaxTargets; ++t) {
        if (((desc.blendEnableMask >> t) & 1u) == 0) continue;
        const BlendTargetDesc& target = desc.targets[t];
        nvn_blend_st blend = {};
        blend.target = static_cast<u32>(t);
        blend.src_rgb = target.srcColor;
        blend.dst_rgb = target.dstColor;
        blend.src_a = target.srcAlpha;
        blend.dst_a = target.dstAlpha;
        blend.eq_rgb = target.colorEquation;
        blend.eq_a = target.alphaEquation;
        gpu_bind_blend_state(Record(m_pNativeCommandBuffer), &blend);
    }
    nvn_color_st color = {};
    color.blend_en = desc.blendEnableMask;
    color.logic_op = desc.logicOp;
    color.alpha_func = NVN_ALPHA_FUNC_ALWAYS;
    gpu_bind_color_state(Record(m_pNativeCommandBuffer), &color);
}

void CommandBuffer::BindChannelMasks(u32 colorMask) const {
    const nvn_chmask_st channels = {colorMask};
    gpu_bind_channel_mask_state(Record(m_pNativeCommandBuffer), &channels);
}

void CommandBuffer::BindDepthStencilDesc(const DepthStencilDesc& desc) const {
    nvn_ds_st state = {};
    state.dt = desc.depthTest != 0;
    state.dw = desc.depthWrite != 0;
    state.df = desc.depthFunc;
    state.st = desc.stencilTest != 0;
    state.sf_f = state.sf_b = desc.stencilFunc;
    state.fail_f = state.fail_b = desc.stencilFail;
    state.zfail_f = state.zfail_b = desc.stencilDepthFail;
    state.zpass_f = state.zpass_b = desc.stencilDepthPass;
    gpu_bind_depth_stencil_state(Record(m_pNativeCommandBuffer), &state);
}

void CommandBuffer::BindPolygonDesc(const PolygonDesc& desc) const {
    nvn_poly_st state = {};
    state.cull = desc.cullMode;
    state.front = desc.frontFace;
    state.mode = desc.polygonMode;
    state.offset_en = desc.offsetEnables;
    gpu_bind_polygon_state(Record(m_pNativeCommandBuffer), &state);
}

void CommandBuffer::SetBlendColor(const f32 rgba[4]) const { gpu_set_blend_color(Record(m_pNativeCommandBuffer), rgba); }

void CommandBuffer::SetStencilValueMask(u32 faces, u32 mask) const {
    gpu_set_stencil(Record(m_pNativeCommandBuffer), static_cast<s32>(faces), StencilValue_ValueMask, static_cast<s32>(mask));
}

void CommandBuffer::SetStencilMask(u32 faces, u32 mask) const {
    gpu_set_stencil(Record(m_pNativeCommandBuffer), static_cast<s32>(faces), StencilValue_Mask, static_cast<s32>(mask));
}

void CommandBuffer::SetStencilRef(u32 faces, u32 ref) const {
    gpu_set_stencil(Record(m_pNativeCommandBuffer), static_cast<s32>(faces), StencilValue_Ref, static_cast<s32>(ref));
}

void CommandBuffer::SetPolygonOffsetClamp(f32 factor, f32 units, f32 clamp) const {
    gpu_set_polygon_offset_clamp(Record(m_pNativeCommandBuffer), factor, units, clamp);
}

void CommandBuffer::SetDepthClamp(bool enable) const { gpu_set_depth_clamp(Record(m_pNativeCommandBuffer), enable); }

void CommandBuffer::SetPrimitiveRestart(bool enable, u32 index) const {
    gpu_set_primitive_restart(Record(m_pNativeCommandBuffer), enable, static_cast<s32>(index));
}

void CommandBuffer::SetRenderEnable(bool enable) const { gpu_set_render_enable(Record(m_pNativeCommandBuffer), enable); }

void CommandBuffer::SetRenderEnableConditional(u32 mode, u64 address) const {
    gpu_set_render_enable_conditional(Record(m_pNativeCommandBuffer), static_cast<s32>(mode), address);
}

void CommandBuffer::SetLineWidth(f32 width) const {
    static bool s_IsTold = false;
    if (width == 1.0f || s_IsTold) return;
    s_IsTold = true;
    hos_log("gfx: SetLineWidth %g: lines are one pixel", static_cast<double>(width));
}

void CommandBuffer::SetShadingRatePaletteMode(u32) const { engine::Fatal("gfx: SetShadingRatePaletteMode is not implemented"); }
void CommandBuffer::SetConservativeRasterMode(u32, u32) const { engine::Fatal("gfx: SetConservativeRasterMode is not implemented"); }

// ---- Programs, vertices and resources

void CommandBuffer::SetShader(const Shader* pShader, u32 stageBits) const {
    if (!pShader) {
        BindProgram(nullptr, ToNvnShaderStageBits(stageBits));
        return;
    }
    BindProgram(pShader->GetProgram(), pShader->IsSeparationEnabled() ? ToNvnShaderStageBits(stageBits) : pShader->GetStageBits());
}

void CommandBuffer::BindProgram(const NvnProgramObject* pProgram, u32 nvnStageBits) const {
    gpu_bind_program(Record(m_pNativeCommandBuffer), reinterpret_cast<const nvn_prog*>(pProgram), static_cast<s32>(nvnStageBits));
}

void CommandBuffer::SetVertexState(const VertexState* pVertexState) const {
    if (!pVertexState) return;

    BindVertexAttribState(pVertexState->GetAttribCount(), pVertexState->GetAttribs());
    BindVertexStreamState(pVertexState->GetStreamCount(), pVertexState->GetStreams());
}

void CommandBuffer::BindVertexAttribState(s32 count, const NvnVertexAttribStateObject* pAttribs) const {
    gpu_bind_vertex_attribs(Record(m_pNativeCommandBuffer), 0, count, reinterpret_cast<const u32*>(pAttribs));
}

void CommandBuffer::BindVertexStreamState(s32 count, const NvnVertexStreamStateObject* pStreams) const {
    gpu_bind_vertex_streams(Record(m_pNativeCommandBuffer), 0, count,
                            reinterpret_cast<const nvn_vs_st*>(pStreams));
}

void CommandBuffer::SetVertexBuffer(s32 bufferIndex, const GpuAddress& gpuAddress, usize, usize size) const {
    const NVNbufferRange range = {gpuAddress.GetValue(), size};
    gpu_bind_vertex_buffers(Record(m_pNativeCommandBuffer), bufferIndex, 1, &range);
}

void CommandBuffer::SetConstantBuffer(s32 slot, ShaderStage stage, const GpuAddress& gpuAddress, usize size) const {
    BindUniformBuffer(ToNvnShaderStage(stage), slot, gpuAddress.GetValue(), size);
}

void CommandBuffer::BindUniformBuffer(u32 nvnStage, s32 slot, u64 address, usize size) const {
    gpu_bind_uniform_buffer(Record(m_pNativeCommandBuffer), static_cast<s32>(nvnStage), slot, address, size);
}

void CommandBuffer::SetUnorderedAccessBuffer(s32 slot, ShaderStage stage, const GpuAddress& gpuAddress, usize size) const {
    BindStorageBuffer(ToNvnShaderStage(stage), slot, gpuAddress.GetValue(), size);
}

void CommandBuffer::BindStorageBuffer(u32 nvnStage, s32 slot, u64 address, usize size) const {
    gpu_bind_storage_buffer(Record(m_pNativeCommandBuffer), static_cast<s32>(nvnStage), slot, address, size);
}

void CommandBuffer::BindStorageBuffers(u32 nvnStage, s32 first, s32 count, const BufferRange* pRanges) const {
    for (s32 i = 0; i < count; ++i) BindStorageBuffer(nvnStage, first + i, pRanges[i].address, pRanges[i].size);
}

void CommandBuffer::SetTextureAndSampler(s32 slot, ShaderStage stage, const DescriptorSlot& textureSlot,
                                         const DescriptorSlot& samplerSlot) const {
    BindTexture(ToNvnShaderStage(stage), slot,
                GetTextureHandle(m_pDevice, static_cast<s32>(textureSlot.GetIndex()), static_cast<s32>(samplerSlot.GetIndex())));
}

void CommandBuffer::BindTexture(u32 nvnStage, s32 slot, u64 handle) const { BindTextures(nvnStage, slot, 1, &handle); }

void CommandBuffer::BindTextures(u32 nvnStage, s32 first, s32 count, const u64* pHandles) const {
    gpu_bind_textures(Record(m_pNativeCommandBuffer), static_cast<s32>(nvnStage), first, count, 0, pHandles);
}

void CommandBuffer::BindTexturesDeferred(u32 nvnStage, s32 first, s32 count, const u64* pHandles) const {
    gpu_bind_textures(Record(m_pNativeCommandBuffer), static_cast<s32>(nvnStage), first, count,
                      reinterpret_cast<u64>(pHandles), pHandles);
}

void CommandBuffer::BindImage(s32 slot, ShaderStage stage, const DescriptorSlot& imageSlot) const {
    BindImage(ToNvnShaderStage(stage), slot, GetImageHandle(m_pDevice, static_cast<s32>(imageSlot.GetIndex())));
}

void CommandBuffer::BindImage(u32 nvnStage, s32 slot, u64 handle) const { BindImages(nvnStage, slot, 1, &handle); }

void CommandBuffer::BindImages(u32 nvnStage, s32 first, s32 count, const u64* pHandles) const {
    gpu_bind_images(Record(m_pNativeCommandBuffer), static_cast<s32>(nvnStage), first, count, 0, pHandles);
}

void CommandBuffer::SetTexturePool(const NvnTexturePoolObject* pPool) const {
    gpu_set_texture_pool(Record(m_pNativeCommandBuffer), reinterpret_cast<const nvn_dpool*>(pPool));
}

void CommandBuffer::SetSamplerPool(const NvnSamplerPoolObject* pPool) const {
    gpu_set_sampler_pool(Record(m_pNativeCommandBuffer), reinterpret_cast<const nvn_dpool*>(pPool));
}

void CommandBuffer::PushComputeConstants(s32 offset, u32 size, const void* pData) const {
    constexpr u32 kMaxOffset = 0x400;
    constexpr u32 kMaxSize = 0x100;
    if (static_cast<u32>(offset) > kMaxOffset) engine::Fatal("gfx: compute push constants past the last");
    const u32 kept = (size < kMaxSize ? size : kMaxSize) & ~3u;
    if (kept == 0) return;
    if (!pData) engine::Fatal("gfx: push constants from a null pointer");
    gpu_push_constants(Record(m_pNativeCommandBuffer), kComputeStage, static_cast<u32>(offset), kept, pData);
}

// ---- Targets, viewports, scissors

void CommandBuffer::BeginRendering(const RenderingInfo& info) const {
    const NvnTextureObject* colorTextures[RenderingInfo::MaxColorAttachments] = {};
    const NvnTextureViewObject* colorViews[RenderingInfo::MaxColorAttachments] = {};
    for (s32 i = 0; i < info.colorAttachmentCount; ++i) {
        colorTextures[i] = info.colorAttachments[i].pTexture;
        colorViews[i] = info.colorAttachments[i].pView;
    }
    SetRenderTargets(info.colorAttachmentCount, colorTextures, colorViews, info.depthAttachment.pTexture, info.depthAttachment.pView);
    if (info.renderAreaWidth > 0 && info.renderAreaHeight > 0) {
        SetScissor(info.renderAreaX, info.renderAreaY, info.renderAreaWidth, info.renderAreaHeight);
        SetViewport(info.renderAreaX, info.renderAreaY, info.renderAreaWidth, info.renderAreaHeight);
    }
    for (s32 i = 0; i < info.colorAttachmentCount; ++i) {
        if (info.colorAttachments[i].pTexture && info.colorAttachments[i].loadOp == LoadOp_Clear) {
            ClearColor(i, info.colorAttachments[i].clearColor, ClearColorMask_Rgba);
        }
    }
    if (info.depthAttachment.pTexture) {
        const bool clearDepth = info.depthAttachment.depthLoadOp == LoadOp_Clear;
        const bool clearStencil = info.depthAttachment.stencilLoadOp == LoadOp_Clear;
        if (clearDepth || clearStencil) {
            ClearDepthStencil(info.depthAttachment.clearDepth, clearDepth ? 1u : 0u, static_cast<s32>(info.depthAttachment.clearStencil),
                              clearStencil ? 0xffu : 0u);
        }
    }
}

void CommandBuffer::SetRenderTargets(s32 count, const NvnTextureObject* const* ppTextures, const NvnTextureViewObject* const* ppViews,
                                     const NvnTextureObject* pDepthTexture, const NvnTextureViewObject* pDepthView) const {
    gpu_set_render_targets(Record(m_pNativeCommandBuffer), count, reinterpret_cast<const nvn_tex* const*>(ppTextures),
                           reinterpret_cast<const nvn_view* const*>(ppViews), ToRenderer(pDepthTexture), ToRenderer(pDepthView));
}

void CommandBuffer::SetViewport(s32 x, s32 y, s32 width, s32 height) const {
    const f32 rect[4] = {static_cast<f32>(x), static_cast<f32>(y), static_cast<f32>(width), static_cast<f32>(height)};
    SetViewports(0, 1, rect);
}

void CommandBuffer::SetViewports(s32 first, s32 count, const f32* pRects) const {
    gpu_set_viewports(Record(m_pNativeCommandBuffer), first, count, reinterpret_cast<const f32(*)[4]>(pRects));
}

void CommandBuffer::SetDepthRange(f32 nearValue, f32 farValue) const {
    gpu_set_depth_range(Record(m_pNativeCommandBuffer), nearValue, farValue);
}

void CommandBuffer::SetDepthRanges(s32 first, s32 count, const f32* pRanges) const {
    if (first == 0 && count > 0) SetDepthRange(pRanges[0], pRanges[1]);   // (one depth range: the first viewport's)
}

void CommandBuffer::SetScissor(s32 x, s32 y, s32 width, s32 height) const {
    gpu_set_scissor(Record(m_pNativeCommandBuffer), x, y, width, height);
}

void CommandBuffer::SetScissors(s32 first, s32 count, const s32* pRects) const {
    static bool s_IsTold = false;
    for (s32 i = 4; i < 4 * count && !s_IsTold; ++i) {
        if (pRects[i] == pRects[i % 4]) continue;
        s_IsTold = true;
        hos_log("gfx: SetScissors: scissor %d differs (the first is used)", first + i / 4);
    }
    if (first == 0 && count > 0) SetScissor(pRects[0], pRects[1], pRects[2], pRects[3]);
}

// ---- Draws and dispatches

void CommandBuffer::Draw(PrimitiveTopology topology, s32 vertexCount, s32 vertexOffset, s32 instanceCount, s32 baseInstance) const {
    DrawArraysInstanced(ToNvnPrimitive(topology), vertexOffset, vertexCount, instanceCount, baseInstance);
}

void CommandBuffer::Draw(PrimitiveTopology topology, s32 vertexCount, s32 vertexOffset) const {
    DrawArrays(ToNvnPrimitive(topology), vertexOffset, vertexCount);
}

void CommandBuffer::DrawArrays(u32 nvnPrimitive, s32 first, s32 count) const { DrawArraysInstanced(nvnPrimitive, first, count, 1, 0); }

void CommandBuffer::DrawArraysInstanced(u32 nvnPrimitive, s32 first, s32 count, s32 instanceCount, s32 baseInstance) const {
    if (instanceCount <= 0) return;
    gpu_draw_arrays(Record(m_pNativeCommandBuffer), static_cast<s32>(nvnPrimitive), first, count, baseInstance, instanceCount);
}

void CommandBuffer::DrawIndexed(PrimitiveTopology topology, IndexFormat indexFormat, const GpuAddress& indexBufferAddress, s32 indexCount,
                                s32 instanceCount, s32 baseVertex, s32 baseInstance) const {
    DrawElements(ToNvnPrimitive(topology), ToNvnIndexType(indexFormat), indexBufferAddress.GetValue(), indexCount, instanceCount,
                 baseVertex, baseInstance);
}

void CommandBuffer::DrawElements(u32 nvnPrimitive, u32 nvnIndexType, u64 indexAddress, s32 indexCount, s32 instanceCount,
                                 s32 baseVertex, s32 baseInstance) const {
    if (instanceCount <= 0) return;
    gpu_draw_elements(Record(m_pNativeCommandBuffer), static_cast<s32>(nvnPrimitive),
                      static_cast<s32>(nvnIndexType), indexCount, baseVertex, baseInstance, instanceCount, indexAddress);
}

void CommandBuffer::DrawElements(u32 nvnPrimitive, u32 nvnIndexType, u64 indexAddress, s32 indexCount) const {
    gpu_draw_elements(Record(m_pNativeCommandBuffer), static_cast<s32>(nvnPrimitive), static_cast<s32>(nvnIndexType),
                      indexCount, 0, 0, 1, indexAddress);
}

void CommandBuffer::DrawElementsIndirect(PrimitiveTopology topology, IndexFormat indexFormat, const GpuAddress& indexAddress,
                                         const GpuAddress& indirectAddress) const {
    DrawElementsIndirect(ToNvnPrimitive(topology), ToNvnIndexType(indexFormat), indexAddress.GetValue(), indirectAddress.GetValue());
}

void CommandBuffer::DrawElementsIndirect(u32 nvnPrimitive, u32 nvnIndexType, u64 indexAddress, u64 indirectAddress) const {
    gpu_draw_indirect(Record(m_pNativeCommandBuffer), 1, static_cast<s32>(nvnPrimitive), static_cast<s32>(nvnIndexType),
                      indexAddress, indirectAddress, 0, 1, kDrawElementsIndirectStride);
}

void CommandBuffer::DrawMeshTasks(u32 first, u32 count) const {
    gpu_draw_mesh(Record(m_pNativeCommandBuffer), 0, static_cast<s32>(first), static_cast<s32>(count), 0, 0, 0, 0, 0);
}

void CommandBuffer::DrawMeshTasksIndirect(u64 indirectAddress) const {
    gpu_draw_mesh(Record(m_pNativeCommandBuffer), 1, 0, 0, 0, indirectAddress, 0, 1, 0);
}

void CommandBuffer::Dispatch(s32 groupCountX, s32 groupCountY, s32 groupCountZ) const {
    gpu_dispatch_compute(Record(m_pNativeCommandBuffer), groupCountX, groupCountY, groupCountZ);
}

void CommandBuffer::DispatchIndirect(u64 indirectAddress) const {
    gpu_dispatch_compute_indirect(Record(m_pNativeCommandBuffer), indirectAddress);
}

void CommandBuffer::CallCommands(const CommandListRef& list) const {
    NativeCommandList* pList = list.Get();
    CallCommands(1, &pList);
}

void CommandBuffer::CallCommands(s32 count, NativeCommandList* const* ppLists) const {
    for (s32 i = 0; i < count; ++i) {
        if (ppLists[i] == nullptr) engine::Fatal("nn::gfx::CommandBuffer: a call of no list");
    }
    gpu_list_call(Record(m_pNativeCommandBuffer), reinterpret_cast<void* const*>(ppLists), static_cast<u32>(count));
}

// ---- Copies and clears

void CommandBuffer::CopyTextureToTexture(const NvnTextureObject* pFrom, const NvnTextureViewObject* pFromView, const CopyRegion* pFromRegion,
                                         const NvnTextureObject* pTo, const NvnTextureViewObject* pToView, const CopyRegion* pToRegion,
                                         u32 flags) const {
    gpu_copy_texture_to_texture(Record(m_pNativeCommandBuffer), ToRenderer(pFrom), ToRenderer(pFromView), ToRenderer(pFromRegion),
                                ToRenderer(pTo), ToRenderer(pToView), ToRenderer(pToRegion), static_cast<s32>(flags));
}

void CommandBuffer::CopyTextureToBuffer(const NvnTextureObject* pFrom, const NvnTextureViewObject* pFromView, const CopyRegion* pFromRegion,
                                        u64 toAddress, u32 flags) const {
    gpu_copy_texture_to_buffer(Record(m_pNativeCommandBuffer), ToRenderer(pFrom), ToRenderer(pFromView), ToRenderer(pFromRegion),
                               toAddress, static_cast<s32>(flags));
}

void CommandBuffer::CopyBufferToTexture(u64 fromAddress, const NvnTextureObject* pTo, const NvnTextureViewObject* pToView,
                                        const CopyRegion* pToRegion, u32 flags) const {
    gpu_copy_buffer_to_texture(Record(m_pNativeCommandBuffer), fromAddress, ToRenderer(pTo), ToRenderer(pToView),
                               ToRenderer(pToRegion), static_cast<s32>(flags));
}

void CommandBuffer::ClearColor(s32 index, const f32* pColor, u32 mask) const {
    gpu_clear_color(Record(m_pNativeCommandBuffer), index, pColor, static_cast<s32>(mask));
}

void CommandBuffer::ClearDepthStencil(f32 depth, u32 depthMask, s32 stencil, u32 stencilMask) const {
    gpu_clear_depth_stencil(Record(m_pNativeCommandBuffer), depth, static_cast<u8>(depthMask), stencil, static_cast<s32>(stencilMask));
}

void CommandBuffer::ClearTexture(const NvnTextureObject* pTexture, const NvnTextureViewObject* pView, const CopyRegion* pRegion,
                                 const f32* pColor, u32 mask) const {
    gpu_clear_texture(Record(m_pNativeCommandBuffer), ToRenderer(pTexture), ToRenderer(pView), ToRenderer(pRegion), pColor,
                      static_cast<s32>(mask), 0);
}

void CommandBuffer::ClearBuffer(u64 address, u64 size, u32 value) const {
    gpu_clear_buffer(Record(m_pNativeCommandBuffer), address, size, value);
}

void CommandBuffer::UpdateUniformBuffer(u64 address, u64, s64 offset, u64 dataSize, const void* pData) const {
    constexpr u64 kMaxSize = 0x10000;
    if (dataSize > kMaxSize) engine::Fatal("gfx: UpdateUniformBuffer of more than 64 KiB");
    gpu_update_uniform_buffer(Record(m_pNativeCommandBuffer), address + static_cast<u64>(offset), dataSize, pData);
}

// ---- Barriers, events, counters

void CommandBuffer::Barrier(u32 bits) const { gpu_barrier(Record(m_pNativeCommandBuffer), bits); }

void CommandBuffer::SignalEvent(NvnEventObject* pEvent, u32 mode, u32 stages, u32 flags, u32 value) const {
    gpu_signal_event(Record(m_pNativeCommandBuffer), AddressOf(pEvent), mode, stages, flags, value);
}

void CommandBuffer::WaitEvent(NvnEventObject* pEvent, u32 mode, u32 value) const {
    if (!pEvent) return;
    gpu_wait_event(Record(m_pNativeCommandBuffer), AddressOf(pEvent), mode, value);
}

void CommandBuffer::ResetCounter() const { ResetCounter(static_cast<u32>(CounterType::SamplesPassed)); }
void CommandBuffer::ResetCounter(u32 type) const { gpu_reset_counter(Record(m_pNativeCommandBuffer), type); }
void CommandBuffer::ReportCounter(u64 address) const { ReportCounter(static_cast<u32>(CounterType::SamplesPassed), address); }
void CommandBuffer::ReportCounter(u32 type, u64 address) const {
    gpu_report_counter(Record(m_pNativeCommandBuffer), type, address);
}
void CommandBuffer::ReportValue(u32, u64) const { engine::Fatal("gfx: ReportValue is not implemented"); }

void CommandBuffer::BeginQuery(QueryTarget target) const {
    CounterType type;
    if (!ToNvnCounterType(target, &type)) return;
    ResetCounter(static_cast<u32>(type));
}

void CommandBuffer::EndQuery(const GpuAddress& address, QueryTarget target) const {
    CounterType type;
    if (!ToNvnCounterType(target, &type)) return;
    ReportCounter(static_cast<u32>(type), address.GetValue());
}

void CommandBuffer::WriteTimestamp(const GpuAddress& address) const {
    ReportCounter(static_cast<u32>(CounterType::Timestamp), address.GetValue());
}

void CommandBuffer::DrawIndexedOfGame(PrimitiveTopology topology, IndexFormat indexFormat, const GpuAddress& indexBufferAddress,
                                      s32 indexCount, s32 baseVertex, s32 instanceCount, s32 baseInstance) const {
    DrawIndexed(topology, indexFormat, indexBufferAddress, indexCount, instanceCount, baseVertex, baseInstance);
}

}  // namespace nn::gfx
