#pragma once

#include "agl/agl_DrawRecord.h"
#include "agl/agl_TextureSampling.h"

namespace gsys {

struct RenderPassConfig;
struct RmViewRecord;

/// Draws what the skin's light is made from into a texture of its own, and blurs it (pass_skin_shading)
struct SkinShading {
    static constexpr u32 Flag_On = 1u << 0;
    static constexpr u32 Flag_Item26 = 1u << 1;            // which shapes: RenderPassKey::itemMask's bit 26
    static constexpr u32 Flag_OtherFormat = 1u << 2;
    static constexpr u32 Flag_OtherFormatOff = 1u << 3;
    static constexpr u32 Flag_OneTexture = 1u << 5;        // the blurred levels are the mip levels of the full texture
    static constexpr u32 Flag_LevelsB = 1u << 6;           // with Flag_Levels: two blurred levels
    static constexpr u32 Flag_Quarter = 1u << 7;           // the first level is a quarter of the size, not half
    static constexpr u32 Flag_KernelOption = 1u << 8;
    static constexpr u32 Flag_TransparentBorder = 1u << 11;
    static constexpr u32 Flag_Border = 3u << 11;           // a border is drawn around each level
    static constexpr u32 Flag_Levels = 1u << 12;
    static constexpr u32 Flag_DepthCopy = 1u << 15;        // the depth's copy is the depth target
    static constexpr u32 Flag_SoftEdge = 1u << 17;       // the shapes with soft edges are drawn afterwards, with the view's own depth
    static constexpr s32 LevelCount = 2;

    struct Level {
        u8 blurCount = 0;   // 0: not blurred
        u8 kernel = 0;
    };

    /// What a view's pass leaves
    struct View {
        u8 unk00[0x88] = {};
        agl::TextureSamplerData sampler;   // +0x88: shows the result
        void* pTexture = nullptr;          // +0x180: a dynamic texture
    };
    static_assert(NN_OFFSETOF(View, sampler) == 0x88);
    static_assert(NN_OFFSETOF(View, pTexture) == 0x180);
    static_assert(sizeof(View) == 0x188);

    void Draw(agl::DrawHolder& holder, RmViewRecord& view, RenderPassConfig& config);

    View& GetView(u32 viewSlot) { return pViews[viewSlot < viewCount ? viewSlot : 0]; }

    u8 unk00[0x10] = {};
    u32 flags = 0;              // +0x10: Flag_*
    u32 unk14 = 0;
    u32 viewCount = 0;          // +0x18
    u32 unk1c = 0;
    View* pViews = nullptr;     // +0x20
    u8 unk28[0x1c] = {};
    Level levels[LevelCount];   // +0x44
    f32 clearColor[4] = {};     // +0x48
};
static_assert(NN_OFFSETOF(SkinShading, pViews) == 0x20);
static_assert(NN_OFFSETOF(SkinShading, levels) == 0x44);
static_assert(NN_OFFSETOF(SkinShading, clearColor) == 0x48);

}  // namespace gsys
