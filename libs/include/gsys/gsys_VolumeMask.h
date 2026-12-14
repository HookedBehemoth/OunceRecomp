#pragma once

#include "agl/agl_DrawHolder.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_SunShadow.h"

namespace agl { struct TextureSamplerData; }

namespace gsys {

/// A view's record of the volume mask (its first part)
struct VolumeMaskView {
    static constexpr s32 MaxCascades = 4;

    u8 isOn = 0;                                    // +0x000: 1: drawn
    u8 reserved001[0x2c - 0x1] = {};
    u32 width = 0;                                  // +0x02c
    u32 height = 0;                                 // +0x030
    u8 reserved034[0xb0 - 0x34] = {};
    void* pShadowTexture = nullptr;                 // +0x0b0
    nn::util::MatrixRowMajor4x4f matrices[MaxCascades]{};   // +0x0b8
    f32 distances[MaxCascades] = {};                // +0x1b8
    s32 cascadeCount = 0;                           // +0x1c8
    u8 reserved1cc[0x790 - 0x1cc] = {};
};
static_assert(NN_OFFSETOF(VolumeMaskView, width) == 0x2c);
static_assert(NN_OFFSETOF(VolumeMaskView, pShadowTexture) == 0xb0);
static_assert(NN_OFFSETOF(VolumeMaskView, matrices) == 0xb8);
static_assert(NN_OFFSETOF(VolumeMaskView, distances) == 0x1b8);
static_assert(NN_OFFSETOF(VolumeMaskView, cascadeCount) == 0x1c8);
static_assert(sizeof(VolumeMaskView) == 0x790);

/// One of the mask's layers (its first part)
struct VolumeMaskLayer {
    u8 isOn = 0;                                    // +0x00: 1: drawn
    u8 reserved01[0x2c - 0x1] = {};
};
static_assert(sizeof(VolumeMaskLayer) == 0x2c);

/// The volume mask (the item renderer's object +0x90; its first part)
struct VolumeMask {
    u8 reserved000[0x20e] = {};
    u8 drawsCascades = 0;                           // +0x20e: 1: a layer is drawn by its shadow cascades, else marched
    u8 reserved20f = 0;
    s32 layerCount = 0;                             // +0x210
    u8 reserved214[4] = {};
    VolumeMaskLayer* pLayers = nullptr;             // +0x218
    u32 viewCount = 0;                              // +0x220
    u8 reserved224[4] = {};
    VolumeMaskView* pViews = nullptr;               // +0x228
    u8 reserved230[0x238 - 0x230] = {};
    u8 keepsTextures = 0;                           // +0x238: bit 0: a drawn view's textures are kept past its draw
    u8 reserved239[0x2b0 - 0x239] = {};
    u8 isOn = 0;                                    // +0x2b0: 1

    VolumeMaskView& GetView(u32 view) const { return pViews[view < viewCount ? view : 0u]; }

    /// A view's mask from the depth: its textures, the depth's copy and reduction, each layer drawn (by cascades or
    /// marched) and resolved, then (unless kept) the textures freed
    GUEST_REPLACE(volume_mask_draw) void Draw(agl::DrawHolder& holder, u32 viewSlot, const agl::TextureSamplerData& depth);

    GUEST_CALL(volume_mask_textures_alloc) void AllocateTextures(agl::DrawHolder& holder, u32 viewSlot);
    GUEST_CALL(volume_mask_depth_copy) void CopyDepth(agl::DrawHolder& holder, u32 viewSlot, const agl::TextureSamplerData& depth);
    GUEST_CALL(volume_mask_depth_reduce) void ReduceDepth(agl::DrawHolder& holder, u32 viewSlot);
    GUEST_CALL(volume_mask_layer_cascades_draw) void DrawLayerCascades(agl::DrawHolder& holder, u32 viewSlot, u32 layer);
    GUEST_CALL(volume_mask_layer_march_draw) void DrawLayerMarch(agl::DrawHolder& holder, u32 viewSlot, u32 layer);
    GUEST_CALL(volume_mask_layer_resolve) void ResolveLayer(agl::DrawHolder& holder, u32 viewSlot, u32 layer);
    GUEST_CALL(volume_mask_textures_free) void FreeTextures(u32 viewSlot);
};
static_assert(NN_OFFSETOF(VolumeMask, drawsCascades) == 0x20e);
static_assert(NN_OFFSETOF(VolumeMask, layerCount) == 0x210);
static_assert(NN_OFFSETOF(VolumeMask, pLayers) == 0x218);
static_assert(NN_OFFSETOF(VolumeMask, pViews) == 0x228);
static_assert(NN_OFFSETOF(VolumeMask, keepsTextures) == 0x238);
static_assert(NN_OFFSETOF(VolumeMask, isOn) == 0x2b0);

/// The volume mask of a view: what it reads is set, then it is drawn (pass_volume_mask)
void DrawVolumeMask(const ViewItemRenderer& items, agl::DrawHolder& holder, RmViewRecord& view, RenderPassConfig& config,
                    SunShadowModule& shadows);

}  // namespace gsys
