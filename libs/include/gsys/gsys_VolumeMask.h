#pragma once

#include "agl/agl_DrawHolder.h"
#include "agl/agl_DynamicTextureAllocator.h"
#include "agl/agl_RenderTarget.h"
#include "agl/agl_TextureSampling.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_SunShadow.h"

namespace gsys {

/// A view's record of the volume mask (its first part)
struct VolumeMaskView {
    static constexpr s32 MaxCascades = 4;
    static constexpr s32 LevelCount = 6;

    u8 isOn = 0;                                    // +0x000: 1: drawn
    u8 reversesDepth = 0;                           // +0x001: not 0: depth is cleared to 0 and nearer is greater
    u8 reserved002[0x18 - 0x2] = {};
    u32 outputCount = 0;                            // +0x018
    u8 reserved01c[4] = {};
    agl::DynamicTexture** ppOutputs = nullptr;      // +0x020: a layer's mask, resolved
    u32 heldOutputCount = 0;                        // +0x028: the outputs given back at the view's end
    u32 width = 0;                                  // +0x02c
    u32 height = 0;                                 // +0x030
    nn::util::MatrixRowMajor4x4f projection{};      // +0x034: the camera's
    nn::util::MatrixRowMajor4x3f viewMatrix{};      // +0x074: the camera's
    f32 nearDistance = 0.0f;                        // +0x0a4
    f32 farDistance = 0.0f;                         // +0x0a8
    u8 reserved0ac[4] = {};
    agl::TextureSamplerData* pShadowTexture = nullptr;         // +0x0b0: the shadow sampled (its sampled view or a copy's)
    nn::util::MatrixRowMajor4x4f matrices[MaxCascades]{};   // +0x0b8
    f32 distances[MaxCascades] = {};                // +0x1b8
    s32 cascadeCount = 0;                           // +0x1c8
    s32 cascadeParamY = 0;                          // +0x1cc: CascadeParam's second word
    s32 cascadeParamX = 0;                          // +0x1d0: its first
    nn::util::Float2 frustumScale{};                // +0x1d4: a distance's half width and height at distance 1 (1 / the projection's scales)
    nn::util::MatrixRowMajor4x3f viewInverse{};     // +0x1dc: the view matrix inverted
    u8 reserved20c[4] = {};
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
    agl::RenderBuffer buffer;                       // +0x420: what the view's steps draw into
    agl::RenderTargetDepth colorTarget;             // +0x488: its color target
    agl::RenderTargetDepth depthTarget;             // +0x590: its depth target
    agl::TextureSamplerData sourceSampler;          // +0x698: what a step reads

    agl::TextureSamplerData& GetLayerSampler(u32 layer) const { return pLayerSamplers[layer < layerSamplerCount ? layer : 0u]; }
    agl::DynamicTexture*& GetLayerTexture(u32 layer) const { return ppLayerTextures[layer < layerTextureCount ? layer : 0u]; }
    agl::DynamicTexture*& GetOutput(u32 layer) const { return ppOutputs[layer < outputCount ? layer : 0u]; }
};
static_assert(NN_OFFSETOF(VolumeMaskView, outputCount) == 0x18);
static_assert(NN_OFFSETOF(VolumeMaskView, width) == 0x2c);
static_assert(NN_OFFSETOF(VolumeMaskView, projection) == 0x34);
static_assert(NN_OFFSETOF(VolumeMaskView, nearDistance) == 0xa4);
static_assert(NN_OFFSETOF(VolumeMaskView, pShadowTexture) == 0xb0);
static_assert(NN_OFFSETOF(VolumeMaskView, matrices) == 0xb8);
static_assert(NN_OFFSETOF(VolumeMaskView, distances) == 0x1b8);
static_assert(NN_OFFSETOF(VolumeMaskView, cascadeCount) == 0x1c8);
static_assert(NN_OFFSETOF(VolumeMaskView, frustumScale) == 0x1d4);
static_assert(NN_OFFSETOF(VolumeMaskView, viewInverse) == 0x1dc);
static_assert(NN_OFFSETOF(VolumeMaskView, layerSamplerCount) == 0x210);
static_assert(NN_OFFSETOF(VolumeMaskView, ppLayerTextures) == 0x228);
static_assert(NN_OFFSETOF(VolumeMaskView, pLevelDepths) == 0x230);
static_assert(NN_OFFSETOF(VolumeMaskView, levelZcull) == 0x260);
static_assert(NN_OFFSETOF(VolumeMaskView, pShadowCopy) == 0x320);
static_assert(NN_OFFSETOF(VolumeMaskView, shadowSampler) == 0x328);
static_assert(NN_OFFSETOF(VolumeMaskView, buffer) == 0x420);
static_assert(NN_OFFSETOF(VolumeMaskView, colorTarget) == 0x488);
static_assert(NN_OFFSETOF(VolumeMaskView, depthTarget) == 0x590);
static_assert(NN_OFFSETOF(VolumeMaskView, sourceSampler) == 0x698);
static_assert(sizeof(VolumeMaskView) == 0x790);

/// One of the mask's layers (its first part)
struct VolumeMaskLayer {
    u8 isOn = 0;                                    // +0x00: 1: drawn
    u8 startsAtNear = 0;                            // +0x01: 1: its slices start at the view's near distance (when past 0)
    u16 sliceCount = 0;                             // +0x02: the slices drawn (the raymarch's steps)
    u8 level = 0;                                   // +0x04: its textures' size is the view's halved this often
    u8 pcfType = 0;                                 // +0x05: how the shadow is filtered (the programs' second option)
    u8 blurKernel = 0;                              // +0x06: its resolve's (agl::record::DrawBlur)
    u8 reserved07 = 0;
    f32 sliceExponent = 0.0f;                       // +0x08: 1: the slices evenly apart, else their fractions to this power
    f32 startDistance = 0.0f;                       // +0x0c
    f32 endDistance = 0.0f;                         // +0x10
    f32 shadowAmplifierMin = 0.0f;                  // +0x14: DepthShadowAmplifier's range
    f32 shadowAmplifierMax = 0.0f;                  // +0x18
    u8 reserved1c[0x2c - 0x1c] = {};
};
static_assert(NN_OFFSETOF(VolumeMaskLayer, level) == 0x4);
static_assert(NN_OFFSETOF(VolumeMaskLayer, blurKernel) == 0x6);
static_assert(NN_OFFSETOF(VolumeMaskLayer, sliceExponent) == 0x8);
static_assert(NN_OFFSETOF(VolumeMaskLayer, shadowAmplifierMax) == 0x18);
static_assert(sizeof(VolumeMaskLayer) == 0x2c);

/// The volume mask (the item renderer's object +0x90; its first part)
struct VolumeMask {
    u8 reserved000[0x208] = {};
    u32 shadowLevel = 0;                            // +0x208: 0: the shadow is sampled as it is, else a copy this often halved
    u8 depthReduceOption = 0;                       // +0x20c: VolumeMaskReducedepth's first option, for the depth's levels
    u8 shadowReduceOption = 0;                      // +0x20d: the same, for the shadow's copy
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
    const VolumeMaskLayer& GetLayer(u32 layer) const { return pLayers[layer < static_cast<u32>(layerCount) ? layer : 0u]; }

    /// A view's mask from the depth: its textures, the depth's copy and reduction, each layer drawn (by cascades or
    /// marched) and resolved, then (unless kept) the textures freed
    GUEST_REPLACE(volume_mask_draw) void Draw(agl::DrawHolder& holder, u32 viewSlot, const agl::TextureSamplerData& depth);

    /// The view's textures for its layers that are on: each one's own, and its level's depth when there is none yet (with
    /// zcull memory for a drawn layer); with a shadow level, the shadow's copy sampled with its comparison
    GUEST_REPLACE(volume_mask_textures_alloc) void AllocateTextures(agl::DrawHolder& holder, u32 viewSlot);
    /// The depth at each level that has one: drawn from the view's depth at the first level it fits in at least twice,
    /// then each from the one above (a temporary texture where a level has none)
    GUEST_REPLACE(volume_mask_depth_copy) void CopyDepth(agl::DrawHolder& holder, u32 viewSlot, const agl::TextureSamplerData& depth);
    /// With a shadow level: the shadow halved into temporary textures while it is more than twice the copy's size each
    /// way, then into the copy, each cascade a layer
    GUEST_REPLACE(volume_mask_shadow_reduce) void ReduceShadow(agl::DrawHolder& holder, u32 viewSlot);
    /// The layer's texture from the shadow, raymarched from its start to its end over its level's depth
    GUEST_REPLACE(volume_mask_layer_raymarch) void RaymarchLayer(agl::DrawHolder& holder, u32 viewSlot, u32 layer);
    /// The layer's texture from the shadow, its slices drawn from the farthest in, added by their alpha, against its
    /// level's depth
    GUEST_REPLACE(volume_mask_layer_draw) void DrawLayer(agl::DrawHolder& holder, u32 viewSlot, u32 layer);
    /// The layer's texture blurred into its output, across and then down through a temporary texture
    GUEST_REPLACE(volume_mask_layer_resolve) void ResolveLayer(agl::DrawHolder& holder, u32 viewSlot, u32 layer);
    /// The view's buffer draws into the color and the depth texture (each may be null: none), the depth target with the
    /// zcull memory and at the layer; its size is theirs
    GUEST_REPLACE(volume_mask_targets_set) void SetTargets(u32 viewSlot, const agl::TextureData* pColor, const agl::TextureData* pDepth,
                                                           const agl::GPUMemAddress& zcull, u32 depthLayer);
    /// The view's held outputs given back, at its end
    GUEST_REPLACE(volume_mask_view_end) void EndView(u32 viewSlot);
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
