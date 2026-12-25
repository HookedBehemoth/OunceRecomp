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

// The commands are the renderer's calls (libs/include/vk/gpu_cmd_api.h), on the open list of the command buffer

namespace nn::gfx {
namespace {

static_assert(sizeof(BufferRange) == sizeof(NVNbufferRange));
static_assert(sizeof(CopyRegion) == sizeof(NVNcopyRegion));

/// What a command buffer is, in the room of the engine's NVN object
struct Recording {
    NativeCommandList* pList = nullptr;   // the renderer's list being recorded, or none
    gpu_list_info info = {};              // what it is, or the last one was
};
static_assert(sizeof(Recording) <= sizeof(NvnCommandBufferObject));

Recording& GetRecording(NvnCommandBufferObject* pCmd) { return *reinterpret_cast<Recording*>(pCmd); }

/// The command buffer's open list, for a command
NativeCommandList* Record(NvnCommandBufferObject* pCmd) {
    if (__builtin_expect(g_pBeforeCommand != nullptr, 0)) g_pBeforeCommand();
    return GetRecording(pCmd).pList;
}

// The renderer's names of the objects (rx_nvn.h)
const nvn_tex* ToRenderer(const NvnTextureObject* p) { return reinterpret_cast<const nvn_tex*>(p); }
const nvn_view* ToRenderer(const NvnTextureViewObject* p) { return reinterpret_cast<const nvn_view*>(p); }
const NVNcopyRegion* ToRenderer(const CopyRegion* p) { return reinterpret_cast<const NVNcopyRegion*>(p); }
gpu_event* ToRenderer(Event& event) { return reinterpret_cast<gpu_event*>(&event); }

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
        .pass_key = reinterpret_cast<u64>(info.pPassKey),
    };
    ContinueRecording();
}

void CommandBuffer::ContinueRecording() const {
    Recording& recording = GetRecording(m_pNativeCommandBuffer);
    if (recording.pList != nullptr) engine::Fatal("nn::gfx::CommandBuffer: a list begun while one is recorded");
    hos_bench_recording(1);
    recording.pList = static_cast<NativeCommandList*>(gpu_list_begin(&recording.info));
}

CommandListRef CommandBuffer::EndRecording() const {
    Recording& recording = GetRecording(m_pNativeCommandBuffer);
    NativeCommandList* pList = recording.pList;
    recording.pList = nullptr;
    if (pList != nullptr) gpu_list_end(pList);
    hos_bench_recording(0);
    return CommandListRef(pList);
}

NativeCommandList* CommandBuffer::GetOpenList() const {
    return m_pNativeCommandBuffer != nullptr ? GetRecording(m_pNativeCommandBuffer).pList : nullptr;
}

// ---- State

void CommandBuffer::SetBlendState(const BlendState* pBlendState) const {
    if (!pBlendState) return;

    for (const BlendTargetState& target : pBlendState->GetTargetStates()) {
        vk::BindBlendState(Record(m_pNativeCommandBuffer), target);
    }
    vk::BindChannelMaskState(Record(m_pNativeCommandBuffer), pBlendState->GetChannelMaskState());
    vk::BindColorState(Record(m_pNativeCommandBuffer), pBlendState->GetColorState());
    SetBlendColor(pBlendState->GetBlendConstant());
}

void CommandBuffer::SetDepthStencilState(const DepthStencilState* pDepthStencilState) const {
    if (!pDepthStencilState) return;

    vk::BindDepthStencilState(Record(m_pNativeCommandBuffer), pDepthStencilState->GetTestState());
    SetStencilValueMask(Face::FrontAndBack, pDepthStencilState->GetStencilValueMask());
    SetStencilMask(Face::FrontAndBack, pDepthStencilState->GetStencilMask());
    SetStencilRef(Face::Back, pDepthStencilState->GetStencilRefBack());
    SetStencilRef(Face::Front, pDepthStencilState->GetStencilRefFront());
}

void CommandBuffer::SetRasterizerState(const RasterizerState* pRasterizerState) const {
    if (!pRasterizerState) return;

    vk::BindPolygonState(Record(m_pNativeCommandBuffer), pRasterizerState->GetPolygonState());
    SetPolygonOffsetClamp(pRasterizerState->GetSlopeScaledDepthBias(), pRasterizerState->GetDepthBias(),
                          pRasterizerState->GetDepthBiasClamp());
    vk::BindMultisampleState(Record(m_pNativeCommandBuffer), pRasterizerState->GetMultisampleState());
    SetDepthClamp(!pRasterizerState->IsDepthClipEnabled());
    vk::SetRasterizerDiscard(Record(m_pNativeCommandBuffer), !pRasterizerState->IsRasterEnabled());
}

void CommandBuffer::BindBlend(const ColorState& color, const BlendTargetState (&targets)[8]) const {
    for (const BlendTargetState& target : targets) {
        if (((color.blendTargets >> target.target) & 1u) != 0) vk::BindBlendState(Record(m_pNativeCommandBuffer), target);
    }
    vk::BindColorState(Record(m_pNativeCommandBuffer), color);
}

void CommandBuffer::BindChannelMasks(u32 colorMask) const {
    const ChannelMaskState channels = {colorMask};
    vk::BindChannelMaskState(Record(m_pNativeCommandBuffer), channels);
}

void CommandBuffer::BindDepthStencilTest(const DepthStencilTestState& state) const {
    vk::BindDepthStencilState(Record(m_pNativeCommandBuffer), state);
}

void CommandBuffer::BindPolygon(const PolygonState& state) const { vk::BindPolygonState(Record(m_pNativeCommandBuffer), state); }

void CommandBuffer::SetBlendColor(const f32 rgba[4]) const { vk::SetBlendColor(Record(m_pNativeCommandBuffer), rgba); }

void CommandBuffer::SetStencilValueMask(Face faces, u32 mask) const {
    vk::SetStencil(Record(m_pNativeCommandBuffer), faces, StencilValue::ValueMask, static_cast<s32>(mask));
}

void CommandBuffer::SetStencilMask(Face faces, u32 mask) const {
    vk::SetStencil(Record(m_pNativeCommandBuffer), faces, StencilValue::Mask, static_cast<s32>(mask));
}

void CommandBuffer::SetStencilRef(Face faces, u32 ref) const {
    vk::SetStencil(Record(m_pNativeCommandBuffer), faces, StencilValue::Ref, static_cast<s32>(ref));
}

void CommandBuffer::SetPolygonOffsetClamp(f32 factor, f32 units, f32 clamp) const {
    vk::SetPolygonOffsetClamp(Record(m_pNativeCommandBuffer), factor, units, clamp);
}

void CommandBuffer::SetDepthClamp(bool enable) const { vk::SetDepthClamp(Record(m_pNativeCommandBuffer), enable); }

void CommandBuffer::SetPrimitiveRestart(bool enable, u32 index) const {
    vk::SetPrimitiveRestart(Record(m_pNativeCommandBuffer), enable, static_cast<s32>(index));
}

void CommandBuffer::SetRenderEnable(bool enable) const { vk::SetRenderEnable(Record(m_pNativeCommandBuffer), enable); }

void CommandBuffer::SetRenderEnableConditional(ConditionalRenderMode mode, u64 address) const {
    vk::SetRenderEnableConditional(Record(m_pNativeCommandBuffer), mode, address);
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
        BindProgram(nullptr, ToProgramStageBits(stageBits));
        return;
    }
    BindProgram(pShader->GetProgram(), pShader->IsSeparationEnabled() ? ToProgramStageBits(stageBits) : static_cast<ProgramStageBit>(pShader->GetStageBits()));
}

void CommandBuffer::BindProgram(const Program* pProgram, ProgramStageBit stages) const {
    const bool hasProgram = pProgram != nullptr && stages != ProgramStageBit::Stage8;
    vk::BindProgram(Record(m_pNativeCommandBuffer), hasProgram ? pProgram->Get() : nullptr, stages);
}

void CommandBuffer::SetVertexState(const VertexState* pVertexState) const {
    if (!pVertexState) return;

    BindVertexAttribState(pVertexState->GetAttribCount(), pVertexState->GetAttribs());
    BindVertexStreamState(pVertexState->GetStreamCount(), pVertexState->GetStreams());
}

void CommandBuffer::BindVertexAttribState(s32 count, const VertexAttribState* pAttribs) const {
    vk::BindVertexAttribs(Record(m_pNativeCommandBuffer), 0, count, pAttribs);
}

void CommandBuffer::BindVertexStreamState(s32 count, const VertexStreamState* pStreams) const {
    vk::BindVertexStreams(Record(m_pNativeCommandBuffer), 0, count, pStreams);
}

void CommandBuffer::SetVertexBuffer(s32 bufferIndex, const GpuAddress& gpuAddress, usize, usize size) const {
    const NVNbufferRange range = {gpuAddress.GetValue(), size};
    vk::BindVertexBuffers(Record(m_pNativeCommandBuffer), bufferIndex, 1, &range);
}

void CommandBuffer::SetConstantBuffer(s32 slot, ShaderStage stage, const GpuAddress& gpuAddress, usize size) const {
    BindUniformBuffer(ToProgramStage(stage), slot, gpuAddress.GetValue(), size);
}

void CommandBuffer::BindUniformBuffer(ProgramStage stage, s32 slot, u64 address, usize size) const {
    vk::BindUniformBuffer(Record(m_pNativeCommandBuffer), stage, slot, address, size);
}

void CommandBuffer::SetUnorderedAccessBuffer(s32 slot, ShaderStage stage, const GpuAddress& gpuAddress, usize size) const {
    BindStorageBuffer(ToProgramStage(stage), slot, gpuAddress.GetValue(), size);
}

void CommandBuffer::BindStorageBuffer(ProgramStage stage, s32 slot, u64 address, usize size) const {
    vk::BindStorageBuffer(Record(m_pNativeCommandBuffer), stage, slot, address, size);
}

void CommandBuffer::BindStorageBuffers(ProgramStage stage, s32 first, s32 count, const BufferRange* pRanges) const {
    for (s32 i = 0; i < count; ++i) BindStorageBuffer(stage, first + i, pRanges[i].address, pRanges[i].size);
}

void CommandBuffer::SetTextureAndSampler(s32 slot, ShaderStage stage, const DescriptorSlot& textureSlot,
                                         const DescriptorSlot& samplerSlot) const {
    BindTexture(ToProgramStage(stage), slot,
                GetTextureHandle(static_cast<s32>(textureSlot.GetIndex()), static_cast<s32>(samplerSlot.GetIndex())));
}

void CommandBuffer::BindTexture(ProgramStage stage, s32 slot, DescriptorHandle handle) const { BindTextures(stage, slot, 1, &handle); }

void CommandBuffer::BindTextures(ProgramStage stage, s32 first, s32 count, const DescriptorHandle* pHandles) const {
    vk::BindTextures(Record(m_pNativeCommandBuffer), stage, first, count, nullptr, pHandles);
}

void CommandBuffer::BindTexturesDeferred(ProgramStage stage, s32 first, s32 count, const DescriptorHandle* pHandles) const {
    vk::BindTextures(Record(m_pNativeCommandBuffer), stage, first, count, pHandles, pHandles);
}

void CommandBuffer::BindImage(s32 slot, ShaderStage stage, const DescriptorSlot& imageSlot) const {
    BindImage(ToProgramStage(stage), slot, GetImageHandle(static_cast<s32>(imageSlot.GetIndex())));
}

void CommandBuffer::BindImage(ProgramStage stage, s32 slot, DescriptorHandle handle) const { BindImages(stage, slot, 1, &handle); }

void CommandBuffer::BindImages(ProgramStage stage, s32 first, s32 count, const DescriptorHandle* pHandles) const {
    vk::BindImages(Record(m_pNativeCommandBuffer), stage, first, count, nullptr, pHandles);
}

void CommandBuffer::PushComputeConstants(s32 offset, u32 size, const void* pData) const {
    constexpr u32 kMaxOffset = 0x400;
    constexpr u32 kMaxSize = 0x100;
    if (static_cast<u32>(offset) > kMaxOffset) engine::Fatal("gfx: compute push constants past the last");
    const u32 kept = (size < kMaxSize ? size : kMaxSize) & ~3u;
    if (kept == 0) return;
    if (!pData) engine::Fatal("gfx: push constants from a null pointer");
    vk::PushConstants(Record(m_pNativeCommandBuffer), ProgramStage::Compute, static_cast<u32>(offset), kept, pData);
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
    vk::SetRenderTargets(Record(m_pNativeCommandBuffer), count, reinterpret_cast<const nvn_tex* const*>(ppTextures),
                           reinterpret_cast<const nvn_view* const*>(ppViews), ToRenderer(pDepthTexture), ToRenderer(pDepthView));
}

void CommandBuffer::SetViewport(s32 x, s32 y, s32 width, s32 height) const {
    const f32 rect[4] = {static_cast<f32>(x), static_cast<f32>(y), static_cast<f32>(width), static_cast<f32>(height)};
    SetViewports(0, 1, rect);
}

void CommandBuffer::SetViewports(s32 first, s32 count, const f32* pRects) const {
    vk::SetViewports(Record(m_pNativeCommandBuffer), first, count, reinterpret_cast<const f32(*)[4]>(pRects));
}

void CommandBuffer::SetDepthRange(f32 nearValue, f32 farValue) const {
    vk::SetDepthRange(Record(m_pNativeCommandBuffer), nearValue, farValue);
}

void CommandBuffer::SetDepthRanges(s32 first, s32 count, const f32* pRanges) const {
    if (first == 0 && count > 0) SetDepthRange(pRanges[0], pRanges[1]);   // (one depth range: the first viewport's)
}

void CommandBuffer::SetScissor(s32 x, s32 y, s32 width, s32 height) const {
    vk::SetScissor(Record(m_pNativeCommandBuffer), x, y, width, height);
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
    DrawArraysInstanced(ToDrawPrimitive(topology), vertexOffset, vertexCount, instanceCount, baseInstance);
}

void CommandBuffer::Draw(PrimitiveTopology topology, s32 vertexCount, s32 vertexOffset) const {
    DrawArrays(ToDrawPrimitive(topology), vertexOffset, vertexCount);
}

void CommandBuffer::DrawArrays(DrawPrimitive primitive, s32 first, s32 count) const { DrawArraysInstanced(primitive, first, count, 1, 0); }

void CommandBuffer::DrawArraysInstanced(DrawPrimitive primitive, s32 first, s32 count, s32 instanceCount, s32 baseInstance) const {
    if (instanceCount <= 0) return;
    vk::DrawArrays(Record(m_pNativeCommandBuffer), primitive, first, count, baseInstance, instanceCount);
}

void CommandBuffer::DrawIndexed(PrimitiveTopology topology, IndexFormat indexFormat, const GpuAddress& indexBufferAddress, s32 indexCount,
                                s32 instanceCount, s32 baseVertex, s32 baseInstance) const {
    DrawElements(ToDrawPrimitive(topology), ToIndexType(indexFormat), indexBufferAddress.GetValue(), indexCount, instanceCount,
                 baseVertex, baseInstance);
}

void CommandBuffer::DrawElements(DrawPrimitive primitive, IndexType indexType, u64 indexAddress, s32 indexCount, s32 instanceCount,
                                 s32 baseVertex, s32 baseInstance) const {
    if (instanceCount <= 0) return;
    vk::DrawElements(Record(m_pNativeCommandBuffer), primitive,
                      indexType, indexCount, baseVertex, baseInstance, instanceCount, indexAddress);
}

void CommandBuffer::DrawElements(DrawPrimitive primitive, IndexType indexType, u64 indexAddress, s32 indexCount) const {
    vk::DrawElements(Record(m_pNativeCommandBuffer), primitive, indexType,
                      indexCount, 0, 0, 1, indexAddress);
}

void CommandBuffer::DrawElementsIndirect(PrimitiveTopology topology, IndexFormat indexFormat, const GpuAddress& indexAddress,
                                         const GpuAddress& indirectAddress) const {
    DrawElementsIndirect(ToDrawPrimitive(topology), ToIndexType(indexFormat), indexAddress.GetValue(), indirectAddress.GetValue());
}

void CommandBuffer::DrawElementsIndirect(DrawPrimitive primitive, IndexType indexType, u64 indexAddress, u64 indirectAddress) const {
    vk::DrawElementsIndirect(Record(m_pNativeCommandBuffer), primitive, indexType, indexAddress, indirectAddress);
}

void CommandBuffer::DrawMeshTasks(u32 first, u32 count) const {
    vk::DrawMeshTasks(Record(m_pNativeCommandBuffer), static_cast<s32>(first), static_cast<s32>(count));
}

void CommandBuffer::DrawMeshTasksIndirect(u64 indirectAddress) const {
    vk::DrawMeshTasksIndirect(Record(m_pNativeCommandBuffer), indirectAddress);
}

void CommandBuffer::Dispatch(s32 groupCountX, s32 groupCountY, s32 groupCountZ) const {
    vk::DispatchCompute(Record(m_pNativeCommandBuffer), groupCountX, groupCountY, groupCountZ);
}

void CommandBuffer::DispatchIndirect(u64 indirectAddress) const {
    vk::DispatchComputeIndirect(Record(m_pNativeCommandBuffer), indirectAddress);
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
    vk::CopyTextureToTexture(Record(m_pNativeCommandBuffer), ToRenderer(pFrom), ToRenderer(pFromView), ToRenderer(pFromRegion),
                                ToRenderer(pTo), ToRenderer(pToView), ToRenderer(pToRegion), static_cast<s32>(flags));
}

void CommandBuffer::CopyTextureToBuffer(const NvnTextureObject* pFrom, const NvnTextureViewObject* pFromView, const CopyRegion* pFromRegion,
                                        u64 toAddress, u32 flags) const {
    vk::CopyTextureToBuffer(Record(m_pNativeCommandBuffer), ToRenderer(pFrom), ToRenderer(pFromView), ToRenderer(pFromRegion),
                               toAddress, static_cast<s32>(flags));
}

void CommandBuffer::CopyBufferToTexture(u64 fromAddress, const NvnTextureObject* pTo, const NvnTextureViewObject* pToView,
                                        const CopyRegion* pToRegion, u32 flags) const {
    vk::CopyBufferToTexture(Record(m_pNativeCommandBuffer), fromAddress, ToRenderer(pTo), ToRenderer(pToView),
                               ToRenderer(pToRegion), static_cast<s32>(flags));
}

void CommandBuffer::ClearColor(s32 index, const f32* pColor, u32 mask) const {
    vk::ClearColor(Record(m_pNativeCommandBuffer), index, pColor, static_cast<s32>(mask));
}

void CommandBuffer::ClearDepthStencil(f32 depth, u32 depthMask, s32 stencil, u32 stencilMask) const {
    vk::ClearDepthStencil(Record(m_pNativeCommandBuffer), depth, static_cast<u8>(depthMask) != 0, stencil, static_cast<s32>(stencilMask));
}

void CommandBuffer::ClearTexture(const NvnTextureObject* pTexture, const NvnTextureViewObject* pView, const CopyRegion* pRegion,
                                 const f32* pColor, u32 mask) const {
    vk::ClearTexture(Record(m_pNativeCommandBuffer), ToRenderer(pTexture), ToRenderer(pView), ToRenderer(pRegion), pColor,
                      static_cast<s32>(mask));
}

void CommandBuffer::ClearBuffer(u64 address, u64 size, u32 value) const {
    vk::ClearBuffer(Record(m_pNativeCommandBuffer), address, size, value);
}

void CommandBuffer::UpdateUniformBuffer(u64 address, u64, s64 offset, u64 dataSize, const void* pData) const {
    constexpr u64 kMaxSize = 0x10000;
    if (dataSize > kMaxSize) engine::Fatal("gfx: UpdateUniformBuffer of more than 64 KiB");
    vk::UpdateUniformBuffer(Record(m_pNativeCommandBuffer), address + static_cast<u64>(offset), dataSize, pData);
}

// ---- Barriers, events, counters

void CommandBuffer::Barrier(u32 bits) const { vk::Barrier(Record(m_pNativeCommandBuffer), bits); }

void CommandBuffer::SignalEvent(Event& event, u32 value) const {
    vk::SignalEvent(Record(m_pNativeCommandBuffer), ToRenderer(event), value);
}

void CommandBuffer::WaitEvent(Event& event, u32 value) const {
    vk::WaitEvent(Record(m_pNativeCommandBuffer), ToRenderer(event), value);
}

void CommandBuffer::ResetCounter() const { ResetCounter(CounterType::SamplesPassed); }
void CommandBuffer::ResetCounter(CounterType type) const { vk::ResetCounter(Record(m_pNativeCommandBuffer), type); }
void CommandBuffer::ReportCounter(u64 address) const { ReportCounter(CounterType::SamplesPassed, address); }
void CommandBuffer::ReportCounter(CounterType type, u64 address) const {
    vk::ReportCounter(Record(m_pNativeCommandBuffer), type, address);
}
void CommandBuffer::ReportValue(u32, u64) const { engine::Fatal("gfx: ReportValue is not implemented"); }

void CommandBuffer::BeginQuery(QueryTarget target) const {
    CounterType type;
    if (!ToCounterType(target, &type)) return;
    ResetCounter(type);
}

void CommandBuffer::EndQuery(const GpuAddress& address, QueryTarget target) const {
    CounterType type;
    if (!ToCounterType(target, &type)) return;
    ReportCounter(type, address.GetValue());
}

void CommandBuffer::WriteTimestamp(const GpuAddress& address) const {
    ReportCounter(CounterType::Timestamp, address.GetValue());
}

void CommandBuffer::DrawIndexedOfGame(PrimitiveTopology topology, IndexFormat indexFormat, const GpuAddress& indexBufferAddress,
                                      s32 indexCount, s32 baseVertex, s32 instanceCount, s32 baseInstance) const {
    DrawIndexed(topology, indexFormat, indexBufferAddress, indexCount, instanceCount, baseVertex, baseInstance);
}

}  // namespace nn::gfx
