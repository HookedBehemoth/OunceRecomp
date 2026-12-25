#pragma once

#include "engine/engine_Boundary.h"
#include "agl/agl_DrawRecord.h"
#include "agl/agl_ProgramConstant.h"
#include "agl/agl_TextureSampling.h"
#include "nn/util/util_BitUtil.h"
#include "nn/util/util_MathTypes.h"

namespace agl::record {

/// A texture drawn on a rectangle
struct TextureDraw {
    static constexpr s32 Level_First = -1;

    TextureSamplerData* pSampler = nullptr;
    const Viewport* pViewport = nullptr;   // +0x08: what the rectangle's place is measured in
    const f32* pScale = nullptr;           // +0x10: x, y, of the texture's size
    const f32* pPosition = nullptr;        // +0x18: x, y
    s32 isOtherVariation = 0;              // +0x20: 1: CopyTexture's program in its other variation
    s32 unk24 = 0;                         // +0x24: the window blit's x1 (DrawTexture and CopyTexture do not read it)
    s32 unk28 = 0;                         // +0x28: its y1
    s32 level = Level_First;               // +0x2c: whose size it is
};
static_assert(NN_OFFSETOF(TextureDraw, level) == 0x2c);

GUEST_REPLACE(agl_quad_texture_draw) void DrawTexture(DrawHolder& holder, const ShaderProgram& program, const TextureDraw& draw);   // agl_quad_texture_draw
/// The texture as it is (blit_copy)
GUEST_REPLACE(blit_copy) void CopyTexture(DrawHolder& holder, const TextureDraw& draw);
/// The texture at 1 / 2^reduction of its size, with the value for the program (f_8028fd90)
void DrawReducedTexture(DrawHolder& holder, const TextureDraw& draw, u32 reduction, f32 value);

/// The texture as it is (blit_copy's)
void DrawPlainTexture(DrawHolder& holder, const TextureDraw& draw);
/// The texture with a gamma; 1 is the engine's plain copy and is not for this (f_83559770)
void DrawGammaTexture(DrawHolder& holder, const TextureDraw& draw, f32 gamma);
/// One direction of a blur along an axis (f_809ebf80)
void DrawBlur(DrawHolder& holder, const TextureDraw& draw, u32 kernel, bool isX);
/// The same colour on the texture's whole area (f_83559ab0)
void FillColor(DrawHolder& holder, const DynamicTextureShape& shape, const f32 (&color)[4]);
/// The same colour (its first three, alpha 1) on one layer of the texture: the layer's middle as a fraction of its
/// layers, for the program (f_83559b50)
void FillColorLayer(DrawHolder& holder, TextureSamplerData& texture, const f32* pColor, u32 layer);

/// The bytes as the program's constant, when it has it; false when it has none (the typed setters' body). Named
/// SetConstant, as the setter before them was: a capture names the commands it records by it (dlist's issuers)
bool SetConstant(DrawHolder& holder, const ShaderProgram& program, ProgramConstant constant, const void* pData, u64 size);

/// A constant of the program, the value's bytes, when it has it; false when it has none
template <typename T>
    requires(!__is_pointer(T))
bool SetConstant(DrawHolder& holder, const ShaderProgram& program, ProgramConstant constant, const T& value) {
    return SetConstant(holder, program, constant, &value, sizeof value);
}
/// The same, an array constant's first values one after another
template <typename T>
bool SetConstantArray(DrawHolder& holder, const ShaderProgram& program, ProgramConstant constant, nn::util::ArrayView<const T> values) {
    return SetConstant(holder, program, constant, values.data(), values.size() * sizeof(T));
}
/// A vec4 constant of the program; false when it has none (shader_uniform_block_bind)
GUEST_REPLACE(shader_uniform_block_bind) bool SetConstantVec4(const ShaderProgram& program, DrawHolder& holder, ProgramConstant constant,
                                                              const nn::util::Float4& value);
/// The same, the engine's other copy of it (shader_constant_vec4_set)
GUEST_REPLACE(shader_constant_vec4_set) bool SetConstantVec4Copy(const ShaderProgram& program, DrawHolder& holder, ProgramConstant constant,
                                                                 const nn::util::Float4& value);
/// A vec2, a 3 x 4 or a 4 x 4 matrix constant of the program; false when it has none
GUEST_REPLACE(shader_constant_vec2_set) bool SetConstantVec2(const ShaderProgram& program, DrawHolder& holder, ProgramConstant constant,
                                                             const nn::util::Float2& value);
GUEST_REPLACE(shader_constant_mtx34_set) bool SetConstantMatrix34(const ShaderProgram& program, DrawHolder& holder, ProgramConstant constant,
                                                                  const nn::util::MatrixRowMajor4x3f& value);
GUEST_REPLACE(shader_constant_mtx44_set) bool SetConstantMatrix44(const ShaderProgram& program, DrawHolder& holder, ProgramConstant constant,
                                                                  const nn::util::MatrixRowMajor4x4f& value);
/// A float or a word constant of the program, given by value; false when it has none
GUEST_REPLACE(shader_constant_float_set) bool SetConstantFloat(const ShaderProgram& program, DrawHolder& holder, ProgramConstant constant, f32 value);
GUEST_REPLACE(shader_constant_word_set) bool SetConstantWord(const ShaderProgram& program, DrawHolder& holder, ProgramConstant constant, u32 value);
/// The first `wordCount` words of the vec4s as the system's constants at the offset kept in `offset`
/// (shader_constant_words_set)
GUEST_REPLACE(shader_constant_words_set) void SetConstantWords(const u32& offset, DrawHolder& holder, u32 wordCount,
                                                               const nn::util::Float4* pValues);
/// The texture's size as constant 1 and the texture at slot 0 (shader_whole_texture_set)
GUEST_REPLACE(shader_whole_texture_set) void SetWholeTexture(DrawHolder& holder, const ShaderProgram& program, TextureSamplerData& sampler);
/// The same, then the screen's quad drawn with the bound program (draw_fullscreen_quad)
GUEST_REPLACE(draw_fullscreen_quad) void DrawWholeTexture(DrawHolder& holder, const ShaderProgram& program, TextureSamplerData& sampler);
/// The texture drawn as agl_quad_texture_draw draws it, with agl's program 50 (TextureTexcoord) and its texture scale,
/// rotation and translation (agl_quad_texture_draw_p50)
GUEST_REPLACE(agl_quad_texture_draw_p50) void DrawTextureWithValues(DrawHolder& holder, TextureSamplerData* pSampler, const Viewport* pViewport,
                                                                    const nn::util::Float2* pTexScale, const nn::util::Float2* pTexTrans,
                                                                    const f32* pScale, const f32* pPosition, f32 texRotate);

}  // namespace agl::record
