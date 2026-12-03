#include "gsys/gsys_GBufferMerge.h"

#include "agl/agl_DepthBufferDraw.h"
#include "agl/agl_DrawRecord.h"
#include "agl/agl_RecordTexture.h"
#include "engine/engine_Calls.h"
#include "nvn/nvn_Procs.h"

namespace gsys {

namespace {

using engine::TexturePlace;

struct ChannelTexture {
    const char* pName;
    TexturePlace place;
};
constexpr ChannelTexture kChannelTextures[RenderTargetFormat::ChannelCount] = {{"GBuffer(Albedo)", TexturePlace::GBufferAlbedo},
                                                                               {"GBuffer(Normal)", TexturePlace::GBufferNormal},
                                                                               {"GBuffer(MaterialID)", TexturePlace::GBufferMaterialId},
                                                                               {"GBuffer(Emission)", TexturePlace::GBufferEmission},
                                                                               {"GBuffer(Shadow)", TexturePlace::GBufferShadow}};
constexpr s32 kChannel_Shadow = 4;   // the program has no option for it

template <typename T>
T& GetObject(const void* pAddress) { return **static_cast<T* const*>(pAddress); }

/// The graphics programs of the whole system (their first part)
struct SystemPrograms {
    struct List {
        u8 reserved000[8] = {};
        const agl::ShaderProgramVariations* pGBufferMerge = nullptr;   // +0x008
    };
    static_assert(NN_OFFSETOF(List, pGBufferMerge) == 0x8);

    u8 reserved00[0x40] = {};
    const List* pList = nullptr;   // +0x40
};
static_assert(NN_OFFSETOF(SystemPrograms, pList) == 0x40);

const agl::ShaderProgramVariations& GetPrograms() {
    return *GetObject<SystemPrograms>(engine::GetAddresses().pSystemPrograms).pList->pGBufferMerge;
}

agl::RenderTargetColor& GetTarget(RenderTargetChannel& channel) {
    return reinterpret_cast<agl::RenderTargetColor&>(channel.colorTarget);
}

bool HasChannel(const GBufferSet& set, s32 channel) { return ((set.channelMask >> channel) & 1u) != 0; }

/// What was drawn into the set is finished before it is read (f_835b48f0)
void WaitForSet(const RenderTargetFormat& format, agl::DrawHolder& holder, const GBufferSet& set) {
    constexpr u32 kTargetsThenTextures = 0x12;
    constexpr u32 kL2Cache = 0x100;
    bool isDrawn = false;
    for (s32 c = 0; c < RenderTargetFormat::ChannelCount; ++c) {
        if (HasChannel(set, c) && set.buffer.GetRenderTargetColor(format.channels[c].slot) != nullptr) isDrawn = true;
    }
    if (!isDrawn) return;
    const bool takesL2 = (agl::GetRenderManager().barrierFlags & agl::RenderManager::BarrierFlag_L2Cache) != 0;
    nvn::GetProcs().CommandBufferBarrier(holder.pCommands, takesL2 ? kTargetsThenTextures | kL2Cache : kTargetsThenTextures);
}

void ClearTargets(agl::RenderBuffer& buffer) {
    for (s32 i = 0; i < agl::RenderBuffer::ColorTargetCount; ++i) buffer.SetRenderTargetColor(i, nullptr);
    buffer.SetRenderTargetDepth(nullptr);
}

/// A new texture for each channel of the merged set; the channels' targets draw into them
void PrepareTargets(RenderTargetFormat& format, agl::DrawHolder& holder) {
    GBufferSet& merged = format.merged;
    ClearTargets(merged.buffer);
    const f32* pArea = merged.buffer.GetPhysicalArea();
    for (s32 c = 0; c < RenderTargetFormat::ChannelCount; ++c) {
        if (!HasChannel(merged, c)) continue;
        agl::DynamicTextureDesc desc;
        desc.pName = kChannelTextures[c].pName;
        desc.format = format.drawn.textures[c].sampler.format;
        desc.width = static_cast<u32>(pArea[2] - pArea[0]);
        desc.height = static_cast<u32>(pArea[3] - pArea[1]);
        GBufferTexture& texture = merged.textures[c];
        agl::record::FreeTexture(texture.pTexture);
        agl::DynamicTexture& made = agl::record::AllocateTexture(holder, desc, kChannelTextures[c].place);
        texture.pTexture = &made;
        agl::RenderTargetColor& target = GetTarget(format.channels[c]);
        agl::record::SetTargetTexture(target, agl::record::GetShown(made));
        merged.buffer.SetRenderTargetColor(format.channels[c].slot, &target);
        agl::record::SetSamplerTexture(&texture.sampler, agl::record::GetShown(made));
    }
}

const agl::ShaderProgram& GetProgram(const GBufferSet& merged) {
    const agl::ShaderProgramVariations& programs = GetPrograms();
    u32 variation = 0;
    for (s32 c = 0; c < kChannel_Shadow; ++c) {
        if (HasChannel(merged, c)) variation += programs.GetOptionStride(c);
    }
    return *programs.GetVariation(variation);
}

void DrawMerge(RenderTargetFormat& format, agl::DrawHolder& holder) {
    constexpr u32 kAllChannels = ~0u;
    GBufferSet& merged = format.merged;
    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags = 0;
    state.colorMask = kAllChannels;

    const agl::ShaderProgram& program = GetProgram(merged);
    agl::record::BindProgram(holder, program);
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlock(holder, format.mergeBlock, program.pUniformLocations[0].location, 0);
    for (s32 c = 0; c < RenderTargetFormat::ChannelCount; ++c) {
        if (!HasChannel(merged, c)) continue;
        agl::record::BindTexture(holder, program, static_cast<u32>(c), reinterpret_cast<agl::TextureSampler&>(format.drawn.textures[c].sampler));
    }
    agl::record::SetViewport(holder, merged.viewport, merged.buffer);
    agl::record::BeginTargets(holder, merged.buffer, 0);
    agl::record::Apply(holder, state);

    const auto& quadArrays = GetObject<agl::PrimitiveShapeVertexArrays>(engine::GetAddresses().pPrimitiveVertexArrays).screenQuad;
    agl::record::BindVertexStates(holder, quadArrays);
    agl::record::BindVertexBuffers(holder, quadArrays);
    const auto& meshes = GetObject<agl::PrimitiveShapeMeshes>(engine::GetAddresses().pPrimitiveMeshes);
    const auto& quad = reinterpret_cast<const agl::IndexStream&>(meshes.screenQuad);
    agl::record::DrawIndices(holder, quad, quad.primitive, 1);
    agl::record::PopTarget(holder);
}

}  // namespace

void MergeGBuffer(RenderTargetFormat& format, agl::DrawHolder& holder) {
    if (format.merged.channelMask == 0) return;
    WaitForSet(format, holder, format.drawn);
    PrepareTargets(format, holder);
    DrawMerge(format, holder);
    WaitForSet(format, holder, format.merged);
    for (s32 c = 0; c < RenderTargetFormat::ChannelCount; ++c) {
        if (!HasChannel(format.merged, c)) continue;
        const void* pDrawn = format.drawn.textures[c].pTexture;
        agl::record::SetTargetTexture(GetTarget(format.channels[c]), agl::record::GetShown(*static_cast<const agl::DynamicTexture*>(pDrawn)));
    }
}

void DrawLinearDepthGrid(void* pDeferred, const DeferredOptions& options, RenderPassConfig& config, RenderTargetFormat& format,
                         agl::DrawHolder& holder, RmViewRecord& view) {
    MergeGBuffer(format, holder);
    // (the game's function also makes text for a debug view here, which nothing reads)
    DrawLateDepthGrid(pDeferred, options, config, holder, view);
}

void DrawLateDepthGrid(void* pDeferred, const DeferredOptions& options, RenderPassConfig& config, agl::DrawHolder& holder,
                       RmViewRecord& view) {
    constexpr s32 kPointDepthGrid = 4;
    if (options.depthGridAfterOpaque != 1) return;
    const engine::Calls& calls = engine::GetCalls();
    calls.linear_depth_steps(pDeferred, &holder, kPointDepthGrid, &view);
    agl::DepthBufferEx& depthBuffer = config.GetEntry(view.viewSlot).depthBuffer;
    auto& draw = agl::DepthBufferDraw::Get(depthBuffer);
    if (draw.IsGatherTranslated()) {
        draw.GatherGrid(holder);
    } else {
        calls.pass_occlusion_grid_gather(&depthBuffer, &holder);
    }
}

}  // namespace gsys
