#pragma once

#include "agl/agl_DrawHolder.h"
#include "agl/agl_DynamicTextureAllocator.h"
#include "agl/agl_TextureSampling.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_SunShadow.h"

namespace gsys {

/// A view's record of the volume mask (its first part)
struct VolumeMaskView {
    static constexpr s32 MaxCascades = 4;
    static constexpr s32 LevelCount = 6;

    u8 isOn = 0;                                    // +0x000: 1: drawn
    u8 reserved001[0x2c - 0x1] = {};
    u32 width = 0;                                  // +0x02c
    u32 height = 0;                                 // +0x030
    u8 reserved034[0xb0 - 0x34] = {};
    const agl::TextureSamplerData* pShadowTexture = nullptr;   // +0x0b0: the shadow sampled (its sampled view or a copy's)
    nn::util::MatrixRowMajor4x4f matrices[MaxCascades]{};   // +0x0b8
    f32 distances[MaxCascades] = {};                // +0x1b8
    s32 cascadeCount = 0;                           // +0x1c8
    u8 reserved1cc[0x210 - 0x1cc] = {};
    u32 layerSamplerCount = 0;                      // +0x210
    u8 reserved214[4] = {};
    agl::TextureSamplerData* pLayerSamplers = nullptr;   // +0x218: the layers' textures sampled
    u32 layerTextureCount = 0;                      // +0x220
    u8 reserved224[4] = {};
    agl::DynamicTexture** ppLayerTextures = nullptr;     // +0x228: a layer's (null: none)
    agl::DynamicTexture* pLevelDepths[LevelCount] = {};  // +0x230: the depth at a layer's level (null: none)
    agl::GPUMemAddress levelZcull[LevelCount];      // +0x260: the level depth's zcull memory (marched layers)
    agl::DynamicTexture* pShadowCopy = nullptr;     // +0x320: the shadow at the mask's shadow level (null: none)
    agl::TextureSamplerData shadowSampler;          // +0x328: it, sampled with the shadow's comparison
    u8 reserved420[0x790 - 0x420] = {};

    agl::TextureSamplerData& GetLayerSampler(u32 layer) const { return pLayerSamplers[layer < layerSamplerCount ? layer : 0u]; }
    agl::DynamicTexture*& GetLayerTexture(u32 layer) const { return ppLayerTextures[layer < layerTextureCount ? layer : 0u]; }
};
static_assert(NN_OFFSETOF(VolumeMaskView, width) == 0x2c);
static_assert(NN_OFFSETOF(VolumeMaskView, pShadowTexture) == 0xb0);
static_assert(NN_OFFSETOF(VolumeMaskView, matrices) == 0xb8);
static_assert(NN_OFFSETOF(VolumeMaskView, distances) == 0x1b8);
static_assert(NN_OFFSETOF(VolumeMaskView, cascadeCount) == 0x1c8);
static_assert(NN_OFFSETOF(VolumeMaskView, layerSamplerCount) == 0x210);
static_assert(NN_OFFSETOF(VolumeMaskView, ppLayerTextures) == 0x228);
static_assert(NN_OFFSETOF(VolumeMaskView, pLevelDepths) == 0x230);
static_assert(NN_OFFSETOF(VolumeMaskView, levelZcull) == 0x260);
static_assert(NN_OFFSETOF(VolumeMaskView, pShadowCopy) == 0x320);
static_assert(NN_OFFSETOF(VolumeMaskView, shadowSampler) == 0x328);
static_assert(sizeof(VolumeMaskView) == 0x790);

/// One of the mask's layers (its first part)
struct VolumeMaskLayer {
    u8 isOn = 0;                                    // +0x00: 1: drawn
    u8 reserved01[3] = {};
    u8 level = 0;                                   // +0x04: its textures' size is the view's halved this often
    u8 reserved05[0x2c - 0x5] = {};
};
static_assert(NN_OFFSETOF(VolumeMaskLayer, level) == 0x4);
static_assert(sizeof(VolumeMaskLayer) == 0x2c);

/// The volume mask (the item renderer's object +0x90; its first part)
struct VolumeMask {
    u8 reserved000[0x208] = {};
    u32 shadowLevel = 0;                            // +0x208: 0: the shadow is sampled as it is, else a copy this often halved
    u8 reserved20c[2] = {};
    u8 raymarches = 0;                              // +0x20e: 1: a layer is raymarched, else drawn by the layer program
    u8 reserved20f = 0;
    s32 layerCount = 0;                             // +0x210
    u8 reserved214[4] = {};
    VolumeMaskLayer* pLayers = nullptr;             // +0x218
    u32 viewCount = 0;                              // +0x220
    u8 reserved224[4] = {};
    VolumeMaskView* pViews = nullptr;               // +0x228
    u32 layerFormat = 0;                            // +0x230: the layer textures' agl::TextureFormat
    u8 reserved234[4] = {};
    u8 keepsTextures = 0;                           // +0x238: bit 0: a drawn view's textures are kept past its draw
    u8 reserved239[0x2b0 - 0x239] = {};
    u8 isOn = 0;                                    // +0x2b0: 1

    VolumeMaskView& GetView(u32 view) const { return pViews[view < viewCount ? view : 0u]; }

    /// A view's mask from the depth: its textures, the depth's copy and reduction, each layer drawn (by cascades or
    /// marched) and resolved, then (unless kept) the textures freed
    GUEST_REPLACE(volume_mask_draw) void Draw(agl::DrawHolder& holder, u32 viewSlot, const agl::TextureSamplerData& depth);

    /// The view's textures for its layers that are on: each one's own, and its level's depth when there is none yet (with
    /// zcull memory for a drawn layer); with a shadow level, the shadow's copy sampled with its comparison
    GUEST_REPLACE(volume_mask_textures_alloc) void AllocateTextures(agl::DrawHolder& holder, u32 viewSlot);
    GUEST_CALL(volume_mask_depth_copy) void CopyDepth(agl::DrawHolder& holder, u32 viewSlot, const agl::TextureSamplerData& depth);
    GUEST_CALL(volume_mask_depth_reduce) void ReduceDepth(agl::DrawHolder& holder, u32 viewSlot);
    GUEST_CALL(volume_mask_layer_raymarch) void RaymarchLayer(agl::DrawHolder& holder, u32 viewSlot, u32 layer);
    GUEST_CALL(volume_mask_layer_draw) void DrawLayer(agl::DrawHolder& holder, u32 viewSlot, u32 layer);
    GUEST_CALL(volume_mask_layer_resolve) void ResolveLayer(agl::DrawHolder& holder, u32 viewSlot, u32 layer);
    /// The view's textures given back (its layers' and their levels' depths, the shadow's copy)
    GUEST_REPLACE(volume_mask_textures_free) void FreeTextures(u32 viewSlot);
};
static_assert(NN_OFFSETOF(VolumeMask, shadowLevel) == 0x208);
static_assert(NN_OFFSETOF(VolumeMask, raymarches) == 0x20e);
static_assert(NN_OFFSETOF(VolumeMask, layerFormat) == 0x230);
static_assert(NN_OFFSETOF(VolumeMask, layerCount) == 0x210);
static_assert(NN_OFFSETOF(VolumeMask, pLayers) == 0x218);
static_assert(NN_OFFSETOF(VolumeMask, pViews) == 0x228);
static_assert(NN_OFFSETOF(VolumeMask, keepsTextures) == 0x238);
static_assert(NN_OFFSETOF(VolumeMask, isOn) == 0x2b0);

/// The volume mask of a view: what it reads is set, then it is drawn (pass_volume_mask)
void DrawVolumeMask(const ViewItemRenderer& items, agl::DrawHolder& holder, RmViewRecord& view, RenderPassConfig& config,
                    SunShadowModule& shadows);

}  // namespace gsys
