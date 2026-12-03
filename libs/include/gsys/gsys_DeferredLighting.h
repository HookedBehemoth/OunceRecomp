#pragma once

#include "agl/agl_DrawRecord.h"
#include "agl/agl_RecordTexture.h"
#include "agl/agl_TextureSampling.h"

namespace gsys {

/// Lights the scene's color from its buffers, and may blur the result (pass_deferred_lighting). The names of what the
/// programs read are guesses
struct DeferredLighting {
    static constexpr u32 Flag_Light = 1u << 0;
    static constexpr u32 Flag_LightB = 1u << 1;
    static constexpr u32 Flag_Reflection = 1u << 2;
    static constexpr u32 Flag_Base = 1u << 3;
    static constexpr u32 Flag_BaseB = 1u << 4;
    static constexpr u32 Flag_Texture5 = 1u << 5;
    static constexpr u32 Flag_Texture6 = 1u << 6;
    static constexpr u32 Flag_Texture6B = 1u << 7;
    static constexpr u32 Flag_Blur = 1u << 8;
    static constexpr u32 Flag_BlurBlends = 1u << 9;
    static constexpr u32 Flag_BlurRed = 1u << 10;
    static constexpr u32 BlurMaskShift = 10;   // the blur's other channels, three bits from bit 11 on

    enum class BlurKind : u8 { Kernel, Gauss };

    struct Input {
        const agl::record::ShownTexture* pColor = nullptr;   // +0x00: what is drawn to
        agl::TextureSamplerData* pTexture0 = nullptr;        // +0x08
        agl::TextureSamplerData* pTexture1 = nullptr;        // +0x10
        agl::TextureSamplerData* pLight = nullptr;           // +0x18
        agl::TextureSamplerData* pReflection = nullptr;      // +0x20
        agl::TextureSamplerData* pReflectionB = nullptr;     // +0x28
        agl::TextureSamplerData* pTexture5 = nullptr;        // +0x30
        agl::TextureSamplerData* pTexture6 = nullptr;        // +0x38
        agl::TextureSamplerData* pTexture7 = nullptr;        // +0x40
        const agl::UniformBlock* pUniform0 = nullptr;        // +0x48
        const agl::UniformBlock* pUniform1 = nullptr;        // +0x50
        const agl::UniformBlock* pStorage0 = nullptr;        // +0x58
        const agl::UniformBlock* pStorage1 = nullptr;        // +0x60
        f32 valueA = 0.0f;                                   // +0x68
        f32 valueB = 0.0f;                                   // +0x6c
    };
    static_assert(sizeof(Input) == 0x70);

    void Draw(agl::DrawHolder& holder, const Input& input) const;

    u8 unk00[8] = {};
    const agl::ShaderProgram* pProgram = nullptr;       // +0x08
    const agl::ShaderProgram* pBlurProgram = nullptr;   // +0x10
    u32 flags = 0;                                      // +0x18: Flag_*
    u8 unk1c = 0;
    BlurKind blurKind = BlurKind::Kernel;               // +0x1d
    u8 blurReduction = 0;                               // +0x1e: 1, 2: the blur is in half, quarter the size
    u8 blurWidth = 0;                                   // +0x1f
    f32 blurValue = 0.0f;                               // +0x20
    f32 blurColor[4] = {};                              // +0x24
};
static_assert(NN_OFFSETOF(DeferredLighting, flags) == 0x18);
static_assert(NN_OFFSETOF(DeferredLighting, blurValue) == 0x20);

}  // namespace gsys
