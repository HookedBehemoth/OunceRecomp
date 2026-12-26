#include "gsys/gsys_GBufferDraw.h"
#include "nn/util/util_MinMax.h"

#include <algorithm>
#include <iterator>

#include "agl/agl_DepthBufferDraw.h"
#include "agl/agl_DrawRecord.h"
#include "agl/agl_OcclusionDepth.h"
#include "agl/agl_RecordSampler.h"
#include "agl/agl_RecordTexture.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_ScenePhaseParts.h"
#include "gsys/gsys_SystemPrograms.h"

namespace gsys {

namespace {

using engine::TexturePlace;

constexpr s32 kChannel_Emission = 3;   // it is the scene's color

struct ChannelTexture {
    const char* pName;
    TexturePlace place;
    s32 viewSlot;   // of the view's textures
};
constexpr ChannelTexture kChannelTextures[RenderTargetFormat::ChannelCount] = {
    {"GBuffer(Albedo)", TexturePlace::GBufferDrawnAlbedo, 9},
    {"GBuffer(Normal)", TexturePlace::GBufferDrawnNormal, 10},
    {"GBuffer(MaterialID)", TexturePlace::GBufferDrawnMaterialId, 12},
    {"GBuffer(Emission)", TexturePlace::GBufferDrawnEmission, 11},
    {"GBuffer(Shadow)", TexturePlace::GBufferDrawnShadow, 13}};

agl::RenderTarget& GetTarget(RenderTargetChannel& channel) { return channel.colorTarget; }
bool HasChannel(const GBufferSet& set, s32 channel) { return ((set.channelMask >> channel) & 1u) != 0; }

void SetBounds(agl::Viewport& viewport, f32 width, f32 height) {
    constexpr u32 kModeCount = 6;
    if (static_cast<u32>(viewport.bounds.mode) >= kModeCount) return;
    const agl::ViewportBounds bounds = agl::CalcViewportBounds(width, height, viewport.bounds.mode);
    viewport.bounds.x0 = bounds.x0;
    viewport.bounds.y0 = bounds.y0;
    viewport.bounds.x1 = bounds.x1;
    viewport.bounds.y1 = bounds.y1;
}

void SetSize(GBufferSet& set, const agl::RenderBuffer& target, f32 width, f32 height) {
    set.buffer.SetVirtualSize(target.GetVirtualWidth(), target.GetVirtualHeight());
    set.buffer.SetPhysicalArea(nn::util::Min(width, 0.0f), nn::util::Min(height, 0.0f), nn::util::Max(width, 0.0f), nn::util::Max(height, 0.0f));
    SetBounds(set.viewport, target.GetVirtualWidth(), target.GetVirtualHeight());
}

void MakeChannelTexture(GBufferTexture& texture, RenderTargetChannel& channel, s32 index, agl::DrawHolder& holder, u32 width, u32 height) {
    agl::DynamicTextureDesc desc;
    desc.pName = kChannelTextures[index].pName;
    desc.format = static_cast<agl::TextureFormat>(channel.value);
    desc.width = width;
    desc.height = height;
    agl::DynamicTexture& made = agl::record::AllocateTexture(holder, desc, kChannelTextures[index].place);
    texture.pTexture = &made;
    texture.sampler.Show(made);
    agl::record::SetTargetTexture(GetTarget(channel), made);
}

struct MaterialIdTexture {
    const char* pName;
    TexturePlace place;
};
constexpr MaterialIdTexture kMaterialIdTextures[] = {{"MaterialId", TexturePlace::MaterialIdDepth},
                                                     {"MaterialId(PreOpa)", TexturePlace::MaterialIdDepthPreOpa},
                                                     {"MaterialId(PreXlu)", TexturePlace::MaterialIdDepthPreXlu},
                                                     {"MaterialId(User)", TexturePlace::MaterialIdDepthUser}};

/// The material ID depth's program's options
enum MaterialIdOption : u32 {
    MaterialIdOption_Kind = 0,
    MaterialIdOption_Enabled = 1,
    MaterialIdOption_Flag = 2,
    MaterialIdOption_TileBlock = 3,   // 1: the tile block, 2: its first draw
    MaterialIdOption_Channel = 5,
};

/// The program bound with the merge block and the format's storage block
void BindMaterialIdProgram(const RenderTargetFormat& format, agl::DrawHolder& holder, const agl::ShaderProgram& program) {
    agl::record::BindProgram(program, holder);
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlockAt(format.mergeBlock, holder, program.pUniformLocations[0].location, 0);
    const agl::ShaderStorageBlock* pTiles = format.pTileBlock;
    const bool usesTiles = NN_UTIL_HAS_ANY(format.flags, RenderTargetFormatFlag::TileBlock);
    agl::record::ResolveProgram(program.state.lock, program);
    const agl::ShaderStorageBlock& block = pTiles != nullptr && usesTiles ? *pTiles : format.ownBlock;
    agl::record::BindBlock(block, holder, program.pStorageLocations[0].location, 0);
}

void DrawShape(agl::DrawHolder& holder, u32 instances) {
    const agl::VertexArray& shape = agl::record::GetShapeVertexArrays().quadPositions;
    agl::record::BindVertexStates(shape, holder);
    agl::record::BindVertexBuffers(shape, holder);
    const agl::IndexStream& mesh = agl::record::GetShapeMeshes().quad.triangles;
    agl::record::DrawIndices(mesh, holder, mesh.primitive, instances);
}

}  // namespace

void RenderTargetFormat::DrawMaterialIdDepth(agl::DrawHolder& holder, s32 setIndex, MaterialIdDepth kind) {
    constexpr u8 kComponentOne = 1;   // (the swizzle of the alpha)
    const u32 kindIndex = nn::util::ToUnderlying(kind);
    GBufferSet& set = setIndex == 0 ? drawn : merged;
    agl::RenderBuffer& buffer = set.buffer;
    const f32* pArea = buffer.GetPhysicalArea();
    const u32 width = static_cast<u32>(pArea[2] - pArea[0]);
    const u32 height = static_cast<u32>(pArea[3] - pArea[1]);

    // the texture kept while the buffer's size stays
    bool isKept = false;
    if (pMaterialIdTexture != nullptr) {
        const agl::DynamicTextureShape& shape = pMaterialIdTexture->shape;
        isKept = shape.GetShownWidth() == width && shape.GetShownHeight() == height;
        if (!isKept) agl::record::FreeTexture(pMaterialIdTexture);
    }
    if (pMaterialIdTexture == nullptr) {
        agl::DynamicTextureDesc desc;
        desc.pName = kMaterialIdTextures[kindIndex].pName;
        desc.format = agl::TextureFormat::D16_Unorm;
        desc.width = width;
        desc.height = height;
        pMaterialIdTexture = &agl::record::AllocateTexture(holder, desc, kMaterialIdTextures[kindIndex].place);
        agl::record::SetTargetTexture(materialIdTarget, agl::record::GetShown(*pMaterialIdTexture));
    }
    buffer.SetRenderTargetDepth(&materialIdTarget);
    agl::record::SetViewport(set.viewport, holder, buffer);
    const bool hasTiles = pTileBlock != nullptr && NN_UTIL_HAS_ANY(flags, RenderTargetFormatFlag::TileBlock);
    if (hasTiles) {
        agl::ShaderStorageBlock::BarrierOption option;
        option.flags = agl::ShaderStorageBlock::BarrierFlag_Shader;
        agl::record::Barrier(*pTileBlock, holder, option);
    }
    const bool isHalf = NN_UTIL_HAS_ANY(flags, RenderTargetFormatFlag::HalfDepthClear);
    const bool drawsFirst = hasTiles && !isHalf && !isKept;
    agl::RenderBufferClearValues values;
    for (f32(&clear)[4] : values.colors) clear[3] = 1.0f;
    values.depth = isHalf ? 0.5f : 1.0f;
    const u32 cleared = isKept ? 0u : agl::RenderBufferClearFlag::kDepth;
    agl::record::SetUpTargets(buffer, holder, set.viewport, cleared, cleared, values);

    // the variation of the kind and the kind's channel
    const agl::ShaderProgramVariations& programs = GetSystemProgramVariations(SystemProgram::MaterialIdDepth);
    const MergeColor& config = mergeColors[kindIndex];
    u32 variation = kindIndex * programs.GetOptionStride(MaterialIdOption_Kind);
    if (config.enabled != 0xff) variation += programs.GetOptionStride(MaterialIdOption_Enabled);
    if ((config.flags & 1) != 0) variation += programs.GetOptionStride(MaterialIdOption_Flag);
    if (hasTiles) variation += programs.GetOptionStride(MaterialIdOption_TileBlock);
    variation += programs.GetOptionStride(MaterialIdOption_Channel) * config.channel;

    agl::DrawState state;
    agl::record::Initialize(state);
    state.colorMask = 0;
    state.flags = 0;
    state.depthTest = 1;
    state.depthWrite = 1;
    state.depthFunc = static_cast<u8>(nn::gfx::CompareFunc::Always);
    const u32 instances = hasTiles ? static_cast<u32>(mergeView.tileCounts[1] * mergeView.tileCounts[0]) : 1u;
    agl::record::Apply(state, holder);

    const u32 first = drawsFirst ? programs.GetOptionStride(MaterialIdOption_TileBlock) : 0u;
    const agl::ShaderProgram* pProgram = programs.GetVariation(variation + first);
    BindMaterialIdProgram(*this, holder, *pProgram);
    if (drawsFirst) {
        DrawShape(holder, instances);
        agl::record::Apply(state, holder);
        pProgram = pProgram->pVariations->GetVariation(variation);
        BindMaterialIdProgram(*this, holder, *pProgram);
    }

    // the channel's texture, its component in each colour
    agl::record::Sampler sampler(false);
    agl::TextureSampler& texture = sampler.Get();
    texture.Initialize(drawn.textures[config.channel].sampler);
    texture.SetFilter(0, 0, 0);
    texture.viewSwizzle[0] = config.component;
    texture.viewSwizzle[1] = config.component;
    texture.viewSwizzle[2] = config.component;
    texture.viewSwizzle[3] = kComponentOne;
    texture.flags |= agl::TextureSampler::Flag_Swizzle;
    texture.dirty |= agl::TextureSampler::Dirty_Texture;
    agl::record::BindTexture(*pProgram, holder, config.channel, texture);
    DrawShape(holder, instances);
    buffer.UnbindFrame(holder);
}

bool BeginGBuffer(RenderTargetFormat& format, agl::DrawHolder& holder, agl::RenderBuffer& target) {
    const f32* pArea = target.GetPhysicalArea();
    const f32 width = pArea[2] - pArea[0];
    const f32 height = pArea[3] - pArea[1];
    GBufferSet& drawn = format.drawn;
    auto& depthTarget = format.depthTarget;
    auto& colorTarget = format.colorTarget;
    drawn.buffer.SetRenderTargetDepth(&depthTarget);
    SetSize(drawn, target, width, height);
    SetSize(format.merged, target, width * 0.5f, height * 0.5f);

    agl::record::ShownTexture& color = agl::record::GetShown(*target.GetRenderTargetColor(0));
    agl::record::SetTargetTexture(depthTarget, agl::record::GetShown(*target.GetRenderTargetDepth()));
    agl::record::SetTargetTexture(colorTarget, color);
    if (((drawn.channelMask | format.merged.channelMask) & RenderTargetFormat::AllChannels) == 0) return false;

    agl::RenderBufferClearValues values;
    for (f32(&clear)[4] : values.colors) clear[3] = 1.0f;
    values.depth = 1.0f;
    u32 newTargets = 0;
    u32 clearedTargets = 0;
    for (s32 c = 0; c < RenderTargetFormat::ChannelCount; ++c) {
        if (!HasChannel(drawn, c)) continue;
        RenderTargetChannel& channel = format.channels[c];
        GBufferTexture& texture = drawn.textures[c];
        if (c == kChannel_Emission) {
            texture.sampler.Show(color);
            agl::record::SetTargetTexture(GetTarget(channel), color);
        } else if (texture.pTexture == nullptr) {
            MakeChannelTexture(texture, channel, c, holder, static_cast<u32>(static_cast<s32>(width)), static_cast<u32>(static_cast<s32>(height)));
            newTargets |= 1u << channel.slot;
        }
        drawn.buffer.SetRenderTargetColor(channel.slot, &GetTarget(channel));
        if (NN_UTIL_HAS_ANY(channel.flags, RenderTargetChannelFlag::Clear)) {
            clearedTargets |= 1u << channel.slot;
            std::copy(std::begin(channel.clearColor), std::end(channel.clearColor), values.colors[channel.slot]);
        }
    }
    agl::record::SetViewport(drawn.viewport, holder, drawn.buffer);
    agl::record::SetUpTargets(drawn.buffer, holder, drawn.viewport, newTargets, clearedTargets, values);
    return true;
}

void BindGBuffer(RenderTargetFormat& format, agl::DrawHolder& holder) {
    agl::record::SetViewport(format.drawn.viewport, holder, format.drawn.buffer);
    agl::record::BeginTargets(format.drawn.buffer, holder, 0);
}

void SetGBufferTextures(const RenderTargetFormat& format, RmViewRecord& view) {
    for (s32 c = 0; c < RenderTargetFormat::ChannelCount; ++c) {
        const GBufferSet& set = HasChannel(format.drawn, c) ? format.drawn : format.merged;
        if (HasChannel(set, c)) view.SetTexture(kChannelTextures[c].viewSlot, &set.textures[c].sampler);
    }
}

void BindPreDeferred(RenderPipelineDeferred& deferred, agl::DrawHolder& holder, RmViewRecord& view, const u8*) {
    constexpr s32 kMergedSet = 1;
    const u8 viewSlot = view.viewSlot;
    RenderTargetFormat& format = *deferred.pPassConfig->GetEntry(viewSlot).pFormat;
    format.DrawMaterialIdDepth(holder, kMergedSet, MaterialIdDepth::PreOpa);
    agl::RenderTargetDepth& target = GetPipelineOfDeferred(deferred).pShading->GetRecord(viewSlot).materialIdTarget;
    target.Show(*format.pMaterialIdTexture, target.level, target.layer);
}

// shading_set_bind. (shading_set_bind_before_xlu, which the game calls after the pre-deferred depth, is the same: it makes five
// names, "Diffuse(BeforeXlu)" and the like, that nothing reads)
void ShadingSet::Bind(agl::DrawHolder& holder, u32 viewSlot) const {
    agl::RenderBuffer& target = GetRecord(viewSlot).target;
    agl::record::BeginTargets(target, holder, nullptr, 0);
    agl::record::SetViewport(agl::record::MakeViewport(target), holder, target);
}

void ShadingSet::FreeTexture(u32 viewSlot, u32 index, bool atEnd) {
    constexpr u8 kAtEnd = 1u << 1;
    ShadingRecord& record = GetRecord(viewSlot);
    const ShadingRecordTexture bit = static_cast<ShadingRecordTexture>(1u << (index & 0x1f));
    if (!NN_UTIL_HAS_ANY(record.flags0, bit)) return;
    const TextureOptions& options = textureOptions[index];
    if (atEnd && (options.flags & kAtEnd) == 0) return;
    agl::record::FreeTexture(record.textures[index].pTexture);
    if (index == 0 && record.pLightPrePass != nullptr) {
        record.pLightPrePass->EndView(record.lightPrePassSlot);
        record.pLightPrePass = nullptr;
    }
    record.queueWord &= ~(0xfu << ((options.keySlot & 7) * 4));
    record.flags0 = record.flags0 & ~bit;
}

namespace {
/// The view's texture table slots of the shading record's textures, and the texture of each
constexpr struct {
    s32 slot;
    s32 texture;
} kShadingTextureSlots[] = {{4, 3}, {0x17, 4}, {6, 0}, {0xe, 5}, {0x12, 2}};
constexpr s32 kPreDeferredBPass = 0xb;
constexpr s32 kDeferredShadingPass = 0xe;

bool IsPassOn(const RmViewRecord& view, s32 pass) {
    return NN_UTIL_HAS_ANY(view.passes[pass].flags, RenderPassEntryFlag::On);
}

/// The shading set when the pre-deferred passes are on and it draws them
ShadingSet* GetPreDeferredShading(RenderPipelineDeferred& deferred) {
    RenderPipeline& pipeline = GetPipelineOfDeferred(deferred);
    if (deferred.pDeferredOptions->deferredOpaAlphamask != 1 || pipeline.preDeferredCount < 1) return nullptr;
    ShadingSet* pShading = pipeline.pShading;
    return pShading != nullptr && pShading->IsPreDeferred() ? pShading : nullptr;
}
}  // namespace

void ShadingSet::RestoreTextures(RmViewRecord& view) const {
    if (!IsPreDeferred() || !IsPassOn(view, kPreDeferredBPass)) return;
    for (const auto& shown : kShadingTextureSlots) view.RestoreTexture(shown.slot);
}

void ShadingSet::ShowTextures(RmViewRecord& view) const {
    if (!IsPreDeferred() || !IsPassOn(view, kPreDeferredBPass)) return;
    RestoreTextures(view);
    for (const auto& shown : kShadingTextureSlots) {
        gsys::scene::ShowMeanwhile(view, shown.slot, &GetRecord(view.viewSlot).textures[shown.texture].sampler);
    }
}

bool BeginDeferredShading(RenderPipelineDeferred& deferred, agl::DrawHolder& holder, RmViewRecord& view) {
    constexpr u32 kMaterialIdChannel = 1u << 2;
    if (!IsPassOn(view, kDeferredShadingPass)) return false;
    RenderTargetFormat& format = *deferred.pPassConfig->GetEntry(view.viewSlot).pFormat;
    GBufferSet& drawn = format.drawn;
    agl::RenderBuffer& buffer = drawn.buffer;
    buffer.SetRenderTargetDepth(nullptr);
    for (s32 i = 1; i < agl::RenderBuffer::ColorTargetCount; i++) buffer.SetRenderTargetColor(i, nullptr);
    buffer.SetRenderTargetColor(0, &format.colorTarget);
    if ((drawn.channelMask & kMaterialIdChannel) != 0) format.DrawMaterialIdDepth(holder, 0, MaterialIdDepth::Default);
    agl::record::SetViewport(drawn.viewport, holder, buffer);
    agl::record::BeginTargets(buffer, holder, &drawn.viewport, 0);
    view.pViewport = &buffer;
    if (ShadingSet* pShading = GetPreDeferredShading(deferred)) {
        if (NN_UTIL_HAS_ANY(pShading->GetRecord(view.viewSlot).flags, ShadingRecordFlag::NoVolumeMask)) pShading->ShowTextures(view);
    }
    return true;
}

void EndDeferredShading(RenderPipelineDeferred& deferred, agl::DrawHolder& holder, RmViewRecord& view) {
    RenderPassConfigEntry& entry = deferred.pPassConfig->GetEntry(view.viewSlot);
    RenderTargetFormat& format = *entry.pFormat;
    agl::record::PopTarget(format.drawn.buffer, holder);
    agl::record::FreeTexture(format.pMaterialIdTexture);
    view.pViewport = &entry.targetBuffer;
    ShadingSet* pShading = GetPreDeferredShading(deferred);
    if (pShading == nullptr || !NN_UTIL_HAS_ANY(pShading->GetRecord(view.viewSlot).flags, ShadingRecordFlag::NoVolumeMask)) return;
    pShading->RestoreTextures(view);
    for (u32 i = 0; i < ShadingTextureCount; i++) pShading->FreeTexture(view.viewSlot, i, true);
}

void FreeTargetsAtEffects(RenderPipelineDeferred& deferred, const RmViewRecord& view) {
    deferred.pPassConfig->FreeTargets(view.viewSlot, ViewTarget::Drawn | ViewTarget::Merged1);
    deferred.pPassConfig->GetEntry(view.viewSlot).pFormat->FreeTextures();
    ShadingSet* pShading = GetPreDeferredShading(deferred);
    if (pShading == nullptr) return;
    for (u32 i = 0; i < ShadingTextureCount; i++) pShading->FreeTexture(view.viewSlot, i, false);
}

void GBufferSet::FreeTexture(s32 channel) {
    agl::record::FreeTexture(textures[channel].pTexture);
    channelMask &= ~(1u << channel);
}

void RenderTargetFormat::FreeTextures() {
    for (s32 i = 0; i < GBufferSet::TextureCount; i++) drawn.FreeTexture(i);
    for (s32 i = 0; i < GBufferSet::TextureCount; i++) merged.FreeTexture(i);
}

void RenderPassConfig::FreeTargets(u32 viewSlot, ViewTarget targets) const {
    RenderPassConfigEntry& entry = GetEntry(viewSlot);
    agl::DepthBufferDraw& depth = agl::DepthBufferDraw::Get(entry.depthBuffer);
    const auto freeLinear = [&](u32 level) {
        agl::DepthLevel& size = depth.levels[level];
        agl::record::FreeTexture(size.kinds[agl::DepthLevel::Linear].pTexture);
        agl::record::FreeTexture(size.pRange);
    };
    entry.flags8 = entry.flags8 & ~static_cast<DepthSizeFlag>(targets);
    if (NN_UTIL_HAS_ANY(targets, ViewTarget::LinearFull)) {
        freeLinear(0);
        depth.FreeAdjust();
        entry.flags8 = entry.flags8 & ~DepthSizeFlag::Adjust;
    }
    if (NN_UTIL_HAS_ANY(targets, ViewTarget::LinearHalf)) freeLinear(1);
    if (NN_UTIL_HAS_ANY(targets, ViewTarget::RawHalf)) depth.ReleaseRaw(1);
    if (NN_UTIL_HAS_ANY(targets, ViewTarget::LinearQuarter)) freeLinear(2);
    if (NN_UTIL_HAS_ANY(targets, ViewTarget::RawQuarter)) depth.ReleaseRaw(2);
    if (NN_UTIL_HAS_ANY(targets, ViewTarget::HalfColor)) agl::record::FreeTexture(entry.pHalfColorTexture);
    if (NN_UTIL_HAS_ANY(targets, ViewTarget::Drawn0)) entry.pFormat->drawn.FreeTexture(0);
    if (NN_UTIL_HAS_ANY(targets, ViewTarget::Drawn1)) entry.pFormat->drawn.FreeTexture(1);
    if (NN_UTIL_HAS_ANY(targets, ViewTarget::Drawn2)) entry.pFormat->drawn.FreeTexture(2);
    if (NN_UTIL_HAS_ANY(targets, ViewTarget::Drawn3)) entry.pFormat->drawn.FreeTexture(3);
    if (NN_UTIL_HAS_ANY(targets, ViewTarget::Drawn4)) entry.pFormat->drawn.FreeTexture(4);
    if (NN_UTIL_HAS_ANY(targets, ViewTarget::Merged1)) entry.pFormat->merged.FreeTexture(1);
    if (NN_UTIL_HAS_ANY(targets, ViewTarget::Motion)) agl::record::FreeTexture(entry.pMotionTexture);
}

}  // namespace gsys
