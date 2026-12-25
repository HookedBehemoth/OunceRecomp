#pragma once

#include "agl/agl_DrawRecord.h"
#include "agl/agl_TextureSampling.h"
#include "nn/util/util_EnumFlags.h"

namespace gsys {

class RenderPipeline;
struct RmViewRecord;

/// WetMask::flags
enum class WetMaskFlag : u32 {
    None = 0,
    On = 1u << 2,
};
NN_UTIL_ENUM_FLAGS(WetMaskFlag)

/// Draws what is wet, or kept dry, into a mask: from volumes, from effects and from a texture (pass_wet_mask)
struct WetMask {
    /// A box in the scene. The names of its numbers are guesses
    struct Volume {
        static constexpr u32 Kind_None = 2;

        u8 reserved00[0xc] = {};
        u32 kind = 0;                               // +0x0c: an option of the program
        u8 reserved10[4] = {};
        f32 size[3] = {};                           // +0x14
        f32 strength = 0.0f;                        // +0x20
        nn::util::MatrixRowMajor4x3f transform{};   // +0x24
        f32 fadeSize[3] = {};                       // +0x54
        u8 reserved60[4] = {};
        f32 scale = 0.0f;                           // +0x64
        f32 unk68 = 0.0f;
        f32 unk6c = 0.0f;                           // below 0: another option
    };
    static_assert(NN_OFFSETOF(Volume, transform) == 0x24);
    static_assert(NN_OFFSETOF(Volume, unk6c) == 0x6c);

    /// What a view's pass leaves, and the volumes in the view
    struct View {
        u8 reserved000[0x208] = {};
        agl::TextureSamplerData sampler;    // +0x208: shows the mask
        void* pTexture = nullptr;           // +0x300: a dynamic texture
        s32 volumeCount = 0;                // +0x308
        u32 reserved30c = 0;
        Volume* const* ppVolumes = nullptr;   // +0x310
    };
    static_assert(NN_OFFSETOF(View, sampler) == 0x208);
    static_assert(NN_OFFSETOF(View, pTexture) == 0x300);
    static_assert(sizeof(View) == 0x318);

    struct Input {
        RenderPipeline* pPipeline = nullptr;
        RmViewRecord* pView = nullptr;                 // +0x08
        agl::TextureSamplerData* pTexture = nullptr;   // +0x10: what the second draw reads
        u8 hasSecondDraw = 0;                          // +0x18
        u8 reserved19[7] = {};
    };
    static_assert(NN_OFFSETOF(Input, hasSecondDraw) == 0x18);

    void Draw(agl::DrawHolder& holder, u32 viewSlot, const Input& input);

    u8 reserved00[8] = {};
    u32 viewCount = 0;                                    // +0x08
    u32 reserved0c = 0;
    View* pViews = nullptr;                               // +0x10
    u8 reserved18[8] = {};
    const agl::ShaderProgram* pVolumeProgram = nullptr;   // +0x20
    const agl::ShaderProgram* pSecondProgram = nullptr;   // +0x28
    WetMaskFlag flags = WetMaskFlag::None;                // +0x30
};
static_assert(NN_OFFSETOF(WetMask, pViews) == 0x10);
static_assert(NN_OFFSETOF(WetMask, pVolumeProgram) == 0x20);
static_assert(NN_OFFSETOF(WetMask, flags) == 0x30);

}  // namespace gsys
