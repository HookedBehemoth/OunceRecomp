#pragma once

#include "agl/agl_Draw.h"
#include "agl/agl_DrawHolder.h"
#include "engine/engine_Boundary.h"
#include "nn/util/util_MathTypes.h"

// agl's immediate primitives (system program DrawImm): points, lines and triangles of a colour, their positions given as
// constants

namespace agl::record {

/// The most positions SetConstantPositions takes (its buffer)
constexpr s32 kMaxConstantPositions = 0x100;

/// Positions as vec4s of w 0 at the program's constant index (one position: three words); false when it has none
GUEST_REPLACE(agl_constant_positions_set) bool SetConstantPositions(const ShaderProgram& program, DrawHolder& holder, u32 index,
                                                                    const nn::util::Float3* pPositions, s32 count);
/// A line from `from` to `to` of the width
GUEST_REPLACE(agl_imm_line_draw) void DrawImmLine(f32 width, DrawHolder& holder, const nn::util::Float3& from,
                                                  const nn::util::Float3& to, const nn::util::Float4& color);
/// A triangle
GUEST_REPLACE(agl_imm_triangle_draw) void DrawImmTriangle(DrawHolder& holder, const nn::util::Float3& a, const nn::util::Float3& b,
                                                          const nn::util::Float3& c, const nn::util::Float4& color);
/// A point of the size (the size the second position's x)
GUEST_REPLACE(agl_imm_point_draw) void DrawImmPoint(DrawHolder& holder, const nn::util::Float3& position, const nn::util::Float4& color,
                                                    f32 size);

}  // namespace agl::record
