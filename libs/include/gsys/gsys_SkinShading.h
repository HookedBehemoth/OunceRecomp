#pragma once

#include "agl/agl_DrawRecord.h"
#include "agl/agl_TextureSampling.h"
#include "nn/util/util_EnumFlags.h"

namespace gsys {

struct RenderPassConfig;
struct RmViewRecord;

/// SkinShading::flags
enum class SkinShadingFlag : u32 {
    None = 0,
    On = 1u << 0,
    Item26 = 1u << 1,   // which shapes: RenderPassKey::itemMask's bit 26
    OtherFormat = 1u << 2,
    OtherFormatOff = 1u << 3,
    OneTexture = 1u << 5,   // the blurred levels are the mip levels of the full texture
    LevelsB = 1u << 6,   // with Levels: two blurred levels
    Quarter = 1u << 7,   // the first level is a quarter of the size, not half
    KernelOption = 1u << 8,
    TransparentBorder = 1u << 11,
    Border = 3u << 11,   // a border is drawn around each level
    Levels = 1u << 12,
    DepthCopy = 1u << 15,   // the depth's copy is the depth target
    SoftEdge = 1u << 17,    // the shapes with soft edges are drawn afterwards, with the view's own depth
};
NN_UTIL_ENUM_FLAGS(SkinShadingFlag)

/// Draws what the skin's light is made from into a texture of its own, and blurs it (pass_skin_shading)
struct SkinShading {
    static constexpr s32 LevelCount = 2;

    struct Level {
        u8 blurCount = 0;   // 0: not blurred
        u8 kernel = 0;
    };

    /// What a view's pass leaves
    struct View {
        u8 reserved00[0x88] = {};
        agl::TextureSamplerData sampler;   // +0x88: shows the result
        void* pTexture = nullptr;          // +0x180: a dynamic texture
    };
    static_assert(NN_OFFSETOF(View, sampler) == 0x88);
    static_assert(NN_OFFSETOF(View, pTexture) == 0x180);
    static_assert(sizeof(View) == 0x188);

    void Draw(agl::DrawHolder& holder, RmViewRecord& view, RenderPassConfig& config);

    View& GetView(u32 viewSlot) { return pViews[viewSlot < viewCount ? viewSlot : 0]; }

    u8 reserved00[0x10] = {};
    SkinShadingFlag flags = SkinShadingFlag::None;  // +0x10
    u32 reserved14 = 0;
    u32 viewCount = 0;          // +0x18
    u32 reserved1c = 0;
    View* pViews = nullptr;     // +0x20
    u8 reserved28[0x1c] = {};
    Level levels[LevelCount];   // +0x44
    f32 clearColor[4] = {};     // +0x48
};
static_assert(NN_OFFSETOF(SkinShading, pViews) == 0x20);
static_assert(NN_OFFSETOF(SkinShading, levels) == 0x44);
static_assert(NN_OFFSETOF(SkinShading, clearColor) == 0x48);

}  // namespace gsys
