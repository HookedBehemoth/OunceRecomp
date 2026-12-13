#include "agl/agl_PrimitiveDraw.h"
#include "sead/sead_Math.h"

#include "agl/agl_DrawRecord.h"
#include "agl/agl_RecordSampler.h"
#include "agl/agl_TextureDraw.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/util/util_Math.h"
#include "nn/util/util_Matrix.h"

namespace agl::record {

namespace {

/// The rotation of a unit quaternion, as the engine inlines it
RotationMatrix MakeQuaternionRotation(const nn::util::Float4& q) {
    const f32 y2 = q.y + q.y, x2 = q.x + q.x, z2 = q.z + q.z, w2 = q.w + q.w;
    const f32 yy = q.y * y2, xx = q.x * x2, zz = q.z * z2;
    const f32 xy = q.y * x2, xz = q.z * x2, yz = y2 * q.z;
    const f32 zw = q.z * w2, xw = q.x * w2, yw = q.y * w2;
    return {{
        {(1.0f - yy) - zz, xy - zw, xz + yw},
        {xy + zw, (1.0f - xx) - zz, yz - xw},
        {xz - yw, yz + xw, (1.0f - xx) - yy},
    }};
}

/// System program DrawImm's constants
enum class ImmConstant : u32 {
    Model = 0,
    View = 1,
    Projection = 2,
    Color = 3,
    Positions = 4,
};

const ShaderProgram& GetImmProgram() { return GetSystemProgram(SystemShaderProgram::DrawImm); }


}  // namespace

bool SetConstantPositions(const ShaderProgram& program, DrawHolder& holder, u32 index, const nn::util::Float3* pPositions, s32 count) {
    ResolveProgram(program.state.lock, program);
    const u32& offset = program.pSlots38[program.slots38Count > index ? index : 0u].location;
    if (offset == LocationWord::kNone) return false;
    nn::util::Float4 positions[kMaxConstantPositions];
    for (s32 i = 0; i < count; i++) {
        positions[i].x = pPositions[i].x;
        positions[i].y = pPositions[i].y;
        positions[i].z = pPositions[i].z;
        positions[i].w = 0.0f;
    }
    constexpr u32 kOnePositionWords = 3;
    const u32 words = count == 1 ? kOnePositionWords : static_cast<u32>(count) * 4;
    SetConstantWords(offset, holder, words, positions);
    return true;
}

void DrawImmLine(f32 width, DrawHolder& holder, const nn::util::Float3& from, const nn::util::Float3& to, const nn::util::Float4& color) {
    const ShaderProgram& program = GetImmProgram();
    SetConstantVec4Copy(program, holder, ImmConstant::Color, &color.x);
    const nn::util::Float3 positions[2] = {from, to};
    SetConstantPositions(program, holder, ImmConstant::Positions, positions, 2);
    SetLineWidth(nullptr, holder, width);
    nn::gfx::CommandBuffer(holder.pCommands).Draw(nn::gfx::PrimitiveTopology_LineList, 2, 0);
}

void DrawImmTriangle(DrawHolder& holder, const nn::util::Float3& a, const nn::util::Float3& b, const nn::util::Float3& c,
                     const nn::util::Float4& color) {
    const ShaderProgram& program = GetImmProgram();
    SetConstantVec4Copy(program, holder, ImmConstant::Color, &color.x);
    const nn::util::Float3 positions[3] = {a, b, c};
    SetConstantPositions(program, holder, ImmConstant::Positions, positions, 3);
    nn::gfx::CommandBuffer(holder.pCommands).Draw(nn::gfx::PrimitiveTopology_TriangleList, 3, 0);
}

void DrawImmPoint(DrawHolder& holder, const nn::util::Float3& position, const nn::util::Float4& color, f32 size) {
    const ShaderProgram& program = GetImmProgram();
    SetConstantVec4Copy(program, holder, ImmConstant::Color, &color.x);
    const nn::util::Float3 positions[2] = {position, {size, 0.0f, 0.0f}};
    SetConstantPositions(program, holder, ImmConstant::Positions, positions, 2);
    nn::gfx::CommandBuffer(holder.pCommands).Draw(nn::gfx::PrimitiveTopology_PointList, 1, 0);
}

void BeginImmArc(f32 start, f32 end, f32 offset, DrawHolder& holder, u32* pSegmentCount, const nn::util::MatrixRowMajor4x3f& model,
                 const nn::util::MatrixRowMajor4x4f& viewProjection, const nn::util::Float4& color, u32 resolution) {
    enum class Constant : u32 { Matrix = 0, Range = 1, Color = 2 };
    constexpr f32 kTurn = 6.2831855f;   // 2 pi
    const nn::util::MatrixRowMajor4x4f matrix = nn::util::MatrixMultiplyFusedWLast(viewProjection, model);
    const f32 perTurn = static_cast<f32>(resolution);
    const f32 rounding = (perTurn + -1.0f) / (perTurn * perTurn);
    u32 segments = static_cast<u32>(nn::util::math::fma(end - start, perTurn, rounding));
    segments = segments > 1 ? segments : 1u;
    struct Range {
        f32 from, to, step, unused;
    } range;
    range.from = nn::util::math::fma(start, kTurn, offset);
    range.to = nn::util::math::fma(end, kTurn, offset);
    range.unused = 0.0f;
    *pSegmentCount = segments;
    range.step = (range.to - range.from) / static_cast<f32>(segments);
    const ShaderProgram& program = GetSystemProgram(SystemShaderProgram::DrawFan);
    BindProgram(program, holder);
    SetConstantMatrix44(program, holder, Constant::Matrix, &matrix.m[0][0]);
    SetConstantVec4(program, holder, Constant::Range, &range.from);
    SetConstantVec4Copy(program, holder, Constant::Color, &color.x);
    // (then an empty function of the game's, f_8353e700, on the holder)
}

void DrawImmArc(f32 start, f32 end, f32 offset, DrawHolder& holder, const nn::util::MatrixRowMajor4x3f& model,
                const nn::util::MatrixRowMajor4x4f& viewProjection, const nn::util::Float4& color, u32 resolution) {
    u32 segments;
    BeginImmArc(start, end, offset, holder, &segments, model, viewProjection, color, resolution);
    const u32 vertices = segments + 2;
    if (vertices == 0) return;
    nn::gfx::CommandBuffer(holder.pCommands).Draw(nn::gfx::PrimitiveTopology_LineStrip, static_cast<s32>(vertices), 0);
}

namespace {

void DrawSphereMesh(DrawHolder& holder) {
    const auto& arrays = static_cast<PrimitiveShapeVertexArrays*>(hr_pPrimitiveVertexArrays)->sphere;
    BindVertexStates(arrays, holder);
    BindVertexBuffers(arrays, holder);
    const IndexStream& sphere = static_cast<PrimitiveShapeMeshes*>(hr_pPrimitiveMeshes)->sphere;
    DrawIndices(sphere, holder, sphere.primitive, 1);
}

}  // namespace

void DrawColorSphere(DrawHolder& holder, const nn::util::Float4& color, const nn::util::MatrixRowMajor4x3f& model,
                     const nn::util::MatrixRowMajor4x4f& viewProjection) {
    enum class Constant : u32 { Matrix = 0, Color = 9 };
    const ShaderProgram& program = *GetSystemProgramVariations(SystemShaderProgram::ColorQuad).pDefault;
    BindProgram(program, holder);
    const nn::util::MatrixRowMajor4x4f matrix = nn::util::MatrixMultiplyFusedWLast(viewProjection, model);
    SetConstantMatrix44(program, holder, Constant::Matrix, &matrix.m[0][0]);
    SetConstantVec4Copy(program, holder, Constant::Color, &color.x);
    DrawSphereMesh(holder);
}

void DrawTwoColorSphere(DrawHolder& holder, const nn::util::Float4& top, const nn::util::Float4& bottom,
                        const nn::util::MatrixRowMajor4x3f& model, const nn::util::MatrixRowMajor4x4f& viewProjection) {
    enum class Constant : u32 { Matrix = 0, Top = 0x10, Bottom = 0x11 };
    const ShaderProgram& program = GetSystemProgram(SystemShaderProgram::TopBottomColor);
    BindProgram(program, holder);
    const nn::util::MatrixRowMajor4x4f matrix = nn::util::MatrixMultiplyFusedWLast(viewProjection, model);
    SetConstantMatrix44(program, holder, Constant::Matrix, &matrix.m[0][0]);
    SetConstantVec4Copy(program, holder, Constant::Top, &top.x);
    SetConstantVec4Copy(program, holder, Constant::Bottom, &bottom.x);
    DrawSphereMesh(holder);
}

void DrawShadedSphere(f32 radius, DrawHolder& holder, const nn::util::Float3& center, const nn::util::Float4& color,
                      const nn::util::MatrixRowMajor4x3f& view, const nn::util::MatrixRowMajor4x4f& projection) {
    constexpr nn::util::Float3 kUp = {0.0f, 1.0f, 0.0f};
    const f32 diameter = radius + radius;
    const f32 zero = diameter * 0.0f;   // (the diameter's sign)
    const nn::util::MatrixRowMajor4x3f model = {{
        {diameter, zero, zero, center.x},
        {zero, diameter, zero, center.y},
        {zero, zero, diameter, center.z},
    }};
    BindProgram(GetSystemProgram(SystemShaderProgram::DevUtil), holder);
    const auto& arrays = static_cast<PrimitiveShapeVertexArrays*>(hr_pPrimitiveVertexArrays)->shadedSphere;
    BindVertexStates(arrays, holder);
    BindVertexBuffers(arrays, holder);
    SetShadedShapeConstants(holder, model, view, projection, color, color, kUp);
    const IndexStream& sphere = static_cast<PrimitiveShapeMeshes*>(hr_pPrimitiveMeshes)->shadedSphere;
    DrawIndices(sphere, holder, sphere.primitive, 1);
}

void SetImmMatrices(DrawHolder& holder, const nn::util::MatrixRowMajor4x3f& view, const nn::util::MatrixRowMajor4x4f& projection) {
    const ShaderProgram& program = GetImmProgram();
    BindProgram(program, holder);
    const nn::util::MatrixRowMajor4x3f model = nn::util::MatrixRowMajor4x3f::Identity();
    SetConstantMatrix34(program, holder, ImmConstant::Model, &model.m[0][0]);
    SetConstantMatrix34(program, holder, ImmConstant::View, &view.m[0][0]);
    SetConstantMatrix44(program, holder, ImmConstant::Projection, &projection.m[0][0]);
}

void DrawCapsule(f32 radius, DrawHolder& holder, const nn::util::Float3& from, const nn::util::Float3& to, const nn::util::Float4& color,
                 const nn::util::MatrixRowMajor4x3f& view, const nn::util::MatrixRowMajor4x4f& projection, bool isSolid) {
    enum class Constant : u32 {
        Length = 0,     // projection * view * the model stretched to the length
        Diameter = 1,   // and to the diameter
        Color = 2,
        Stretch = 3,
    };
    constexpr f32 kEpsilon = 0.0001f;
    constexpr nn::util::Float3 kUp = {0.0f, 1.0f, 0.0f};
    const auto& meshes = *static_cast<PrimitiveShapeMeshes*>(hr_pPrimitiveMeshes);
    const auto& arrays = *static_cast<PrimitiveShapeVertexArrays*>(hr_pPrimitiveVertexArrays);
    const ShaderProgram& program = GetSystemProgram(SystemShaderProgram::DrawCapsule);

    nn::util::Float3 d = {to.x - from.x, to.y - from.y, to.z - from.z};
    const f32 length = NormalizeVector(&d);
    const auto near = [](f32 value) { return nn::util::math::fabs(value) <= kEpsilon; };
    if ((near(d.x + -1.0f) && near(d.y) && near(d.z)) || (near(d.x + 1.0f) && near(d.y) && near(d.z))) {
        d = {d.x >= 0.0f ? 1.0f : -1.0f, kEpsilon, kEpsilon};
        NormalizeVector(&d);
    }
    if (d.x == 0.0f && d.y == 0.0f && d.z == 0.0f) d = kUp;
    const f32 diameter = radius + radius;
    const nn::util::Float3 center = {(from.x + to.x) * 0.5f, (from.y + to.y) * 0.5f, (from.z + to.z) * 0.5f};
    nn::util::Float3 side = {nn::util::math::fma(d.y, 0.0f, d.z * -0.0f), d.z + d.x * -0.0f, nn::util::math::fma(d.x, 0.0f, -d.y)};
    NormalizeVector(&side);
    nn::util::Float3 other = {nn::util::math::fma(side.y, d.z, -(d.y * side.z)), nn::util::math::fma(side.z, d.x, -(d.z * side.x)),
                              nn::util::math::fma(side.x, d.y, -(d.x * side.y))};
    NormalizeVector(&other);
    const nn::util::MatrixRowMajor4x3f byDiameter = {{
        {diameter * side.x, diameter * d.x, diameter * other.x, center.x},
        {diameter * side.y, diameter * d.y, diameter * other.y, center.y},
        {diameter * side.z, diameter * d.z, diameter * other.z, center.z},
    }};
    const nn::util::MatrixRowMajor4x3f byLength = {{
        {diameter * side.x, length * d.x, diameter * other.x, center.x},
        {diameter * side.y, length * d.y, diameter * other.y, center.y},
        {diameter * side.z, length * d.z, diameter * other.z, center.z},
    }};
    const nn::util::MatrixRowMajor4x4f diameterMatrix =
        nn::util::MatrixMultiplyFusedWLast(projection, nn::util::MatrixMultiplyFusedWLast(view, byDiameter));
    const nn::util::MatrixRowMajor4x4f lengthMatrix =
        nn::util::MatrixMultiplyFusedWLast(projection, nn::util::MatrixMultiplyFusedWLast(view, byLength));

    BindProgram(program, holder);
    BindVertexStates(arrays.capsule, holder);
    BindVertexBuffers(arrays.capsule, holder);
    SetConstantMatrix44(program, holder, Constant::Length, &lengthMatrix.m[0][0]);
    SetConstantMatrix44(program, holder, Constant::Diameter, &diameterMatrix.m[0][0]);
    SetConstantVec4Copy(program, holder, Constant::Color, &color.x);
    SetConstantFloat(program, holder, Constant::Stretch, nn::util::math::fma(length / diameter, 0.5f, -0.5f));
    SetLineWidth(nullptr, holder, 1.0f);
    const IndexStream& mesh = isSolid ? meshes.capsules[0] : meshes.capsuleLines[0];
    DrawIndices(mesh, holder, mesh.primitive, 1);
}

void DrawAxes(DrawHolder& holder, const nn::util::MatrixRowMajor4x3f& matrix, f32 length, f32 width, f32 alpha) {
    const auto& m = matrix.m;
    const nn::util::Float3 origin = {m[0][3], m[1][3], m[2][3]};
    const nn::util::Float4 colors[3] = {{1.0f, 0.0f, 0.0f, alpha}, {0.0f, 1.0f, 0.0f, alpha}, {0.0f, 0.0f, 1.0f, alpha}};
    for (s32 axis = 0; axis < 3; axis++) {
        const nn::util::Float3 end = {origin.x + length * m[0][axis], origin.y + length * m[1][axis], origin.z + length * m[2][axis]};
        DrawImmLine(width, holder, origin, end, colors[axis]);
    }
}

void DrawCameraModel(f32 scale, DrawHolder& holder, const nn::util::MatrixRowMajor4x3f& camera, const nn::util::Float3& position,
                     const nn::util::MatrixRowMajor4x3f& view, const nn::util::MatrixRowMajor4x4f& projection, bool drawsLines,
                     const nn::util::Float4& color) {
    using nn::util::MatrixMultiplyFusedWLast;
    using Matrix = nn::util::MatrixRowMajor4x3f;
    constexpr nn::util::Float3 kLight = {-1.0f, -1.0f, -1.0f};
    constexpr u32 kQuarterTurn = 1u << 30;   // (an angle index)
    const auto translation = [](f32 x, f32 y, f32 z) {
        return Matrix{{{1.0f, 0.0f, 0.0f, x}, {0.0f, 1.0f, 0.0f, y}, {0.0f, 0.0f, 1.0f, z}}};
    };
    const auto scaling = [](f32 x, f32 y, f32 z, f32 zOffset) {
        return Matrix{{{x, 0.0f, 0.0f, 0.0f}, {0.0f, y, 0.0f, 0.0f}, {0.0f, 0.0f, z, zOffset}}};
    };
    const auto& meshes = *static_cast<PrimitiveShapeMeshes*>(hr_pPrimitiveMeshes);
    const auto& arrays = *static_cast<PrimitiveShapeVertexArrays*>(hr_pPrimitiveVertexArrays);

    const Matrix model = MatrixMultiplyFusedWLast(camera, scaling(scale, scale, scale, 0.0f));
    nn::util::Float4 shapeColor;
    const IndexStream* pBox;
    const IndexStream* pLens;
    const IndexStream* pReel;
    if (drawsLines) {
        shapeColor = color;
        pBox = &meshes.boxLines;
        pLens = &meshes.coneLines[1];
        pReel = &meshes.cylinderLines[1];
    } else {
        shapeColor = {color.x * 0.5f, color.y * 0.5f, color.z * 0.5f, color.w};
        pBox = &meshes.boxTriangles;
        pLens = &meshes.cones[1];
        pReel = &meshes.cylinders[1];
    }
    BindProgram(GetSystemProgram(SystemShaderProgram::DevUtil), holder);
    const Matrix body = MatrixMultiplyFusedWLast(model, scaling(1.0f, 1.0f, 1.0f, 2.25f));
    SetShadedShapeConstants(holder, MatrixMultiplyFusedWLast(body, scaling(1.0f, 1.5f, 2.0f, 0.0f)), view, projection, shapeColor, color,
                            kLight);
    BindVertexStates(arrays.boxMeshVertices, holder);
    BindVertexBuffers(arrays.boxMeshVertices, holder);
    DrawIndices(*pBox, holder, pBox->primitive, 1);

    const Matrix lens = MatrixMultiplyFusedWLast(translation(0.0f, 0.0f, -1.5f), sead::MakeRotationIdx(kQuarterTurn, 0, 0));
    SetShadedShapeConstants(holder, MatrixMultiplyFusedWLast(body, MatrixMultiplyFusedWLast(lens, scaling(1.0f, 1.5f, 1.0f, 0.0f))), view,
                            projection, shapeColor, color, kLight);
    BindVertexStates(arrays.cone, holder);
    BindVertexBuffers(arrays.cone, holder);
    DrawIndices(*pLens, holder, pLens->primitive, 1);

    const Matrix reelTurn = sead::MakeRotationIdx(0, 0, kQuarterTurn);
    BindVertexStates(arrays.cylinder, holder);
    BindVertexBuffers(arrays.cylinder, holder);
    const Matrix reelScale = scaling(1.2f, 0.6f, 1.2f, 0.0f);
    for (const f32 z : {-0.6f, 0.6f}) {
        const Matrix reel = MatrixMultiplyFusedWLast(translation(0.0f, 1.35f, z), reelTurn);
        SetShadedShapeConstants(holder, MatrixMultiplyFusedWLast(body, MatrixMultiplyFusedWLast(reel, reelScale)), view, projection,
                                shapeColor, color, kLight);
        DrawIndices(*pReel, holder, pReel->primitive, 1);
    }

    Matrix atPosition = model;
    atPosition.m[0][3] = position.x;
    atPosition.m[1][3] = position.y;
    atPosition.m[2][3] = position.z;
    SetImmMatrices(holder, view, projection);
    DrawAxes(holder, atPosition, 1.0f, 1.0f, 1.0f);
    DrawAxes(holder, model, 1.0f, 1.0f, 1.0f);
}

void DrawSpotLight(f32 angle, f32 length, DrawHolder& holder, const nn::util::Float3& position, const nn::util::Float3& direction,
                   const nn::util::Float4& color, const nn::util::MatrixRowMajor4x3f& view, const nn::util::MatrixRowMajor4x4f& projection) {
    enum class Constant : u32 { Matrix = 0, Color = 1, Spread = 2 };
    constexpr nn::util::Float3 kDown = {-0.0f, -1.0f, -0.0f};
    const auto& meshes = *static_cast<PrimitiveShapeMeshes*>(hr_pPrimitiveMeshes);
    const auto& arrays = *static_cast<PrimitiveShapeVertexArrays*>(hr_pPrimitiveVertexArrays);
    const auto diagonal = [](f32 x, f32 y, f32 z) {
        return nn::util::MatrixRowMajor4x3f{{{x, 0.0f, 0.0f, 0.0f}, {0.0f, y, 0.0f, 0.0f}, {0.0f, 0.0f, z, 0.0f}}};
    };

    nn::util::Float3 d = direction;
    NormalizeVector(&d);
    nn::util::Float4 q;
    MakeVectorRotation(&q, kDown, d);
    const RotationMatrix r = MakeQuaternionRotation(q);
    const nn::util::MatrixRowMajor4x3f rotation = {{
        {r.rows[0].x, r.rows[0].y, r.rows[0].z, 0.0f},
        {r.rows[1].x, r.rows[1].y, r.rows[1].z, 0.0f},
        {r.rows[2].x, r.rows[2].y, r.rows[2].z, 0.0f},
    }};
    const nn::util::MatrixRowMajor4x3f translation = {{
        {1.0f, 0.0f, 0.0f, position.x},
        {0.0f, 1.0f, 0.0f, position.y},
        {0.0f, 0.0f, 1.0f, position.z},
    }};
    nn::util::MatrixRowMajor4x3f model = nn::util::MatrixMultiplyFusedWLast(translation, rotation);
    const f32 halfSecant = 1.0f / nn::util::math::cos(angle * 0.5f);
    const f32 scale = halfSecant * nn::util::math::cos(angle);
    model = nn::util::MatrixMultiplyFusedWLast(model, diagonal(scale, scale, scale));
    const f32 spread = halfSecant / scale + -1.0f;
    model = nn::util::MatrixMultiplyFusedWLast(model, diagonal(length, length, length));
    const f32 tangent = nn::util::math::tan(angle);
    const f32 width = tangent + tangent;
    model = nn::util::MatrixMultiplyFusedWLast(model, diagonal(width, 1.0f, width));
    const nn::util::MatrixRowMajor4x3f fromApex = {{
        {1.0f, 0.0f, 0.0f, 0.0f},
        {0.0f, 1.0f, 0.0f, -0.5f},
        {0.0f, 0.0f, 1.0f, 0.0f},
    }};
    model = nn::util::MatrixMultiplyFusedWLast(model, fromApex);

    const ShaderProgram& program = GetSystemProgram(SystemShaderProgram::LightPrePassDev);
    BindProgram(program, holder);
    BindVertexStates(arrays.cone, holder);
    BindVertexBuffers(arrays.cone, holder);
    const nn::util::MatrixRowMajor4x4f matrix = nn::util::MatrixMultiplyFusedWLast(projection, nn::util::MatrixMultiplyFusedWLast(view, model));
    SetConstantMatrix44(program, holder, Constant::Matrix, &matrix.m[0][0]);
    SetConstantVec4Copy(program, holder, Constant::Color, &color.x);
    SetConstantFloat(program, holder, Constant::Spread, spread);
    DrawIndices(meshes.coneLines[2], holder, meshes.coneLines[2].primitive, 1);
}

void DrawLightDirection(f32 size, DrawHolder& holder, const nn::util::Float3& direction, const nn::util::Float4& color, const nn::util::Float4& backColor,
                        const nn::util::MatrixRowMajor4x3f& view, const nn::util::MatrixRowMajor4x4f& projection, bool drawsSphere) {
    constexpr f32 kConeRadius = 0.1f;
    constexpr f32 kConeHeight = 0.2f;
    constexpr f32 kSphereRadius = 0.95f;   // of the cone's
    constexpr f32 kAlmostOne = 0.9999999f;
    constexpr u32 kColorMask_Rgb = 7;
    constexpr nn::util::Float4 kBlack = {0.0f, 0.0f, 0.0f, 1.0f};
    constexpr nn::util::Float3 kLight = {-1.0f, -1.0f, -1.0f};
    static_cast<void>(backColor);
    const auto& meshes = *static_cast<PrimitiveShapeMeshes*>(hr_pPrimitiveMeshes);
    const auto& arrays = *static_cast<PrimitiveShapeVertexArrays*>(hr_pPrimitiveVertexArrays);
    const ShaderProgram& program = GetSystemProgram(SystemShaderProgram::DevUtil);

    nn::util::Float3 d = direction;
    NormalizeVector(&d);
    const f32 radius = size * kConeRadius;
    DrawState state;
    Initialize(state);
    state.colorMask = (state.colorMask & ~0xfu) | kColorMask_Rgb;
    Apply(state, holder);
    SetImmMatrices(holder, view, projection);
    const nn::util::Float3 from = {-(radius * d.x), -(radius * d.y), -(radius * d.z)};
    const nn::util::Float3 to = {size * d.x * -0.5f, size * d.y * -0.5f, size * d.z * -0.5f};
    DrawImmLine(1.0f, holder, from, to, color);

    // two directions across it
    nn::util::Float3 side;     // the cone's x
    nn::util::Float3 other;    // and z
    if (nn::util::math::fabs(d.z) < kAlmostOne) {
        side = {d.y + -d.z * 0.0f, nn::util::math::fma(d.z, 0.0f, -d.x), nn::util::math::fma(d.x, 0.0f, d.y * -0.0f)};
        NormalizeVector(&side);
        other = {nn::util::math::fma(side.y, d.z, -(d.y * side.z)), nn::util::math::fma(side.z, d.x, -(d.z * side.x)),
                 nn::util::math::fma(side.x, d.y, -(d.x * side.y))};
        NormalizeVector(&other);
    } else {
        other = {nn::util::math::fma(d.z, 0.0f, d.y * -0.0f), nn::util::math::fma(d.x, 0.0f, -d.z), d.y + d.x * -0.0f};
        NormalizeVector(&other);
        side = {nn::util::math::fma(d.y, other.z, -(other.y * d.z)), nn::util::math::fma(d.z, other.x, -(other.z * d.x)),
                nn::util::math::fma(d.x, other.y, -(other.x * d.y))};
        NormalizeVector(&side);
    }
    const nn::util::MatrixRowMajor4x3f basis = {{
        {side.x, d.x, other.x, 0.0f},
        {side.y, d.y, other.y, 0.0f},
        {side.z, d.z, other.z, 0.0f},
    }};
    const nn::util::MatrixRowMajor4x3f lift = {{
        {1.0f, 0.0f, 0.0f, 0.0f},
        {0.0f, 1.0f, 0.0f, -(size * kConeRadius) - radius},
        {0.0f, 0.0f, 1.0f, 0.0f},
    }};
    const nn::util::MatrixRowMajor4x3f scale = {{
        {radius, 0.0f, 0.0f, 0.0f},
        {0.0f, size * kConeHeight, 0.0f, 0.0f},
        {0.0f, 0.0f, radius, 0.0f},
    }};
    const nn::util::MatrixRowMajor4x3f cone = nn::util::MatrixMultiplyFusedWLast(nn::util::MatrixMultiplyFusedWLast(basis, lift), scale);
    BindProgram(program, holder);
    BindVertexStates(arrays.cone, holder);
    BindVertexBuffers(arrays.cone, holder);
    SetShadedShapeConstants(holder, cone, view, projection, kBlack, color, kLight);
    DrawIndices(meshes.cones[1], holder, meshes.cones[1].primitive, 1);
    if (!drawsSphere) return;

    BindVertexStates(arrays.shadedSphere, holder);
    BindVertexBuffers(arrays.shadedSphere, holder);
    const f32 sphereRadius = radius * kSphereRadius;
    const f32 diameter = sphereRadius + sphereRadius;
    const nn::util::MatrixRowMajor4x3f sphere = {{
        {diameter, 0.0f, 0.0f, 0.0f},
        {0.0f, diameter, 0.0f, 0.0f},
        {0.0f, 0.0f, diameter, 0.0f},
    }};
    SetShadedShapeConstants(holder, sphere, view, projection, kBlack, color, d);
    DrawIndices(meshes.shadedSphereB, holder, meshes.shadedSphereB.primitive, 1);
}

void DrawShadedArrow(f32 radius, DrawHolder& holder, const nn::util::Float3& from, const nn::util::Float3& to, const nn::util::Float4& color,
                     const nn::util::Float4& ambient, const nn::util::MatrixRowMajor4x3f& view, const nn::util::MatrixRowMajor4x4f& projection) {
    constexpr nn::util::Float3 kUp = {0.0f, 1.0f, 0.0f};
    constexpr nn::util::Float3 kLight = {-1.0f, -1.0f, -1.0f};
    constexpr f32 kHalfTurn = 3.1415927f;
    const auto& meshes = *static_cast<PrimitiveShapeMeshes*>(hr_pPrimitiveMeshes);
    const auto& arrays = *static_cast<PrimitiveShapeVertexArrays*>(hr_pPrimitiveVertexArrays);
    const ShaderProgram& program = GetSystemProgram(SystemShaderProgram::DevUtil);

    const nn::util::Float3 delta = {to.x - from.x, to.y - from.y, to.z - from.z};
    nn::util::Float3 direction = delta;
    NormalizeVector(&direction);
    nn::util::Float4 q;
    const bool isTurned = MakeVectorRotation(&q, kUp, direction);
    RotationMatrix r = MakeQuaternionRotation(q);
    if (!isTurned) MakeAxisRotation(kHalfTurn, &r, kUp);

    const f32 length = nn::util::math::sqrt(nn::util::math::fma(delta.z, delta.z, nn::util::math::fma(delta.x, delta.x, delta.y * delta.y)));
    const f32 over = length - radius;
    const f32 shaft = over > 0.0f ? over : 0.0f;   // (fmaxnm with 0)
    const nn::util::Float3 base = {shaft * direction.x + from.x, shaft * direction.y + from.y, shaft * direction.z + from.z};

    BindProgram(program, holder);
    const f32 headRadius = radius + radius;
    const nn::util::MatrixRowMajor4x3f head = {{
        {headRadius * r.rows[0].x, headRadius * r.rows[0].y, headRadius * r.rows[0].z, (base.x + to.x) * 0.5f},
        {headRadius * r.rows[1].x, headRadius * r.rows[1].y, headRadius * r.rows[1].z, (base.y + to.y) * 0.5f},
        {headRadius * r.rows[2].x, headRadius * r.rows[2].y, headRadius * r.rows[2].z, (base.z + to.z) * 0.5f},
    }};
    SetShadedShapeConstants(holder, head, view, projection, color, ambient, kLight);
    BindVertexStates(arrays.cone, holder);
    BindVertexBuffers(arrays.cone, holder);
    DrawIndices(meshes.cones[1], holder, meshes.cones[1].primitive, 1);

    const nn::util::MatrixRowMajor4x3f body = {{
        {radius * r.rows[0].x, shaft * r.rows[0].y, radius * r.rows[0].z, (base.x + from.x) * 0.5f},
        {radius * r.rows[1].x, shaft * r.rows[1].y, radius * r.rows[1].z, (base.y + from.y) * 0.5f},
        {radius * r.rows[2].x, shaft * r.rows[2].y, radius * r.rows[2].z, (base.z + from.z) * 0.5f},
    }};
    SetShadedShapeConstants(holder, body, view, projection, color, ambient, kLight);
    BindVertexStates(arrays.cylinder, holder);
    BindVertexBuffers(arrays.cylinder, holder);
    DrawIndices(meshes.cylinders[1], holder, meshes.cylinders[1].primitive, 1);
}

void DrawTexturedShape(const tera::DrawGlobals* pGlobals, DrawHolder& holder, const ShaderProgram& program, TextureSamplerData& sampler,
                       const nn::util::Float4& constant0, const nn::util::Float4& constant1, bool bindsVertices) {
    static_cast<void>(pGlobals);
    SetConstantVec4(program, holder, 0, &constant0.x);
    SetConstantVec4(program, holder, 1, &constant1.x);
    BindTexture(program, holder, 0, sampler);
    const auto& arrays = *static_cast<PrimitiveShapeVertexArrays*>(hr_pPrimitiveVertexArrays);
    if (bindsVertices) {
        BindVertexStates(arrays.sphere, holder);
        BindVertexBuffers(arrays.sphere, holder);
    }
    const IndexStream& indices = static_cast<PrimitiveShapeMeshes*>(hr_pPrimitiveMeshes)->sphere;
    DrawIndices(indices, holder, indices.primitive, 1);
}

void DrawIndexRange(const IndexStream& indices, DrawHolder& holder, u32 first, u32 count, u32 instances, s32 baseVertex, u32 baseInstance) {
    if (count == 0) return;
    const u64 address = nn::gfx::Buffer::GetAddress(&indices.buffer) + static_cast<u32>(indices.indexSize * first);
    nn::gfx::CommandBuffer cmd(holder.pCommands);
    if (instances > 1 || baseInstance != 0) {
        cmd.DrawElements(indices.primitive, indices.indexType, address, static_cast<s32>(count), static_cast<s32>(instances), baseVertex,
                         static_cast<s32>(baseInstance));
    } else if (baseVertex != 0) {
        cmd.DrawElements(indices.primitive, indices.indexType, address, static_cast<s32>(count), 1, baseVertex, 0);
    } else {
        cmd.DrawElements(indices.primitive, indices.indexType, address, static_cast<s32>(count));
    }
}

void DrawDepthVisualized(f32 near, f32 far, DrawHolder& holder, const DepthVisualizeSource& source, u32 stepCount, const f32* pDepths,
                         const nn::util::Float4* pColors) {
    enum Constant : u32 { Constant_Near, Constant_Far, Constant_Depths, Constant_Colors, Constant_StepCount };
    constexpr u32 kSlot_Depth = 0;
    if (source.pTexture == nullptr) return;
    Sampler sampler(false);
    sampler.Set(static_cast<const TextureData*>(source.pTexture));
    DrawState state;
    Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags |= 1u;
    Apply(state, holder);

    // each step at the place of its depth among the others (the program's steps go from near to far)
    nn::util::Float4 depths[kMaxDepthVisualizeSteps] = {};
    nn::util::Float4 colors[kMaxDepthVisualizeSteps];
    for (auto& color : colors) color = {0.0f, 0.0f, 0.0f, 1.0f};
    for (u32 i = 0; i < stepCount; i++) {
        u32 rank = 0;
        for (u32 k = 0; k < stepCount; k++) {
            if (i != k && pDepths[k] < pDepths[i]) rank++;
        }
        depths[rank].x = pDepths[i];
        colors[rank] = pColors[i];
    }
    const ShaderProgram& program = GetSystemProgram(SystemShaderProgram::DepthVisualize);
    BindProgram(program, holder);
    SetConstantFloat(program, holder, Constant_Near, near);
    SetConstantFloat(program, holder, Constant_Far, far);
    SetConstantWord(program, holder, Constant_StepCount, stepCount);
    SetConstant(holder, program, Constant_Depths, depths, sizeof(nn::util::Float4) * stepCount);
    SetConstant(holder, program, Constant_Colors, colors, sizeof(nn::util::Float4) * stepCount);
    BindTexture(program, holder, kSlot_Depth, sampler.Get());
    BindVertexStates(GetShapeVertexArrays().screenQuad, holder);
    BindVertexBuffers(GetShapeVertexArrays().screenQuad, holder);
    const auto& indices = GetShapeMeshes().screenQuad;
    DrawIndices(indices, holder, indices.primitive, 1);
}

u32 StreamIndexRange::DrawPartOwn(DrawHolder& holder, u32 firstOffset, u32 count, u32 instances, s32 baseVertexOffset, u32 baseInstance) {
    if (count == 0) return count;
    DrawIndexRange(*pIndices, holder, firstIndex + firstOffset, count, instances, baseVertex + baseVertexOffset, baseInstance);
    return count;
}

// (the game inlines DrawPartOwn when the slot is its own)
u32 StreamIndexRange::Draw(DrawHolder& holder, u32 baseInstance) {
    return DrawPart(holder, 0, indexCount, 1, 0, baseInstance);
}

}  // namespace agl::record
