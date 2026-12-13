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

/// A sphere of the colour through viewProjection * model (system program ColorQuad's default variation)
GUEST_REPLACE(agl_color_sphere_draw) void DrawColorSphere(DrawHolder& holder, const nn::util::Float4& color,
                                                          const nn::util::MatrixRowMajor4x3f& model,
                                                          const nn::util::MatrixRowMajor4x4f& viewProjection);
/// System program DevUtil's constants for a lit shape: model and view, projection * view * model, the two colours and
/// the up direction through the view, normalized (the engine's)
GUEST_CALL(agl_shaded_shape_constants_set) void SetShadedShapeConstants(DrawHolder& holder, const nn::util::MatrixRowMajor4x3f& model,
                                                                        const nn::util::MatrixRowMajor4x3f& view,
                                                                        const nn::util::MatrixRowMajor4x4f& projection,
                                                                        const nn::util::Float4& color, const nn::util::Float4& ambient,
                                                                        const nn::util::Float3& up);
/// A lit sphere of the radius at the centre, in the colour (system program DevUtil)
GUEST_REPLACE(agl_shaded_sphere_draw) void DrawShadedSphere(f32 radius, DrawHolder& holder, const nn::util::Float3& center,
                                                            const nn::util::Float4& color, const nn::util::MatrixRowMajor4x3f& view,
                                                            const nn::util::MatrixRowMajor4x4f& projection);
/// An arc's program set up (system program DrawFan): viewProjection * model as its matrix, the turns from `start` to
/// `end` (2 pi each) after `offset` radians in `segmentCount` (out) steps, as many as `resolution` asks per turn and at
/// least one, and the colour
GUEST_REPLACE(agl_imm_arc_begin) void BeginImmArc(f32 start, f32 end, f32 offset, DrawHolder& holder, u32* pSegmentCount,
                                                  const nn::util::MatrixRowMajor4x3f& model,
                                                  const nn::util::MatrixRowMajor4x4f& viewProjection, const nn::util::Float4& color,
                                                  u32 resolution);
/// The arc drawn as a line strip of its steps
GUEST_REPLACE(agl_imm_arc_draw) void DrawImmArc(f32 start, f32 end, f32 offset, DrawHolder& holder,
                                                const nn::util::MatrixRowMajor4x3f& model,
                                                const nn::util::MatrixRowMajor4x4f& viewProjection, const nn::util::Float4& color,
                                                u32 resolution);

}  // namespace agl::record
