#pragma once

#include "engine/engine_Boundary.h"
#include "agl/agl_DrawRecord.h"
#include "agl/agl_TextureSampling.h"

namespace agl::record {

/// A texture drawn on a rectangle
struct TextureDraw {
    static constexpr s32 Level_First = -1;

    TextureSamplerData* pSampler = nullptr;
    const Viewport* pViewport = nullptr;   // +0x08: what the rectangle's place is measured in
    const f32* pScale = nullptr;           // +0x10: x, y, of the texture's size
    const f32* pPosition = nullptr;        // +0x18: x, y
    s32 isOtherVariation = 0;              // +0x20: 1: CopyTexture's program in its other variation
    s32 unk24 = 0;
    s32 unk28 = 0;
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

/// A constant of the program, when it has it
void SetConstant(DrawHolder& holder, const ShaderProgram& program, u32 index, const void* pData, u64 size);

}  // namespace agl::record
