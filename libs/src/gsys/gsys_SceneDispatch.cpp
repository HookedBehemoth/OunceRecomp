#include "gsys/gsys_SceneDispatch.h"

#include <algorithm>

#include "agl/agl_RecordSampler.h"
#include "agl/agl_RecordTexture.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_JobRecord.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_Texture.h"

namespace gsys {

namespace {

template <typename T>
T& GetObject(const void* pAddress) { return **static_cast<T* const*>(pAddress); }

/// The system's textures that stand for missing ones (their first part)
struct SystemTextures {
    u8 reserved00[0x18] = {};
    agl::TextureSampler* pBlack = nullptr;          // +0x18
    u8 reserved20[0x20] = {};
    agl::TextureSampler* pNoSourceTexture = nullptr;   // +0x40
};
static_assert(NN_OFFSETOF(SystemTextures, pBlack) == 0x18);
static_assert(NN_OFFSETOF(SystemTextures, pNoSourceTexture) == 0x40);

SystemTextures& GetSystemTextures() { return GetObject<SystemTextures>(engine::GetAddresses().pSystemTextures); }
agl::TextureSampler& GetNoTexture() { return *GetSystemTextures().pBlack; }

/// The cameras of a view, each with its uniform block (the view's first part)
struct ViewCameras {
    static constexpr u8 Flag_Used = 1u << 0;

    struct Entry {
        u8 reserved000[0x3e0] = {};
        u8 block[0x46a - 0x3e0] = {};   // +0x3e0: a uniform block
        u8 flags = 0;                   // +0x46a
        u8 reserved46b[0x480 - 0x46b] = {};
    };
    static_assert(NN_OFFSETOF(Entry, flags) == 0x46a);
    static_assert(sizeof(Entry) == 0x480);

    u8 reserved00[0x10] = {};
    u32 count = 0;               // +0x10
    u8 reserved14[4] = {};
    Entry* pEntries = nullptr;   // +0x18

    Entry& Get(u32 index) const { return pEntries[index < count ? index : 0u]; }
};
static_assert(NN_OFFSETOF(ViewCameras, pEntries) == 0x18);

/// A view's system texture
agl::TextureSampler& GetViewTexture(const RmViewRecord& view, s32 slot) {
    return reinterpret_cast<agl::TextureSampler&>(*reinterpret_cast<const agl::SystemTextureTable&>(view).pSamplers[slot]);
}

void BindUniforms(agl::DrawHolder& holder, const agl::ShaderProgram& program, const agl::UniformBlock& block, u32 slot) {
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlock(holder, block, program.GetUniformBlockLocation(slot), 0);
}

void BindEnvironment(agl::DrawHolder& holder, const agl::ShaderProgram& program, RmViewRecord& view, u32 slot) {
    JobEnvBlock& env = *reinterpret_cast<JobPass&>(view).pEnvs;
    if (__atomic_fetch_or(&env.written, 1u, __ATOMIC_ACQ_REL) == 0) view.WriteEnvBlock(0);
    BindUniforms(holder, program, env.block, slot);
}

void WaitForTargets(agl::DrawHolder& holder) {
    constexpr u32 kTargetBarrier = 0x12;
    constexpr u32 kL2Cache = 0x100;
    const bool takesL2 = (agl::GetRenderManager().barrierFlags & agl::RenderManager::BarrierFlag_L2Cache) != 0;
    nn::gfx::CommandBuffer(holder.pCommands).Barrier(takesL2 ? kTargetBarrier | kL2Cache : kTargetBarrier);
}

agl::TextureSampler& GetTexture(const SceneDispatchSource* pSource, agl::DrawHolder& holder, const RenderPassConfig& config, u32 view) {
    if (pSource == nullptr) {
        RenderPassConfigEntry& entry = config.GetEntry(view);
        const auto& buffer = reinterpret_cast<const agl::RenderBuffer&>(entry.reducedBuffer);
        bool hasTarget = buffer.GetRenderTargetDepth() != nullptr;
        for (s32 i = 0; i < agl::RenderBuffer::ColorTargetCount; ++i) hasTarget |= buffer.GetRenderTargetColor(i) != nullptr;
        if (hasTarget) WaitForTargets(holder);
        return reinterpret_cast<agl::TextureSampler&>(entry.reducedTexture);
    }
    if (!pSource->IsOn()) return GetNoTexture();
    return reinterpret_cast<agl::TextureSampler&>(pSource->GetView(view).sampler);
}

/// An NVNcopyRegion
struct Region {
    s32 x = 0;
    s32 y = 0;
    s32 z = 0;
    s32 width = 0;
    s32 height = 0;
    s32 depth = 1;
};

struct TextureView {
    u8 storage[0x10] = {};
};

u32 GetLayerCount(const agl::DynamicTextureShape& shape, u32 level) {
    using Shape = agl::DynamicTextureShape;
    const bool hasLayers = shape.type == Shape::Type_2dArray || shape.type == Shape::Type_2dMultisampleArray ||
                           shape.type == Shape::Type_Cube || shape.type == Shape::Type_CubeArray;
    return std::max<u32>(static_cast<u32>(shape.depth) >> level, hasLayers ? shape.depth : 1);
}

Region GetRegion(const agl::DynamicTextureShape& shape, u32 level, u32 layer) {
    Region region;
    region.z = static_cast<s32>(layer);
    region.width = std::max<s32>(shape.width >> level, 1);
    const s32 least = shape.type == agl::DynamicTextureShape::Type_1dArray ? shape.height : 1;
    region.height = std::max<s32>(shape.height >> level, least);
    return region;
}

TextureView GetLevelView(u32 level) {
    TextureView view;
    nn::gfx::TextureView::SetDefaults(&view);
    nn::gfx::TextureView::SetLevels(&view, static_cast<s32>(level), 1);
    return view;
}

}  // namespace

void SceneDispatch::Dispatch(agl::DrawHolder& holder, const RenderPassConfig& config) {
    for (u32 i = 0; i < viewCount; ++i) {
        agl::TextureSampler& texture = GetTexture(pSource, holder, config, i);
        const agl::ShaderProgram& program = *pProgram->pVariations->pDefault;
        agl::record::BindProgram(holder, program);
        agl::record::BindTexture(holder, program, 0, texture);
        agl::record::ResolveProgram(program.state.lock, program);
        const View& view = pViews[i];
        agl::record::BindBlock(holder, reinterpret_cast<const agl::UniformBlock&>(view.uniforms), program.pUniformLocations[0].location, 0);
        agl::record::ResolveProgram(program.state.lock, program);
        agl::record::BindBlock(holder, reinterpret_cast<const agl::UniformBlock&>(view.storage), program.pStorageLocations[0].location, 0);
        nn::gfx::CommandBuffer(holder.pCommands).Dispatch(1, 1, 1);
    }
}

void SceneDispatchSource::Draw(agl::DrawHolder& holder, u32 viewSlot, RmViewRecord& view) const {
    // The view's system textures the program reads, and the program's slots
    constexpr s32 kTexture_Color = 20;
    constexpr s32 kTexture_Depth = 18;
    constexpr u32 kSlot_Color = 6;
    constexpr u32 kSlot_Depth = 10;
    constexpr u32 kSlot_Source = 9;
    constexpr u32 kSlot_SourceB = 8;
    constexpr u32 kSlot_SourceC = 3;
    constexpr u32 kBlock_Camera = 0;
    constexpr u32 kBlock_Environment = 1;
    constexpr u32 kCamera = 1;
    constexpr u32 kProgram = 1;
    if (!IsOn()) return;
    View& source = GetView(viewSlot);
    const auto copy = [](agl::TextureSampler& sampler) -> const agl::TextureSamplerData& {
        return reinterpret_cast<const agl::TextureSamplerData&>(sampler);
    };
    agl::record::Sampler color(copy(GetViewTexture(view, kTexture_Color)));
    agl::TextureSampler& sourceC = reinterpret_cast<agl::TextureSampler&>(source.samplerC);
    agl::record::Sampler third(copy(source.pTextureB != nullptr ? sourceC : *GetSystemTextures().pNoSourceTexture));
    agl::record::Sampler depth(copy(GetViewTexture(view, kTexture_Depth)));
    color.SetNearest();
    third.SetNearest();
    depth.SetNearest();

    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags &= ~1u;
    agl::record::Apply(holder, state);
    const agl::ShaderProgramVariations& variations = *pProgram->pVariations;
    const agl::ShaderProgram& program = variations.pPrograms[variations.count > kProgram ? kProgram : 0u];
    agl::record::BindProgram(holder, program);
    ViewCameras::Entry& camera = reinterpret_cast<ViewCameras&>(view).Get(kCamera);
    camera.flags |= ViewCameras::Flag_Used;
    BindUniforms(holder, program, reinterpret_cast<const agl::UniformBlock&>(camera.block), kBlock_Camera);
    BindEnvironment(holder, program, view, kBlock_Environment);

    agl::record::BindTexture(holder, program, kSlot_Color, color.Get());
    agl::record::BindTexture(holder, program, 7, GetViewTexture(view, 21));
    agl::record::BindTexture(holder, program, 0, GetViewTexture(view, 11));
    agl::record::BindTexture(holder, program, 1, GetViewTexture(view, 2));
    agl::record::BindTexture(holder, program, kSlot_Source, reinterpret_cast<agl::TextureSampler&>(source.sampler));
    agl::record::BindTexture(holder, program, kSlot_SourceB, reinterpret_cast<agl::TextureSampler&>(source.samplerB));
    agl::record::BindTexture(holder, program, kSlot_SourceC, third.Get());
    agl::record::BindTexture(holder, program, 4, GetViewTexture(view, 9));
    agl::record::BindTexture(holder, program, 5, GetViewTexture(view, 24));
    agl::record::BindTexture(holder, program, 2, GetViewTexture(view, 27));
    agl::record::BindTexture(holder, program, kSlot_Depth, depth.Get());

    const auto& arrays = GetObject<agl::PrimitiveShapeVertexArrays>(engine::GetAddresses().pPrimitiveVertexArrays).screenQuad;
    agl::record::BindVertexStates(holder, arrays);
    agl::record::BindVertexBuffers(holder, arrays);
    const auto& meshes = GetObject<agl::PrimitiveShapeMeshes>(engine::GetAddresses().pPrimitiveMeshes);
    const auto& quad = reinterpret_cast<const agl::IndexStream&>(meshes.screenQuad);
    agl::record::DrawIndices(holder, quad, quad.primitive, 1);
    agl::record::FreeTexture(source.pTextureA);
    agl::record::FreeTexture(source.pTextureB);
}

void SceneDispatchSource::DrawReduced(agl::DrawHolder& holder, u32 viewSlot, RmViewRecord& view) const {
    constexpr s32 kTexture_Color = 20;
    constexpr s32 kTexture_21 = 21;
    constexpr u32 kSlot_Color = 6;
    constexpr u32 kSlot_21 = 7;
    constexpr u32 kSlot_Reduced = 8;
    constexpr u32 kBlock_Camera = 0;
    constexpr u32 kCamera = 1;
    constexpr u32 kProgram = 2;
    constexpr u8 kBlend_One = 2;
    constexpr u8 kBlend_SourceAlpha = 5;
    if (!IsOn()) return;
    View& source = GetView(viewSlot);
    if (source.pTextureC == nullptr) return;
    agl::record::Sampler color(reinterpret_cast<const agl::TextureSamplerData&>(GetViewTexture(view, kTexture_Color)));
    color.SetNearest();

    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags |= 1u;
    state.blend[0].srcColor = kBlend_One;
    state.blend[0].dstColor = kBlend_SourceAlpha;
    agl::record::Apply(holder, state);
    const agl::ShaderProgramVariations& variations = *pProgram->pVariations;
    const agl::ShaderProgram& program = variations.pPrograms[variations.count > kProgram ? kProgram : 0u];
    agl::record::BindProgram(holder, program);
    ViewCameras::Entry& camera = reinterpret_cast<ViewCameras&>(view).Get(kCamera);
    camera.flags |= ViewCameras::Flag_Used;
    BindUniforms(holder, program, reinterpret_cast<const agl::UniformBlock&>(camera.block), kBlock_Camera);
    agl::record::BindTexture(holder, program, kSlot_Color, color.Get());
    agl::record::BindTexture(holder, program, kSlot_21, GetViewTexture(view, kTexture_21));
    agl::record::BindTexture(holder, program, kSlot_Reduced, reinterpret_cast<agl::TextureSampler&>(source.samplerD));

    const auto& arrays = GetObject<agl::PrimitiveShapeVertexArrays>(engine::GetAddresses().pPrimitiveVertexArrays).screenQuad;
    agl::record::BindVertexStates(holder, arrays);
    agl::record::BindVertexBuffers(holder, arrays);
    const auto& meshes = GetObject<agl::PrimitiveShapeMeshes>(engine::GetAddresses().pPrimitiveMeshes);
    const auto& quad = reinterpret_cast<const agl::IndexStream&>(meshes.screenQuad);
    agl::record::DrawIndices(holder, quad, quad.primitive, 1);
}

void CopyTexture(agl::DrawHolder& holder, const agl::DynamicTexture& from, const agl::DynamicTexture& to, u32 level, u32 layer,
                 u32 barrierBits) {
    const Region fromRegion = GetRegion(from.shape, level, layer);
    const Region toRegion = GetRegion(to.shape, level, layer);
    const TextureView fromView = GetLevelView(level);
    const TextureView toView = GetLevelView(level);
    agl::RenderManager& manager = agl::GetRenderManager();
    nn::gfx::CommandBuffer cmd(holder.pCommands);
    if (barrierBits != 0) cmd.Barrier(barrierBits);
    cmd.CopyTextureToTexture(manager.GetTexture(from.textureId).pNvnTexture, &fromView,
                             reinterpret_cast<const nn::gfx::CopyRegion*>(&fromRegion),
                             manager.GetTexture(to.textureId).pNvnTexture, &toView,
                             reinterpret_cast<const nn::gfx::CopyRegion*>(&toRegion), 0);
    if (barrierBits != 0) cmd.Barrier(barrierBits);
}

void CopyTexture(agl::DrawHolder& holder, const agl::DynamicTexture& from, const agl::DynamicTexture& to) {
    const u32 levels = std::min(from.shape.levels, to.shape.levels);
    for (u32 level = 0; level < levels; ++level) {
        const u32 layers = std::min(GetLayerCount(from.shape, level), GetLayerCount(to.shape, level));
        for (u32 layer = 0; layer < layers; ++layer) {
            CopyTexture(holder, from, to, level, layer);
        }
    }
}

}  // namespace gsys
