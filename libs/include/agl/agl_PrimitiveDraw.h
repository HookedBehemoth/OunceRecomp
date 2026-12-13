#pragma once

#include "agl/agl_Draw.h"
#include "agl/agl_DrawHolder.h"
#include "agl/agl_DynamicTextureAllocator.h"
#include "engine/engine_Boundary.h"
#include "nn/util/util_MathTypes.h"

// agl's immediate primitives (system program DrawImm): points, lines and triangles of a colour, their positions given as
// constants

namespace tera {
struct DrawGlobals;
}  // namespace tera

namespace agl::record {

/// The most positions SetConstantPositions takes (its buffer)
constexpr s32 kMaxConstantPositions = 0x100;

/// Positions as vec4s of w 0 at the program's constant index (one position: three words); false when it has none
GUEST_REPLACE(agl_constant_positions_set) bool SetConstantPositions(const ShaderProgram& program, DrawHolder& holder, u32 index,
                                                                    const nn::util::Float3* pPositions, s32 count);
template <typename Constant>
    requires __is_enum(Constant)
inline bool SetConstantPositions(const ShaderProgram& program, DrawHolder& holder, Constant index, const nn::util::Float3* pPositions,
                                 s32 count) {
    return SetConstantPositions(program, holder, static_cast<u32>(index), pPositions, count);
}
/// A line from `from` to `to` of the width
GUEST_REPLACE(agl_imm_line_draw) void DrawImmLine(f32 width, DrawHolder& holder, const nn::util::Float3& from,
                                                  const nn::util::Float3& to, const nn::util::Float4& color);
/// The matrix's axes from its translation, `length` long: x red, y green, z blue, with the alpha (DrawImm's lines)
GUEST_REPLACE(agl_axes_draw) void DrawAxes(DrawHolder& holder, const nn::util::MatrixRowMajor4x3f& matrix, f32 length, f32 width, f32 alpha);
/// A triangle
GUEST_REPLACE(agl_imm_triangle_draw) void DrawImmTriangle(DrawHolder& holder, const nn::util::Float3& a, const nn::util::Float3& b,
                                                          const nn::util::Float3& c, const nn::util::Float4& color);
/// A point of the size (the size the second position's x)
GUEST_REPLACE(agl_imm_point_draw) void DrawImmPoint(DrawHolder& holder, const nn::util::Float3& position, const nn::util::Float4& color,
                                                    f32 size);

/// count indices of the stream from first: instanced for more than one instance or a base instance, then with a base
/// vertex, else the plain call; nothing for none
GUEST_REPLACE(index_stream_draw_range) void DrawIndexRange(const IndexStream& indices, DrawHolder& holder, u32 first, u32 count,
                                                           u32 instances, s32 baseVertex, u32 baseInstance);

/// A range of an index stream, as the terrain's and the deformable models' stream tables draw it
struct GUEST_CLASS(vt_stream_index_range) StreamIndexRange {
    const void* pVtable = nullptr;                // +0x00
    u8 reserved08[8] = {};
    const IndexStream* pIndices = nullptr;        // +0x10
    u8 reserved18[4] = {};
    s32 baseVertex = 0;                           // +0x1c
    u8 reserved20[4] = {};
    u32 firstIndex = 0;                           // +0x24
    u32 indexCount = 0;                           // +0x28
    u8 reserved2c[0x38 - 0x2c] = {};

    /// count indices from firstOffset past its first, its base vertex moved by baseVertexOffset; count back
    GUEST_VIRTUAL_DEFAULT(0x30, stream_index_range_draw_part, DrawPartOwn) u32 DrawPart(DrawHolder& holder, u32 firstOffset, u32 count, u32 instances, s32 baseVertexOffset, u32 baseInstance);
    GUEST_REPLACE(stream_index_range_draw_part) u32 DrawPartOwn(DrawHolder& holder, u32 firstOffset, u32 count, u32 instances, s32 baseVertexOffset, u32 baseInstance);
    // (its virtual +0x28, stream_index_range_draw, stays the game's: it returns the count of a tail call through the
    // slot above, which the boundary's register check cannot see written)
};
static_assert(NN_OFFSETOF(StreamIndexRange, pIndices) == 0x10);
static_assert(NN_OFFSETOF(StreamIndexRange, baseVertex) == 0x1c);
static_assert(NN_OFFSETOF(StreamIndexRange, firstIndex) == 0x24);
static_assert(NN_OFFSETOF(StreamIndexRange, indexCount) == 0x28);
static_assert(sizeof(StreamIndexRange) == 0x38);   // (terrain_streams_create's)

/// A rotation's 3 x 3 matrix, by rows
struct RotationMatrix {
    nn::util::Float3 rows[3];
};
static_assert(sizeof(RotationMatrix) == 0x24);

/// The vector made one long in place; its length back (0 for almost none; an infinite one scaled down first) (the engine's)
GUEST_CALL(math_vec3_normalize) f32 NormalizeVector(nn::util::Float3* pVector);
/// The quaternion that turns from into to (both one long); false (and a half turn) when they are almost opposite (the engine's)
GUEST_CALL(quat_make_vector_rotation) bool MakeVectorRotation(nn::util::Float4* pOut, const nn::util::Float3& from, const nn::util::Float3& to);
/// The rotation by angle radians about the axis (the engine's)
GUEST_CALL(mtx33_make_axis_rotation) void MakeAxisRotation(f32 angle, RotationMatrix* pOut, const nn::util::Float3& axis);

/// An arrow from `from` to `to`, lit (system program DevUtil): a cone of the radius twice over at its tip, on a cylinder
/// of the radius
GUEST_REPLACE(agl_shaded_arrow_draw) void DrawShadedArrow(f32 radius, DrawHolder& holder, const nn::util::Float3& from, const nn::util::Float3& to,
                                                          const nn::util::Float4& color, const nn::util::Float4& ambient,
                                                          const nn::util::MatrixRowMajor4x3f& view, const nn::util::MatrixRowMajor4x4f& projection);

/// The primitive mesh the textured sphere draws, with the program the caller bound: the texture at slot 0, two vec4
/// constants (0, 1), its vertex arrays bound first when asked (the terrain's bakes, which pass their draw globals, unread)
GUEST_REPLACE(agl_textured_shape_draw) void DrawTexturedShape(const tera::DrawGlobals* pGlobals, DrawHolder& holder, const ShaderProgram& program,
                                                              TextureSamplerData& sampler, const nn::util::Float4& constant0,
                                                              const nn::util::Float4& constant1, bool bindsVertices);

/// A sphere of the colour through viewProjection * model (system program ColorQuad's default variation)
GUEST_REPLACE(agl_color_sphere_draw) void DrawColorSphere(DrawHolder& holder, const nn::util::Float4& color,
                                                          const nn::util::MatrixRowMajor4x3f& model,
                                                          const nn::util::MatrixRowMajor4x4f& viewProjection);
/// A sphere of two colours, top and bottom, through viewProjection * model (system program TopBottomColor)
GUEST_REPLACE(agl_two_color_sphere_draw) void DrawTwoColorSphere(DrawHolder& holder, const nn::util::Float4& top, const nn::util::Float4& bottom,
                                                                 const nn::util::MatrixRowMajor4x3f& model,
                                                                 const nn::util::MatrixRowMajor4x4f& viewProjection);
/// System program DevUtil's constants for a lit shape: model and view, projection * view * model, the two colours and
/// the up direction through the view, normalized (the engine's)
GUEST_CALL(agl_shaded_shape_constants_set) void SetShadedShapeConstants(DrawHolder& holder, const nn::util::MatrixRowMajor4x3f& model,
                                                                        const nn::util::MatrixRowMajor4x3f& view,
                                                                        const nn::util::MatrixRowMajor4x4f& projection,
                                                                        const nn::util::Float4& color, const nn::util::Float4& ambient,
                                                                        const nn::util::Float3& up);
/// System program DrawImm bound with the identity model and the view and projection (constants 0, 1, 2)
GUEST_REPLACE(agl_imm_matrices_set) void SetImmMatrices(DrawHolder& holder, const nn::util::MatrixRowMajor4x3f& view,
                                                        const nn::util::MatrixRowMajor4x4f& projection);
/// A capsule of the radius from `from` to `to` in the colour, its triangles or its lines (system program DrawCapsule)
GUEST_REPLACE(agl_capsule_draw) void DrawCapsule(f32 radius, DrawHolder& holder, const nn::util::Float3& from, const nn::util::Float3& to,
                                                 const nn::util::Float4& color, const nn::util::MatrixRowMajor4x3f& view,
                                                 const nn::util::MatrixRowMajor4x4f& projection, bool isSolid);
/// A spot light's cone of the angle and the length from the position along the direction, as lines in the colour
/// (system program LightPrePassDev; the lights' debug draws)
/// A movie camera's model at the camera matrix, scaled: a box for its body, a cone for its lens and two cylinders
/// for its reels, lit (system program DevUtil) or as lines in the colour (the triangles in half the colour), then the
/// camera's axes and the same at the position (the cameras' debug draw)
GUEST_REPLACE(agl_camera_model_draw) void DrawCameraModel(f32 scale, DrawHolder& holder, const nn::util::MatrixRowMajor4x3f& camera,
                                                          const nn::util::Float3& position, const nn::util::MatrixRowMajor4x3f& view,
                                                          const nn::util::MatrixRowMajor4x4f& projection, bool drawsLines,
                                                          const nn::util::Float4& color);
GUEST_REPLACE(agl_spot_light_draw) void DrawSpotLight(f32 angle, f32 length, DrawHolder& holder, const nn::util::Float3& position,
                                                      const nn::util::Float3& direction, const nn::util::Float4& color,
                                                      const nn::util::MatrixRowMajor4x3f& view, const nn::util::MatrixRowMajor4x4f& projection);
/// A light's direction at the origin, size long: a line and a lit cone along it in the colour, and when asked a lit
/// sphere at the origin lit from it (a light's debug marker; the light's back colour is passed, unread)
GUEST_REPLACE(agl_light_direction_draw) void DrawLightDirection(f32 size, DrawHolder& holder, const nn::util::Float3& direction,
                                                                const nn::util::Float4& color, const nn::util::Float4& backColor,
                                                                const nn::util::MatrixRowMajor4x3f& view,
                                                                const nn::util::MatrixRowMajor4x4f& projection, bool drawsSphere);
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

/// What the depth visualizer draws: a dynamic texture (bloom_debug_draw's records point at one)
struct GUEST_CLASS() DepthVisualizeSource {
    u8 reserved00[0x60];
    const DynamicTexture* pTexture;   // +0x60
};
static_assert(NN_OFFSETOF(DepthVisualizeSource, pTexture) == 0x60);

/// The most depth steps DrawDepthVisualized takes
constexpr u32 kMaxDepthVisualizeSteps = 32;

/// The source's texture over the viewport by system program DepthVisualize, between near and far, coloured by steps at
/// depths (ordered by their depths for the program); nothing without a texture
GUEST_REPLACE(agl_depth_visualize_draw) void DrawDepthVisualized(f32 near, f32 far, DrawHolder& holder, const DepthVisualizeSource& source,
                                                                 u32 stepCount, const f32* pDepths, const nn::util::Float4* pColors);

}  // namespace agl::record
