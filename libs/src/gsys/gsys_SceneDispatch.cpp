#include "gsys/gsys_SceneDispatch.h"

#include <algorithm>

#include "agl/agl_RecordTexture.h"
#include "engine/engine_Calls.h"
#include "nvn/nvn_Procs.h"

namespace gsys {

namespace {

/// The system's texture that stands for a missing one
agl::TextureSampler& GetNoTexture() {
    struct Textures {
        u8 reserved00[0x18] = {};
        agl::TextureSampler* pBlack = nullptr;   // +0x18
    };
    static_assert(NN_OFFSETOF(Textures, pBlack) == 0x18);
    return *(**static_cast<Textures* const*>(engine::GetAddresses().pSystemTextures)).pBlack;
}

void WaitForTargets(agl::DrawHolder& holder) {
    constexpr u32 kTargetBarrier = 0x12;
    constexpr u32 kL2Cache = 0x100;
    const bool takesL2 = (agl::GetRenderManager().barrierFlags & agl::RenderManager::BarrierFlag_L2Cache) != 0;
    nvn::GetProcs().CommandBufferBarrier(holder.pCommands, takesL2 ? kTargetBarrier | kL2Cache : kTargetBarrier);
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
    if (pSource->isOn != 1 || (pSource->flags & 1) != 0) return GetNoTexture();
    return reinterpret_cast<agl::TextureSampler&>(pSource->pViews[view < pSource->viewCount ? view : 0u].sampler);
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
    nvn::GetProcs().TextureViewSetDefaults(&view);
    nvn::GetProcs().TextureViewSetLevels(&view, static_cast<s32>(level), 1);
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
        nvn::GetProcs().CommandBufferDispatchCompute(holder.pCommands, 1, 1, 1);
    }
}

void CopyTexture(agl::DrawHolder& holder, const agl::DynamicTexture& from, const agl::DynamicTexture& to) {
    const u32 levels = std::min(from.shape.levels, to.shape.levels);
    for (u32 level = 0; level < levels; ++level) {
        const u32 layers = std::min(GetLayerCount(from.shape, level), GetLayerCount(to.shape, level));
        for (u32 layer = 0; layer < layers; ++layer) {
            const Region fromRegion = GetRegion(from.shape, level, layer);
            const Region toRegion = GetRegion(to.shape, level, layer);
            const TextureView fromView = GetLevelView(level);
            const TextureView toView = GetLevelView(level);
            agl::RenderManager& manager = agl::GetRenderManager();
            nvn::GetProcs().CommandBufferCopyTextureToTexture(holder.pCommands, manager.GetTexture(from.textureId).pNvnTexture, &fromView,
                                                              &fromRegion, manager.GetTexture(to.textureId).pNvnTexture, &toView, &toRegion, 0);
        }
    }
}

}  // namespace gsys
