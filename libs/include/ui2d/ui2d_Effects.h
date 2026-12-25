#pragma once

#include "engine/engine_Boundary.h"
#include "nn/gfx/gfx_GpuAddress.h"
#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"
#include "ui2d/ui2d_Capture.h"
#include "ui2d/ui2d_Constants.h"
#include "ui2d/ui2d_Material.h"
#include "ui2d/ui2d_Pane.h"

namespace ui2d {

class DrawState;
struct TargetEntry;

/// A quad of an effect: its program, textures and constants
struct EffectShape {
    static constexpr s32 TextureCount = 6;

    const ShaderProgram* const* ppPrograms = nullptr;   // +0x000
    nn::gfx::DescriptorSlot textures[TextureCount];     // +0x008
    SamplerChoice samplers[TextureCount];               // +0x038
    ShaderParams params;                                // +0x050
    u8 reserved0c8[0x10] = {};
    const TextureTransform* pTransforms = nullptr;      // +0x0d8
    f32 matrix[3][4] = {};                              // +0x0e0
    f32 size[2] = {};                                   // +0x110
    f32 alpha = 0.0f;                                   // +0x118
    u8 reserved11c[4] = {};
    ConstantsRef constants;                             // +0x120
    u16 constantsAlignment = 0;                         // +0x138
    u8 reserved13a = 0;
    u8 isReady = 0;                                     // +0x13b
    s32 textureCount = 0;                               // +0x13c

    void Bind(DrawState& state, const GraphicsResource& resource, s32 program, const nn::gfx::GpuAddress& viewAddress, u32 bufferIndex) const;
    void WriteConstants(ConstantRing& ring, s32 bufferIndex);
    void RemoveTexture(s32 index) { textures[index] = nn::gfx::DescriptorSlot(~0ull); }
};
static_assert(NN_OFFSETOF(EffectShape, textures) == 0x08);
static_assert(NN_OFFSETOF(EffectShape, samplers) == 0x38);
static_assert(NN_OFFSETOF(EffectShape, params) == 0x50);
static_assert(NN_OFFSETOF(EffectShape, constants) == 0x120);
static_assert(NN_OFFSETOF(EffectShape, isReady) == 0x13b);

/// The constants of an effect's layer
struct EffectConstants {
    static constexpr u32 BlockSize = 0xf4;

    u8 values[0xf8] = {};
    nn::gfx::GpuAddress address;   // +0xf8
    u16 alignment = 0;             // +0x108
    u8 reserved10a[6] = {};

    void Write(ConstantRing& ring);
};
static_assert(sizeof(EffectConstants) == 0x110);
static_assert(NN_OFFSETOF(EffectConstants, address) == 0xf8);

/// Effects::flags
enum class EffectsFlag : u32 {
    None = 0,
    EveryFrame = 1u << 0,   // drawn in every frame, not once
    HidesPicture = 1u << 2,
    PictureWanted = 1u << 7,   // the steps that are wanted
    CopyWanted = 1u << 8,
    IsReady = 1u << 13,
};
NN_UTIL_ENUM_FLAGS(EffectsFlag)

/// A picture's effects. The picture is drawn into a texture; up to three layers (a shadow, a glow) are drawn from it in two
/// steps, the second across; then the picture itself, or what a fourth effect made of it
struct Effects {
    static constexpr s32 LayerCount = 3;
    static constexpr s32 Layer_Ring = 2;

    static constexpr s32 LayerWantedShift = 9;
    static constexpr s32 Step_Filter = 3;

    static constexpr u32 LayerFlag_On = 1u << 0;
    static constexpr s32 LayerBlendShift = 1;
    static constexpr u32 LayerBlendMask = 7;

    u8 reserved0000[0x10] = {};
    const Pane* pPane = nullptr;               // +0x0010
    CaptureTexture drawn;                      // +0x0018: the picture
    CaptureTexture* pReduced = nullptr;        // +0x0200: the same at another size
    CaptureTexture filtered;                   // +0x0208: by the fourth effect
    CaptureTexture between;                    // +0x03f0: the layers' first step
    CaptureTexture layers[LayerCount];         // +0x05d8: their second, when they are drawn once
    EffectShape* pFirstShapes[LayerCount] = {};    // +0x0b90
    EffectShape* pSecondShapes[LayerCount] = {};   // +0x0ba8
    EffectShape* pLayerShapes[LayerCount] = {};    // +0x0bc0
    EffectShape* pFilterShape = nullptr;       // +0x0bd8
    EffectShape* pPictureShape = nullptr;      // +0x0be0
    const nn::gfx::BlendState* pOwnBlend = nullptr;   // +0x0be8
    View pictureView;                          // +0x0bf0
    View layerView;                            // +0x0ca0
    EffectConstants constants[LayerCount];     // +0x0d50
    EffectConstants* pSharedConstants[LayerCount] = {};   // +0x1080: instead of them
    EffectsFlag flags = EffectsFlag::None;                             // +0x1098
    u32 shadow[6] = {};                        // +0x109c: the parameters of layer 0; the first word: LayerFlag_*
    u32 glow[7] = {};                          // +0x10b4
    u32 ring[10] = {};                         // +0x10d0
    u32 filter[16] = {};                       // +0x10f8
    f32 scale = 0.0f;                          // +0x1138

    bool HasFilter() const { return (filter[0] & LayerFlag_On) != 0; }
    bool HasLayer(s32 layer) const { return (GetLayerFlags(layer) & LayerFlag_On) != 0; }
    bool IsOn() const { return HasLayer(0) || HasLayer(1) || HasLayer(2) || HasFilter(); }
    bool IsReady() const { return NN_UTIL_HAS_ANY(flags, EffectsFlag::IsReady); }

    /// Draws the picture's textures, its layers and the picture. pictureView: of the target
    void Draw(DrawState& state, const GraphicsResource& resource, Framebuffer& framebuffer, const Pane& pane, const Material& material,
              const View& view, u32 bufferIndex, const TargetEntry& target);
    /// What all its draws read (f_815419c0)
    GUEST_REPLACE(ui_effect_constants) void WriteConstants(ConstantRing& ring, s32 bufferIndex);
    /// The textures made for one frame are given back
    void FreeTextures();

private:
    static constexpr s32 Texture_Between = 0;
    static constexpr s32 Texture_Drawn = 1;

    u32 GetLayerFlags(s32 layer) const { return layer == 0 ? shadow[0] : layer == 1 ? glow[0] : ring[0]; }
    const nn::gfx::BlendState* GetLayerBlend(s32 layer, const GraphicsResource& resource) const;
    /// Whether the step is drawn now; it stays wanted when it is drawn in every frame
    bool TakeStep(EffectsFlag wantedFlag);
    void DrawLayer(DrawState& state, const GraphicsResource& resource, Framebuffer& framebuffer, const View& view, u32 bufferIndex,
                   s32 layer, const TargetEntry& target);
    void BindLayer(DrawState& state, const GraphicsResource& resource, const EffectShape& shape, const nn::gfx::GpuAddress& viewAddress,
                   u32 bufferIndex, const nn::gfx::GpuAddress& block) const;
    const nn::gfx::GpuAddress& GetShownBlock(s32 layer) const {
        return pSharedConstants[layer] != nullptr ? pSharedConstants[layer]->address : constants[layer].address;
    }
    /// The picture's texture at the other size; false: there is none
    bool Reduce(DrawState& state) const;
    /// After a layer drawn in every frame: the texture between the steps is free for another picture
    void FreeBetween();
};
static_assert(NN_OFFSETOF(Effects, pReduced) == 0x200);
static_assert(NN_OFFSETOF(Effects, between) == 0x3f0);
static_assert(NN_OFFSETOF(Effects, layers) == 0x5d8);
static_assert(NN_OFFSETOF(Effects, pFirstShapes) == 0xb90);
static_assert(NN_OFFSETOF(Effects, pOwnBlend) == 0xbe8);
static_assert(NN_OFFSETOF(Effects, layerView) == 0xca0);
static_assert(NN_OFFSETOF(Effects, constants) == 0xd50);
static_assert(NN_OFFSETOF(Effects, flags) == 0x1098);
static_assert(NN_OFFSETOF(Effects, glow) == 0x10b4);
static_assert(NN_OFFSETOF(Effects, ring) == 0x10d0);
static_assert(NN_OFFSETOF(Effects, filter) == 0x10f8);
static_assert(NN_OFFSETOF(Effects, scale) == 0x1138);

}  // namespace ui2d
