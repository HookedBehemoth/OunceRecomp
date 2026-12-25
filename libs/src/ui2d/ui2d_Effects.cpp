#include "ui2d/ui2d_Effects.h"

#include "ui2d/ui2d_LayoutDrawer.h"

namespace ui2d {

namespace {

using nn::gfx::ShaderStage_Pixel;

constexpr s32 kProgram = 0;
constexpr s32 kTextureUnits[EffectShape::TextureCount] = {8, 9, 10, 13, 14, 15};
constexpr f32 kClear[4] = {};
constexpr u32 kPaneFlag_KeepsBetween = 1u << 23;

}  // namespace

void EffectShape::Bind(DrawState& state, const GraphicsResource& resource, s32 program, const nn::gfx::GpuAddress& viewAddress,
                       u32 bufferIndex) const {
    if (isReady != 1) return;
    nn::gfx::CommandBuffer& cmd = state.GetCommands();
    ppPrograms[program]->Bind(cmd);
    BindView(state, viewAddress);
    BindParams(state, params, bufferIndex);
    BindConstants(state, constants);
    for (s32 i = 0; i < TextureCount; ++i) {
        if (textures[i].IsValid()) cmd.SetTextureAndSampler(kTextureUnits[i], ShaderStage_Pixel, textures[i], resource.GetSampler(samplers[i]));
    }
    cmd.SetVertexState(&resource.vertexState);
}

bool Effects::TakeStep(EffectsFlag wantedFlag) {
    const bool isWanted = NN_UTIL_HAS_ANY(flags, wantedFlag);
    flags = NN_UTIL_HAS_ANY(flags, EffectsFlag::EveryFrame) ? flags | wantedFlag : flags & ~wantedFlag;
    return isWanted;
}

const nn::gfx::BlendState* Effects::GetLayerBlend(s32 layer, const GraphicsResource& resource) const {
    switch (GetLayerFlags(layer) >> LayerBlendShift & LayerBlendMask) {
    case 1: return &resource.blends[4];
    case 2: return &resource.blends[2];
    case 3: return &resource.blends[3];
    case 4: return pOwnBlend;
    default: return &resource.blends[0];
    }
}

void Effects::BindLayer(DrawState& state, const GraphicsResource& resource, const EffectShape& shape,
                        const nn::gfx::GpuAddress& viewAddress, u32 bufferIndex, const nn::gfx::GpuAddress& block) const {
    shape.Bind(state, resource, kProgram, viewAddress, bufferIndex);
    state.GetCommands().SetConstantBuffer(UniformSlot::Effect, ShaderStage_Pixel, block, EffectConstants::BlockSize);
}

void Effects::DrawLayer(DrawState& state, const GraphicsResource& resource, Framebuffer& framebuffer, const View& view, u32 bufferIndex,
                        s32 layer, const TargetEntry& target) {
    const bool isEveryFrame = NN_UTIL_HAS_ANY(flags, EffectsFlag::EveryFrame);
    if (TakeStep(static_cast<EffectsFlag>(1u << (LayerWantedShift + layer)))) {
        between.ClearAndSetTarget(state, framebuffer, kClear);
        state.SetBlend(&resource.blends[GraphicsResource::Blend_EffectLayer]);
        BindLayer(state, resource, *pFirstShapes[layer], layerView.address, bufferIndex, constants[layer].address);
        state.DrawQuads(resource);
        state.MakeReadable();
        if (!isEveryFrame) {
            layers[layer].ClearAndSetTarget(state, framebuffer, kClear);
            BindLayer(state, resource, *pSecondShapes[layer], layerView.address, bufferIndex, constants[layer].address);
            state.DrawQuads(resource);
            state.MakeReadable();
        }
    }
    target.Restore(state, framebuffer, true);
    state.SetBlend(GetLayerBlend(layer, resource));
    BindLayer(state, resource, isEveryFrame ? *pSecondShapes[layer] : *pLayerShapes[layer], view.address, bufferIndex, GetShownBlock(layer));
    state.DrawQuads(resource);
}

bool Effects::Reduce(DrawState& state) const {
    if (scale == 1.0f || pReduced == nullptr) return false;
    if (pReduced->hasOwnTexture == 1) {
        CopyCapture(state, *pReduced, drawn);
    } else {
        state.EndTarget();
    }
    return true;
}

void Effects::FreeBetween() {
    if ((flags & (EffectsFlag::IsReady | EffectsFlag::EveryFrame)) != EffectsFlag::IsReady) return;
    if (pPane == nullptr || (pPane->changed & kPaneFlag_KeepsBetween) != 0) return;
    if (between.isAllocated == 0 || (between.hasOwnTexture & 1) != 0) return;
    between.Free();
    for (EffectShape* pShape : pSecondShapes) {
        if (pShape != nullptr) pShape->RemoveTexture(Texture_Between);
    }
}

void Effects::Draw(DrawState& state, const GraphicsResource& resource, Framebuffer& framebuffer, const Pane& pane, const Material& material,
                   const View& view, u32 bufferIndex, const TargetEntry& target) {
    if (!IsReady()) return;
    BindMask(state, resource.emptyMask.address);
    if (TakeStep(EffectsFlag::PictureWanted)) {
        drawn.ClearAndSetTarget(state, framebuffer, kClear);
        DrawPane(pane, {state, resource, pictureView, bufferIndex, &resource.blends[0]});
        state.MakeReadable();
        if (pReduced != nullptr) flags = flags | EffectsFlag::CopyWanted;
    }
    if (TakeStep(EffectsFlag::CopyWanted) && Reduce(state)) state.MakeReadable();
    if (HasFilter() && TakeStep(static_cast<EffectsFlag>(1u << (LayerWantedShift + Step_Filter)))) {
        state.SetBlend(&resource.blends[GraphicsResource::Blend_EffectLayer]);
        filtered.ClearAndSetTarget(state, framebuffer, kClear);
        pFilterShape->Bind(state, resource, kProgram, pictureView.address, bufferIndex);
        state.DrawQuads(resource);
        state.MakeReadable();
    }
    for (s32 layer = LayerCount - 1; layer >= 0; --layer) {
        if (HasLayer(layer)) DrawLayer(state, resource, framebuffer, view, bufferIndex, layer, target);
    }
    target.Restore(state, framebuffer, true);
    const bool hasLayers = HasLayer(0) || HasLayer(1) || HasLayer(2);
    if (!NN_UTIL_HAS_ANY(flags, EffectsFlag::HidesPicture) || (HasFilter() && !hasLayers)) {
        pPictureShape->Bind(state, resource, kProgram, view.address, bufferIndex);
        BindMask(state, resource.emptyMask.address);
        state.SetBlend(resource.GetCaptureBlend(material.pBlend));
        state.DrawQuads(resource);
    }
    FreeBetween();
}

void Effects::FreeTextures() {
    if (!IsReady()) return;
    if (drawn.frame == CaptureTexture::Frame_Every) {
        drawn.Free();
        pPictureShape->RemoveTexture(0);
    }
    const bool freesBetween = between.frame == CaptureTexture::Frame_Every;
    if (freesBetween) between.Free();
    for (s32 layer = 0; layer < LayerCount; ++layer) {
        if (!HasLayer(layer)) continue;
        if (drawn.isAllocated == 0) pSecondShapes[layer]->RemoveTexture(Texture_Drawn);
        if (freesBetween) {
            pFirstShapes[layer]->RemoveTexture(0);
            pSecondShapes[layer]->RemoveTexture(Texture_Between);
        }
        if (!NN_UTIL_HAS_ANY(flags, EffectsFlag::EveryFrame) && layers[layer].frame == CaptureTexture::Frame_Every) {
            layers[layer].Free();
            pLayerShapes[layer]->RemoveTexture(0);
        }
    }
    if (HasFilter() && filtered.frame == CaptureTexture::Frame_Every) {
        filtered.Free();
        pFilterShape->RemoveTexture(0);
        pFilterShape->RemoveTexture(1);
    }
}

}  // namespace ui2d
