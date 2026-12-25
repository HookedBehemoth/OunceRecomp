#include "agl/agl_PrimitiveShape.h"

#include "agl/agl_Draw.h"
#include "agl/agl_GPUMemBlock.h"
#include "agl/agl_SystemInit.h"
#include "nn/gfx/gfx_NvnObject.h"
#include "nn/util/util_Arithmetic.h"
#include "nn/util/util_Math.h"
#include "nn/util/util_MinMax.h"
#include "sead/sead_Math.h"

#include <bit>
#include <iterator>

namespace agl {

namespace {

using nn::gfx::DrawPrimitive;
using nn::util::Float2;
using nn::util::Float3;
using nn::util::math::fma;

constexpr f32 kPi = 3.1415927f;
constexpr f32 kTwoPi = 6.2831855f;

// The rings of the round shapes
constexpr u32 kSegments = 32;
constexpr f32 kInvSegments = 0.03125f;
constexpr u32 kSphereRings = 16;
constexpr u32 kHemisphereRings = 9;
constexpr u32 kCylinderRings = 17;        // of the side
constexpr u32 kConeRings = 17;            // of the side, the first at the apex
constexpr u32 kTorusRings = kSegments + 1;   // the last at the first's place
constexpr u32 kCapsuleCapRings = 7;       // of a cap, without its pole and without the side's ring it ends at
constexpr u32 kCapsuleSideRings = 9;

// The first vertices of the shapes' parts
constexpr u32 kDiscCenter = kSegments;
constexpr u32 kSphereBottom = kSphereRings * kSegments;
constexpr u32 kSphereTop = kSphereBottom + 1;
constexpr u32 kHemisphereTop = kHemisphereRings * kSegments;
constexpr u32 kCylinderTopRim = 1;        // (the top's center is 0)
constexpr u32 kCylinderSide = kCylinderTopRim + kSegments;
constexpr u32 kCylinderSideEnd = kCylinderSide + (kCylinderRings - 1) * kSegments;
constexpr u32 kCylinderBottomRim = kCylinderSideEnd + kSegments;
constexpr u32 kCylinderBottom = kCylinderBottomRim + kSegments;
constexpr u32 kCapsuleTopCap = 1;         // (the top pole is 0)
constexpr u32 kCapsuleSide = kCapsuleTopCap + kCapsuleCapRings * kSegments;
constexpr u32 kCapsuleBottomCap = kCapsuleSide + kCapsuleSideRings * kSegments;
constexpr u32 kCapsuleBottom = kCapsuleBottomCap + kCapsuleCapRings * kSegments;
constexpr u32 kConeSideEnd = (kConeRings - 1) * kSegments;
constexpr u32 kConeBottomRim = kConeSideEnd + kSegments;
constexpr u32 kConeBottom = kConeBottomRim + kSegments;

/// The parts an edge of the icosahedron is divided in at a level
constexpr u32 GetIcosphereDivisions(u32 level) { return 4u >> level; }
/// A divided face's vertices: rows of 1, 2, ... divisions + 1
constexpr u32 GetIcosphereFaceVertexCount(u32 divisions) { return (divisions + 1) * (divisions + 2) / 2; }
/// The first vertex of a level
constexpr u32 GetIcosphereFirstVertex(u32 level) {
    u32 first = 0;
    for (u32 i = 0; i < level; ++i) first += GetIcosphereFaceVertexCount(GetIcosphereDivisions(i)) * IcosahedronFaceCount;
    return first;
}
/// The first vertex of a divided face's row, from the face's first
constexpr u32 GetIcosphereRow(u32 row) { return row * (row + 1) / 2; }

// ---- The vertices

/// A half as agl converts it; a NaN becomes a quiet (0x7fff) or signalling (0x7dff) half NaN of the same sign
nn::util::Float16 ToHalf(f32 value) {
    const u32 bits = std::bit_cast<u32>(value);
    const u16 sign = static_cast<u16>((bits >> 16) & 0x8000u);
    const u32 exponent = (bits >> 23) & 0xffu;
    const u32 mantissa = bits & 0x7fffffu;
    if (exponent == 0xffu) {
        if (mantissa == 0) return nn::util::Float16::FromBits(sign | 0x7c00u);
        return nn::util::Float16::FromBits(sign | (mantissa < 0x400000u ? 0x7dffu : 0x7fffu));
    }
    if (exponent > 127u + 15u) return nn::util::Float16::FromBits(sign | 0x7c00u);
    if (exponent > 127u - 15u) {
        return nn::util::Float16::FromBits(static_cast<u16>(sign | (exponent - (127u - 15u)) << 10 | mantissa >> 13));
    }
    return nn::util::Float16::FromBits(sign);
}

/// A vertex as the tables below give it
struct VertexSource {
    Float3 position;
    Float3 normal;
    Float2 uv;
};

constexpr VertexSource kQuadVertices[] = {
    {{-0.5f, 0.5f, 0.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f}},
    {{0.5f, 0.5f, 0.0f}, {0.0f, 0.0f, 1.0f}, {1.0f, 0.0f}},
    {{-0.5f, -0.5f, 0.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 1.0f}},
    {{0.5f, -0.5f, 0.0f}, {0.0f, 0.0f, 1.0f}, {1.0f, 1.0f}},
};

constexpr VertexSource kScreenQuadVertices[] = {
    {{-0.5f, 0.5f, 0.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f}},
    {{1.5f, 0.5f, 0.0f}, {0.0f, 0.0f, 1.0f}, {2.0f, 0.0f}},
    {{-0.5f, -1.5f, 0.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 2.0f}},
};

constexpr VertexSource kBoxVertices[] = {
    {{-0.5f, 0.5f, 0.5f}, {-1.0f, 0.0f, 0.0f}, {0.0f, 0.0f}},
    {{-0.5f, 0.5f, -0.5f}, {-1.0f, 0.0f, 0.0f}, {1.0f, 0.0f}},
    {{-0.5f, -0.5f, 0.5f}, {-1.0f, 0.0f, 0.0f}, {0.0f, 1.0f}},
    {{-0.5f, -0.5f, -0.5f}, {-1.0f, 0.0f, 0.0f}, {1.0f, 1.0f}},
    {{0.5f, 0.5f, -0.5f}, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f}},
    {{0.5f, 0.5f, 0.5f}, {1.0f, 0.0f, 0.0f}, {1.0f, 0.0f}},
    {{0.5f, -0.5f, -0.5f}, {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f}},
    {{0.5f, -0.5f, 0.5f}, {1.0f, 0.0f, 0.0f}, {1.0f, 1.0f}},
    {{0.5f, -0.5f, 0.5f}, {0.0f, -1.0f, 0.0f}, {0.0f, 0.0f}},
    {{-0.5f, -0.5f, 0.5f}, {0.0f, -1.0f, 0.0f}, {1.0f, 0.0f}},
    {{0.5f, -0.5f, -0.5f}, {0.0f, -1.0f, 0.0f}, {0.0f, 1.0f}},
    {{-0.5f, -0.5f, -0.5f}, {0.0f, -1.0f, 0.0f}, {1.0f, 1.0f}},
    {{0.5f, 0.5f, 0.5f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f}},
    {{0.5f, 0.5f, -0.5f}, {0.0f, 1.0f, 0.0f}, {1.0f, 0.0f}},
    {{-0.5f, 0.5f, 0.5f}, {0.0f, 1.0f, 0.0f}, {0.0f, 1.0f}},
    {{-0.5f, 0.5f, -0.5f}, {0.0f, 1.0f, 0.0f}, {1.0f, 1.0f}},
    {{-0.5f, 0.5f, -0.5f}, {0.0f, 0.0f, -1.0f}, {0.0f, 0.0f}},
    {{0.5f, 0.5f, -0.5f}, {0.0f, 0.0f, -1.0f}, {1.0f, 0.0f}},
    {{-0.5f, -0.5f, -0.5f}, {0.0f, 0.0f, -1.0f}, {0.0f, 1.0f}},
    {{0.5f, -0.5f, -0.5f}, {0.0f, 0.0f, -1.0f}, {1.0f, 1.0f}},
    {{0.5f, 0.5f, 0.5f}, {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f}},
    {{-0.5f, 0.5f, 0.5f}, {0.0f, 0.0f, 1.0f}, {1.0f, 0.0f}},
    {{0.5f, -0.5f, 0.5f}, {0.0f, 0.0f, 1.0f}, {0.0f, 1.0f}},
    {{-0.5f, -0.5f, 0.5f}, {0.0f, 0.0f, 1.0f}, {1.0f, 1.0f}},
};

constexpr f32 kInvSqrt3 = 0.57735026f;
constexpr VertexSource kPyramidVertices[] = {
    {{0.0f, -0.0f, -0.5f}, {0.0f, -1.0f, 0.0f}, {0.5f, 1.0f}},
    {{0.5f, -0.0f, 0.0f}, {0.0f, -1.0f, 0.0f}, {1.0f, 0.5f}},
    {{-0.5f, -0.0f, 0.0f}, {0.0f, -1.0f, 0.0f}, {0.0f, 0.5f}},
    {{0.0f, -0.0f, 0.5f}, {0.0f, -1.0f, 0.0f}, {0.5f, 0.0f}},
    {{0.0f, -0.0f, -0.5f}, {-kInvSqrt3, kInvSqrt3, -kInvSqrt3}, {0.0f, 1.0f}},
    {{-0.5f, -0.0f, 0.0f}, {-kInvSqrt3, kInvSqrt3, -kInvSqrt3}, {1.0f, 1.0f}},
    {{0.0f, 0.5f, 0.0f}, {-kInvSqrt3, kInvSqrt3, -kInvSqrt3}, {0.5f, 0.0f}},
    {{-0.5f, -0.0f, 0.0f}, {-kInvSqrt3, kInvSqrt3, kInvSqrt3}, {0.0f, 1.0f}},
    {{0.0f, -0.0f, 0.5f}, {-kInvSqrt3, kInvSqrt3, kInvSqrt3}, {1.0f, 1.0f}},
    {{0.0f, 0.5f, 0.0f}, {-kInvSqrt3, kInvSqrt3, kInvSqrt3}, {0.5f, 0.0f}},
    {{0.0f, -0.0f, 0.5f}, {kInvSqrt3, kInvSqrt3, kInvSqrt3}, {0.0f, 1.0f}},
    {{0.5f, -0.0f, 0.0f}, {kInvSqrt3, kInvSqrt3, kInvSqrt3}, {1.0f, 1.0f}},
    {{0.0f, 0.5f, 0.0f}, {kInvSqrt3, kInvSqrt3, kInvSqrt3}, {0.5f, 0.0f}},
    {{0.5f, -0.0f, 0.0f}, {kInvSqrt3, kInvSqrt3, -kInvSqrt3}, {0.0f, 1.0f}},
    {{0.0f, -0.0f, -0.5f}, {kInvSqrt3, kInvSqrt3, -kInvSqrt3}, {1.0f, 1.0f}},
    {{0.0f, 0.5f, 0.0f}, {kInvSqrt3, kInvSqrt3, -kInvSqrt3}, {0.5f, 0.0f}},
};

/// The icosahedron's corners, a rectangle in each of the planes of the axes, and its faces' corners
constexpr f32 kIcosahedronLong = 0.8506508f;
constexpr f32 kIcosahedronShort = 0.5257311f;
constexpr Float3 kIcosahedronCorners[] = {
    {kIcosahedronLong, 0.0f, kIcosahedronShort},   {kIcosahedronLong, 0.0f, -kIcosahedronShort},
    {-kIcosahedronLong, 0.0f, kIcosahedronShort},  {-kIcosahedronLong, 0.0f, -kIcosahedronShort},
    {kIcosahedronShort, kIcosahedronLong, 0.0f},   {kIcosahedronShort, -kIcosahedronLong, 0.0f},
    {-kIcosahedronShort, kIcosahedronLong, 0.0f},  {-kIcosahedronShort, -kIcosahedronLong, 0.0f},
    {0.0f, kIcosahedronShort, kIcosahedronLong},   {0.0f, kIcosahedronShort, -kIcosahedronLong},
    {0.0f, -kIcosahedronShort, kIcosahedronLong},  {0.0f, -kIcosahedronShort, -kIcosahedronLong},
};
constexpr u8 kIcosahedronFaces[IcosahedronFaceCount][3] = {
    {0, 1, 4},   {1, 0, 5},   {3, 2, 6},   {2, 3, 7},    // the pairs of faces at the rectangles' short edges
    {4, 6, 8},   {6, 4, 9},   {7, 5, 10},  {5, 7, 11},
    {8, 10, 0},  {10, 8, 2},  {11, 9, 1},  {9, 11, 3},
    {0, 4, 8},   {1, 9, 4},   {0, 10, 5},  {1, 5, 11},   // the faces between them
    {2, 8, 6},   {3, 6, 9},   {2, 7, 10},  {3, 11, 7},
};
/// The faces before this one have two edges no face before them has drawn (the pairs' first faces three)
constexpr u32 kIcosahedronPairedFaceCount = 12;

struct VertexWriter {
    PrimitiveVertex* pOut;

    void Write(const Float3& position, const Float3& normal, const Float2& uv) {
        PackPrimitiveVertex(pOut++, position, normal, uv);
    }
    void Write(const VertexSource* pSources, usize count) {
        for (usize i = 0; i < count; ++i) Write(pSources[i].position, pSources[i].normal, pSources[i].uv);
    }
};

struct SinCosValue {
    f32 sin;
    f32 cos;
};
SinCosValue SinCos(f32 radian) {
    SinCosValue value;
    nn::util::SinCos(&value.sin, &value.cos, radian);
    return value;
}
/// The place of a ring's segment
SinCosValue SinCosOfSegment(f32 segment) { return SinCos(segment * kTwoPi * kInvSegments); }
SinCosValue SinCosOfSegment(u32 segment) { return SinCosOfSegment(static_cast<f32>(segment)); }

/// A vector's length (its squares summed as agl sums them)
f32 CalcLength(const Float3& v) { return nn::util::math::sqrt(fma(v.z, v.z, fma(v.x, v.x, v.y * v.y))); }
/// A vector of length 1, or 0 where it has next to none
Float3 Normalize(const Float3& v) {
    constexpr f32 kEpsilon = 9.094947e-14f;
    const f32 length = CalcLength(v);
    if (length <= kEpsilon) return {0.0f, 0.0f, 0.0f};
    // (the game also scales a vector of infinite length down first: no shape has one)
    const f32 inverse = 1.0f / length;
    return {v.x * inverse, v.y * inverse, v.z * inverse};
}

/// A flat ring of radius 0.5 at the height, its uv the top view
void WriteCapRim(VertexWriter& writer, f32 y, f32 normalY) {
    for (u32 i = 0; i < kSegments; ++i) {
        const auto [sin, cos] = SinCosOfSegment(i);
        const f32 x = cos * 0.5f;
        const f32 z = sin * 0.5f;
        writer.Write({x, y, z}, {0.0f, normalY, 0.0f}, {x + 0.5f, z + 0.5f});
    }
}
void WriteCapCenter(VertexWriter& writer, f32 y, f32 normalY) {
    writer.Write({0.0f, y, 0.0f}, {0.0f, normalY, 0.0f}, {0.5f, 0.5f});
}

/// A ring of the sphere of radius 0.5: its height, its normal's, and the cosine of its latitude; its uv the top view
void WriteSphereRing(VertexWriter& writer, f32 y, f32 normalY, f32 latitudeCos) {
    const f32 radius = latitudeCos * 0.5f;
    for (u32 i = 0; i < kSegments; ++i) {
        const auto [sin, cos] = SinCosOfSegment(i);
        const f32 x = radius * cos;
        const f32 z = radius * sin;
        writer.Write({x, y, z}, {x + x, normalY, z + z}, {x + 0.5f, z + 0.5f});
    }
}

/// A ring of the side of radius 0.5
void WriteSideRing(VertexWriter& writer, f32 y) {
    const f32 v = y + 0.5f;
    for (u32 i = 0; i < kSegments; ++i) {
        const auto [sin, cos] = SinCosOfSegment(i);
        const f32 x = cos * 0.5f;
        const f32 z = sin * 0.5f;
        writer.Write({x, y, z}, {x + x, 0.0f, z + z}, {x + 0.5f, v});
    }
}

void WriteDiscVertices(VertexWriter& writer) {
    for (u32 i = 0; i < kSegments; ++i) {
        const auto [sin, cos] = SinCosOfSegment(i);
        const f32 x = cos * 0.5f;
        const f32 y = sin * 0.5f;
        writer.Write({x, y, 0.0f}, {0.0f, 0.0f, 1.0f}, {x + 0.5f, 0.5f - y});
    }
    writer.Write({0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {0.5f, 0.5f});
}

void WriteSphereVertices(VertexWriter& writer) {
    for (u32 ring = 0; ring < kSphereRings; ++ring) {
        const f32 latitude = (static_cast<f32>(ring + 1) / static_cast<f32>(kSphereRings + 1) - 0.5f) * kPi;
        const auto [sin, cos] = SinCos(latitude);
        const f32 y = sin * 0.5f;
        WriteSphereRing(writer, y, y + y, cos);
    }
    WriteCapCenter(writer, -0.5f, -1.0f);
    WriteCapCenter(writer, 0.5f, 1.0f);
}

void WriteHemisphereVertices(VertexWriter& writer) {
    constexpr f32 kHalfPi = 1.5707964f;
    constexpr f32 kStep = -0.18479957f;   // (17 of them pi)
    for (u32 ring = 0; ring < kHemisphereRings; ++ring) {
        const f32 latitude = nn::util::Max(fma(static_cast<f32>(ring + 1), kStep, kHalfPi), 0.0f);
        const auto [sin, cos] = SinCos(latitude);
        const f32 y = sin * 0.5f;
        WriteSphereRing(writer, y, y + y, cos);
    }
    WriteCapCenter(writer, 0.5f, 1.0f);
}

void WriteCylinderVertices(VertexWriter& writer) {
    WriteCapCenter(writer, 0.5f, 1.0f);
    WriteCapRim(writer, 0.5f, 1.0f);
    for (u32 ring = 0; ring < kCylinderRings; ++ring) WriteSideRing(writer, static_cast<f32>(ring) * -0.0625f + 0.5f);
    WriteCapRim(writer, -0.5f, -1.0f);
    WriteCapCenter(writer, -0.5f, -1.0f);
}

void WriteCapsuleVertices(VertexWriter& writer) {
    constexpr u32 kHalfTurnRings = 16;
    // a cap's ring, counted over both caps from the top pole
    const auto writeCapRing = [&writer](u32 ring, f32 center) {
        const f32 latitude = (static_cast<f32>(ring) / static_cast<f32>(kHalfTurnRings) - 0.5f) * kPi;
        const auto [sin, cos] = SinCos(latitude);
        const f32 y = sin * -0.5f;
        WriteSphereRing(writer, y + center, y + y, cos);
    };
    WriteCapCenter(writer, 1.0f, 1.0f);
    for (u32 ring = 1; ring < kHalfTurnRings / 2; ++ring) writeCapRing(ring, 0.5f);
    for (u32 ring = 0; ring < kCapsuleSideRings; ++ring) WriteSideRing(writer, static_cast<f32>(ring) * -0.125f + 0.5f);
    for (u32 ring = kHalfTurnRings / 2 + 1; ring < kHalfTurnRings; ++ring) writeCapRing(ring, -0.5f);
    WriteCapCenter(writer, -1.0f, -1.0f);
}

void WriteConeVertices(VertexWriter& writer) {
    for (u32 ring = 0; ring < kConeRings; ++ring) {
        const f32 y = static_cast<f32>(ring) * -0.0625f + 0.5f;
        const f32 radius = (0.5f - y) * 0.5f;
        for (u32 i = 0; i < kSegments; ++i) {
            // (the apex's normals lie between the segments')
            const f32 segment = static_cast<f32>(i);
            const auto [sin, cos] = SinCosOfSegment(ring == 0 ? segment + 0.5f : segment);
            const f32 inverse = 1.0f / nn::util::math::sqrt(fma(sin, sin, fma(cos, cos, 0.25f)));
            const f32 x = radius * cos;
            const f32 z = radius * sin;
            writer.Write({x, y, z}, {cos * inverse, inverse * 0.5f, sin * inverse}, {x + 0.5f, z + 0.5f});
        }
    }
    WriteCapRim(writer, -0.5f, -1.0f);
    WriteCapCenter(writer, -0.5f, -1.0f);
}

/// The torus: a circle of radius 1/6 moved along a curve (a circle of radius 1/3, wound around a torus of its own no
/// times), each in the plane across the curve's last step and turned as little as it can be from the one before
void WriteTorusVertices(VertexWriter& writer) {
    constexpr f32 kThird = 0.33333334f;
    constexpr f32 kScale = 0.6666667f;
    constexpr f32 kTubeRadius = 0.16666667f;
    constexpr f32 kAngleIndexOfRadian = 683565248.0f;   // 2^32 / 2pi
    constexpr f32 kWindings = 0.0f;
    const auto calcCurve = [](u32 ring) -> Float3 {
        const f32 turn = static_cast<f32>(ring) / static_cast<f32>(kSegments);
        const SinCosValue winding = SinCos(turn * kWindings * kTwoPi);
        const SinCosValue around = SinCos(turn * kTwoPi);
        const f32 radius = fma(winding.cos, 0.5f, 1.0f);
        return {fma(radius, around.cos, -1.0f) * kThird * kScale, radius * around.sin * kThird * kScale,
                winding.sin * 0.5f * kThird * kScale};
    };

    // the curve's middle
    Float3 max = {-kThird, -kThird, -kThird};
    Float3 min = {kThird, kThird, kThird};
    for (u32 ring = 0; ring < kSegments; ++ring) {
        const Float3 p = calcCurve(ring);
        max = {nn::util::Max(max.x, p.x), nn::util::Max(max.y, p.y), nn::util::Max(max.z, p.z)};
        min = {nn::util::Min(min.x, p.x), nn::util::Min(min.y, p.y), nn::util::Min(min.z, p.z)};
    }
    const Float3 center = {(min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f, (min.z + max.z) * 0.5f};

    // (the curve's point before the first, a constant of the game's; from the middle it points out of the circle)
    Float3 last = {0.10470622f - center.x, -0.06503008f - center.y, 0.0f - center.z};
    Float3 normal = last;
    for (u32 ring = 0; ring < kTorusRings; ++ring) {
        normal = Normalize(normal);
        const Float3 curve = calcCurve(ring);
        const Float3 p = {curve.x - center.x, curve.y - center.y, curve.z - center.z};
        const Float3 step = {p.x - last.x, p.y - last.y, p.z - last.z};
        const Float3 t = Normalize(step);
        // the tube's axes: across the step and the last circle's normal, and across that and the step
        const Float3 b = Normalize({fma(-normal.y, t.z, normal.z * t.y),
                                    fma(-normal.z, t.x, normal.x * t.z),
                                    fma(-normal.x, t.y, normal.y * t.x)});
        normal = {fma(-t.y, b.z, b.y * t.z), fma(-t.z, b.x, b.z * t.x), fma(-t.x, b.y, b.x * t.y)};
        // (each sum with the curve's axis, which the circle has no part in)
        const auto across = [&t, &b, &normal](f32 sin, f32 cos) -> Float3 {
            return {fma(t.x, 0.0f, fma(b.x, cos, sin * normal.x)), fma(t.y, 0.0f, fma(b.y, cos, sin * normal.y)),
                    fma(t.z, 0.0f, fma(b.z, cos, sin * normal.z))};
        };
        for (u32 i = 0; i < kSegments; ++i) {
            const s64 angle = static_cast<s64>(static_cast<f32>(i) * kTwoPi * kInvSegments * kAngleIndexOfRadian);
            const sead::SinCosSample& sample = sead::cSinCosTable[(angle >> 24) & 0xff];
            const f32 rest = static_cast<f32>(angle & 0xffffff) / 16777216.0f;
            const f32 sin = fma(sample.sinStep, rest, sample.sin);
            const f32 cos = fma(sample.cosStep, rest, sample.cos);
            const Float3 offset = across(sin * kTubeRadius, cos * kTubeRadius);
            const Float3 position = {p.x + offset.x, p.y + offset.y, p.z + offset.z};
            writer.Write(position, across(sin, cos), {position.x + 0.5f, position.y + 0.5f});
        }
        last = p;
    }
}

/// A triangle's area seen along z (Heron's formula)
f32 CalcAreaXy(const PrimitiveVertex& a, const PrimitiveVertex& b, const PrimitiveVertex& c) {
    const auto calcDistance = [](const PrimitiveVertex& from, const PrimitiveVertex& to) {
        const f32 x = static_cast<f32>(to.position[0]) - static_cast<f32>(from.position[0]);
        const f32 y = static_cast<f32>(to.position[1]) - static_cast<f32>(from.position[1]);
        return nn::util::math::sqrt(fma(x, x, y * y));
    };
    const f32 ab = calcDistance(a, b);
    const f32 bc = calcDistance(b, c);
    const f32 ca = calcDistance(c, a);
    const f32 half = (ca + (ab + bc)) * 0.5f;
    return nn::util::math::sqrt((half - ca) * ((half - bc) * (half * (half - ab))));
}

void WriteIcosphereVertices(PrimitiveVertex* pOut) {
    constexpr f32 kSilhouetteArea = 0.7853982f;   // of the sphere of radius 0.5
    IcosahedronFace faces[IcosahedronFaceCount];
    WriteIcosahedronFaces(faces);
    VertexWriter writer = {pOut};
    for (u32 level = 0; level < PrimitiveLevelCount; ++level) {
        PrimitiveVertex* const pLevel = writer.pOut;
        const u32 divisions = GetIcosphereDivisions(level);
        for (const IcosahedronFace& face : faces) {
            const auto [a, b, c] = face.corners;
            const Float3 ab = {b.x - a.x, b.y - a.y, b.z - a.z};
            const Float3 ac = {c.x - a.x, c.y - a.y, c.z - a.z};
            for (u32 row = 0; row <= divisions; ++row) {
                const f32 down = static_cast<f32>(row) / static_cast<f32>(divisions);
                const Float3 start = {fma(ab.x, down, a.x), fma(ab.y, down, a.y), fma(ab.z, down, a.z)};
                const Float3 end = {fma(ac.x, down, a.x), fma(ac.y, down, a.y), fma(ac.z, down, a.z)};
                const Float3 across = {end.x - start.x, end.y - start.y, end.z - start.z};
                for (u32 i = 0; i <= row; ++i) {
                    const f32 along = static_cast<f32>(i) / static_cast<f32>(row > 1 ? row : 1);
                    const Float3 n = Normalize({fma(across.x, along, start.x), fma(across.y, along, start.y),
                                                fma(across.z, along, start.z)});
                    writer.Write({n.x * 0.5f, n.y * 0.5f, n.z * 0.5f}, n, {fma(n.x, 0.5f, 0.5f), fma(n.z, 0.5f, 0.5f)});
                }
            }
        }

        // the level scaled to the sphere's silhouette, by its triangles' areas seen along z, front and back
        const u32 faceVertexCount = GetIcosphereFaceVertexCount(divisions);
        f32 area = 0.0f;
        for (u32 face = 0; face < IcosahedronFaceCount; ++face) {
            const PrimitiveVertex* const pFace = pLevel + face * faceVertexCount;
            for (u32 row = 0; row < divisions; ++row) {
                const PrimitiveVertex* const pRow = pFace + GetIcosphereRow(row);
                const PrimitiveVertex* const pNext = pFace + GetIcosphereRow(row + 1);
                for (u32 i = 0; i <= row; ++i) {
                    area += CalcAreaXy(pRow[i], pNext[i], pNext[i + 1]);
                    if (i < row) area += CalcAreaXy(pRow[i], pNext[i + 1], pRow[i + 1]);
                }
            }
        }
        const f32 scale = nn::util::math::sqrt(kSilhouetteArea / (area * 0.5f));
        for (PrimitiveVertex* pVertex = pLevel; pVertex != writer.pOut; ++pVertex) {
            for (nn::util::Float16& position : pVertex->position) position = ToHalf(scale * static_cast<f32>(position));
        }
    }
}

// ---- The indices

struct IndexWriter {
    u8* pOut;   // (16-bit indices lie on it as they lie in the buffer)
    u32 indexSize;
    u32 count = 0;

    void Write(u32 index) {
        if (pOut != nullptr) {
            if (indexSize == sizeof(u8)) {
                pOut[count] = static_cast<u8>(index);
            } else {
                reinterpret_cast<u16*>(pOut)[count] = static_cast<u16>(index);
            }
        }
        ++count;
    }
    template <typename... Indices>
    void Write(u32 first, Indices... rest) {
        Write(first);
        Write(rest...);
    }
    void WriteRow(u32 first, u32 rowCount) {
        for (u32 i = 0; i < rowCount; ++i) Write(first + i);
    }
};

/// The indices of the shapes without levels
struct IndexTable {
    const u8* pIndices;
    usize count;
};

constexpr u8 kQuadTriangles[] = {0, 2, 1, 1, 2, 3};
constexpr u8 kQuadLines[] = {0, 1, 3, 2, 0};   // (a strip)
constexpr u8 kScreenQuadTriangles[] = {0, 2, 1};
constexpr u8 kScreenQuadLines[] = {0, 2, 1, 0};   // (a strip)
constexpr u8 kBoxTriangles[] = {
    0,  1,  2,  2,  1,  3,  4,  5,  6,  6,  5,  7,  8,  9,  10, 10, 9,  11,
    12, 13, 14, 14, 13, 15, 16, 17, 18, 18, 17, 19, 20, 21, 22, 22, 21, 23,
};
constexpr u8 kBoxLines[] = {
    0,  1,  0,  2,  3,  1,  3,  2,  4,  5,  4,  6,  7,  5,  7,  6,  8,  9,  8,  10, 11, 9,  11, 10,
    12, 13, 12, 14, 15, 13, 15, 14, 16, 17, 16, 18, 19, 17, 19, 18, 20, 21, 20, 22, 23, 21, 23, 22,
};
constexpr u8 kPyramidTriangles[] = {0, 1, 2, 1, 3, 2, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
constexpr u8 kPyramidLines[] = {
    0, 1, 1, 2, 2, 3, 3, 0, 4,  5,  5,  6,  6,  4,  7,  8,
    8, 9, 9, 7, 10, 11, 11, 12, 12, 10, 13, 14, 14, 15, 15, 13,
};

IndexTable GetIndexTable(PrimitiveShape shape, PrimitiveMeshKind kind) {
    const bool isTriangles = kind == PrimitiveMeshKind::Triangles;
    switch (shape) {
    case PrimitiveShape::Quad:
        return isTriangles ? IndexTable{kQuadTriangles, std::size(kQuadTriangles)}
                           : IndexTable{kQuadLines, std::size(kQuadLines)};
    case PrimitiveShape::ScreenQuad:
        return isTriangles ? IndexTable{kScreenQuadTriangles, std::size(kScreenQuadTriangles)}
                           : IndexTable{kScreenQuadLines, std::size(kScreenQuadLines)};
    case PrimitiveShape::Box:
        return isTriangles ? IndexTable{kBoxTriangles, std::size(kBoxTriangles)}
                           : IndexTable{kBoxLines, std::size(kBoxLines)};
    case PrimitiveShape::Pyramid:
        return isTriangles ? IndexTable{kPyramidTriangles, std::size(kPyramidTriangles)}
                           : IndexTable{kPyramidLines, std::size(kPyramidLines)};
    default:
        return {nullptr, 0};
    }
}

/// The segment after one of a ring
constexpr u32 GetNextSegment(u32 segment, u32 step) { return (segment + step) % kSegments; }

/// Each segment's two triangles between a ring and another
void WriteBand(IndexWriter& writer, u32 ring, u32 other, u32 step) {
    for (u32 i = 0; i < kSegments; i += step) {
        const u32 next = GetNextSegment(i, step);
        writer.Write(ring + i, ring + next, other + i, other + i, ring + next, other + next);
    }
}
/// Each segment's line along a ring and the one to another
void WriteBandLines(IndexWriter& writer, u32 ring, u32 other, u32 step) {
    for (u32 i = 0; i < kSegments; i += step) {
        writer.Write(ring + i, ring + GetNextSegment(i, step), ring + i, other + i);
    }
}
/// The fan of the cylinder's and the cone's bottom, from the ring's last segment down
void WriteBottomFan(IndexWriter& writer, u32 ring, u32 center, u32 step) {
    const u32 last = ring + kSegments - step;
    for (u32 i = 0; i < kSegments; i += step) writer.Write(last - i, center, last - GetNextSegment(i, step));
}
void WriteRingPoints(IndexWriter& writer, u32 ring, u32 step) {
    for (u32 i = 0; i < kSegments; i += step) writer.Write(ring + i);
}

void WriteDiscIndices(IndexWriter& writer, PrimitiveMeshKind kind, u32 step) {
    if (kind == PrimitiveMeshKind::Points) return WriteRingPoints(writer, 0, step);
    for (u32 i = 0; i < kSegments; i += step) {
        writer.Write(kDiscCenter, i);
        if (kind == PrimitiveMeshKind::Lines) writer.Write(i);
        writer.Write(GetNextSegment(i, step));
    }
}

void WriteSphereIndices(IndexWriter& writer, PrimitiveMeshKind kind, u32 step) {
    constexpr u32 kLastRing = kSphereRings - 1;
    constexpr u32 kTopRing = kLastRing * kSegments;
    switch (kind) {
    case PrimitiveMeshKind::Triangles:
        for (u32 i = 0; i < kSegments; i += step) writer.Write(kSphereBottom, i, GetNextSegment(i, step));
        for (u32 ring = 0; ring < kLastRing; ring += step) {
            const u32 above = nn::util::Min(ring + step, kLastRing);
            for (u32 i = 0; i < kSegments; i += step) {
                const u32 next = GetNextSegment(i, step);
                writer.Write(ring * kSegments + i, above * kSegments + i, ring * kSegments + next);
                writer.Write(above * kSegments + i, above * kSegments + next, ring * kSegments + next);
            }
        }
        for (u32 i = 0; i < kSegments; i += step) {
            writer.Write(kSphereTop, kTopRing + GetNextSegment(i, step), kTopRing + i);
        }
        return;
    case PrimitiveMeshKind::Lines:
        for (u32 i = 0; i < kSegments; i += step) {
            const u32 next = kTopRing + GetNextSegment(i, step);
            writer.Write(kSphereBottom, i, kSphereTop, next, next, kTopRing + i);
        }
        for (u32 ring = 0; ring < kLastRing; ring += step) {
            WriteBandLines(writer, ring * kSegments, nn::util::Min(ring + step, kLastRing) * kSegments, step);
        }
        return;
    case PrimitiveMeshKind::Points:
        for (u32 ring = 0; ring < kSphereRings; ring += step) WriteRingPoints(writer, ring * kSegments, step);
        WriteRingPoints(writer, kTopRing, step);   // (level 0 has it twice)
        writer.Write(kSphereBottom, kSphereTop);
        return;
    }
}

void WriteHemisphereIndices(IndexWriter& writer, PrimitiveMeshKind kind, u32 step) {
    constexpr u32 kLastRing = kHemisphereRings - 1;
    switch (kind) {
    case PrimitiveMeshKind::Triangles:
        for (u32 i = 0; i < kSegments; i += step) writer.Write(kHemisphereTop, GetNextSegment(i, step), i);
        for (u32 ring = 0; ring < kLastRing; ring += step) {
            WriteBand(writer, ring * kSegments, nn::util::Min(ring + step, kLastRing) * kSegments, step);
        }
        return;
    case PrimitiveMeshKind::Lines:
        for (u32 i = 0; i < kSegments; i += step) {
            writer.Write(kHemisphereTop, i, kLastRing * kSegments + GetNextSegment(i, step), kLastRing * kSegments + i);
        }
        for (u32 ring = 0; ring < kLastRing; ring += step) {
            WriteBandLines(writer, ring * kSegments, nn::util::Min(ring + step, kLastRing) * kSegments, step);
        }
        return;
    case PrimitiveMeshKind::Points:
        for (u32 ring = 0; ring < kHemisphereRings; ring += step) WriteRingPoints(writer, ring * kSegments, step);
        writer.Write(kHemisphereTop);
        return;
    }
}

void WriteCylinderIndices(IndexWriter& writer, PrimitiveMeshKind kind, u32 step) {
    if (kind == PrimitiveMeshKind::Triangles) {
        for (u32 i = 0; i < kSegments; i += step) {
            writer.Write(kCylinderTopRim + i, 0, kCylinderTopRim + GetNextSegment(i, step));
        }
        WriteBand(writer, kCylinderSide, kCylinderSideEnd, step);
        WriteBottomFan(writer, kCylinderBottomRim, kCylinderBottom, step);
        return;
    }
    for (u32 ring = 0; ring < kCylinderRings; ring += step) {
        const u32 first = kCylinderSide + ring * kSegments;
        for (u32 i = 0; i < kSegments; i += step) writer.Write(first + i, first + GetNextSegment(i, step));
    }
    for (u32 i = 0; i < kSegments; i += step) {
        writer.Write(0, kCylinderTopRim + i, kCylinderSide + i, kCylinderSideEnd + i, kCylinderBottomRim + i,
                     kCylinderBottom);
    }
}

void WriteCapsuleIndices(IndexWriter& writer, PrimitiveMeshKind kind, u32 step) {
    const bool isTriangles = kind == PrimitiveMeshKind::Triangles;
    const u32 stride = step * kSegments;
    // a ring joined to the one above it
    const auto writeBand = [&writer, isTriangles, stride, step](u32 ring) {
        const u32 above = ring - stride;
        for (u32 i = 0; i < kSegments; i += step) {
            const u32 next = GetNextSegment(i, step);
            if (isTriangles) {
                writer.Write(ring + i, above + i, ring + next, ring + next, above + i, above + next);
            } else {
                writer.Write(ring + i, above + i, above + i, above + next);
            }
        }
    };

    const u32 topRing = kCapsuleTopCap + (step - 1) * kSegments;
    for (u32 i = 0; i < kSegments; i += step) {
        writer.Write(topRing + i, 0);
        if (isTriangles) writer.Write(topRing + GetNextSegment(i, step));
    }
    for (u32 ring = step; ring <= kCapsuleCapRings; ring += step) writeBand(topRing + ring * kSegments);
    for (u32 ring = 0; ring < kCapsuleSideRings; ring += step) writeBand(kCapsuleSide + ring * kSegments + stride);
    for (u32 ring = step; ring < kCapsuleCapRings + 1 - step; ring += step) {
        writeBand(kCapsuleBottomCap + ring * kSegments + stride - kSegments);
    }
    const u32 bottomRing = kCapsuleBottom - stride;
    for (u32 i = 0; i < kSegments; i += step) {
        writer.Write(kCapsuleBottom, bottomRing + i);
        if (!isTriangles) writer.Write(bottomRing + i);
        writer.Write(bottomRing + GetNextSegment(i, step));
    }
}

void WriteConeIndices(IndexWriter& writer, PrimitiveMeshKind kind, u32 step) {
    constexpr u32 kLastRing = kConeRings - 1;
    if (kind == PrimitiveMeshKind::Triangles) {
        for (u32 i = 0; i < kSegments; i += step) {
            writer.Write(kSegments + i, i, kSegments + GetNextSegment(i, step));
        }
        for (u32 ring = 1; ring < kLastRing; ring += step) {
            const u32 first = ring * kSegments;
            const u32 below = nn::util::Min(ring + step, kLastRing) * kSegments;
            for (u32 i = 0; i < kSegments; i += step) {
                const u32 next = GetNextSegment(i, step);
                writer.Write(below + i, first + i, first + next, below + i, first + next, below + next);
            }
        }
        WriteBottomFan(writer, kConeBottomRim, kConeBottom, step);
        return;
    }
    for (u32 ring = step; ring < kConeRings; ring += step) {
        const u32 first = ring * kSegments;
        for (u32 i = 0; i < kSegments; i += step) writer.Write(first + i, first + GetNextSegment(i, step));
    }
    for (u32 i = 0; i < kSegments; i += step) writer.Write(i, kConeSideEnd + i, kConeBottomRim + i, kConeBottom);
}

void WriteTorusIndices(IndexWriter& writer, PrimitiveMeshKind kind, u32 step) {
    for (u32 ring = 0; ring < kTorusRings - 1; ring += step) {
        const u32 first = ring * kSegments;
        const u32 other = first + step * kSegments;
        if (kind == PrimitiveMeshKind::Lines) {
            WriteBandLines(writer, first, other, step);
            continue;
        }
        for (u32 i = 0; i < kSegments; i += step) {
            const u32 next = GetNextSegment(i, step);
            writer.Write(first + next, first + i, other + i, first + next, other + i, other + next);
        }
    }
}

/// A face's lines that no face before it drew: the first faces of the pairs all three edges, the second not the one they
/// share (their rows' starts), the faces between the pairs none
void WriteIcosphereFaceLines(IndexWriter& writer, u32 face, u32 first, u32 divisions) {
    const bool drawsStarts = face % 2 == 0;
    for (u32 row = 0; row < divisions; ++row) {
        const u32 a = first + GetIcosphereRow(row);
        const u32 b = first + GetIcosphereRow(row + 1);
        if (face >= kIcosahedronPairedFaceCount) {
            for (u32 i = 0; i <= row; ++i) writer.Write(a + i, b + i, b + i, b + i + 1, b + i + 1, a + i);
            continue;
        }
        const bool isLast = row == divisions - 1;
        if (drawsStarts) writer.Write(a, b);
        if (!isLast) writer.Write(b, b + 1);
        if (row != 0) writer.Write(b + 1, a);
        for (u32 i = 1; i <= row; ++i) {
            writer.Write(a + i, b + i);
            if (!isLast) writer.Write(b + i, b + i + 1);
            if (i < row) writer.Write(b + i + 1, a + i);
        }
    }
}

/// A face's vertices that no face before it drew
void WriteIcosphereFacePoints(IndexWriter& writer, u32 face, u32 first, u32 divisions) {
    const bool drawsStarts = face % 2 == 0;
    for (u32 row = 0; row <= divisions; ++row) {
        const u32 a = first + GetIcosphereRow(row);
        if (face < kIcosahedronPairedFaceCount) {
            if (row == 0) {
                writer.Write(a);
            } else if (row != divisions) {
                if (drawsStarts) writer.Write(a);
                writer.WriteRow(a + 1, row - 1);
            }
        } else if (row == divisions) {
            writer.WriteRow(a + 1, row - 1);
        } else if (row != 0) {
            writer.WriteRow(a, row + 1);
        }
    }
}

void WriteIcosphereIndices(IndexWriter& writer, PrimitiveMeshKind kind, u32 level) {
    const u32 divisions = GetIcosphereDivisions(level);
    for (u32 face = 0; face < IcosahedronFaceCount; ++face) {
        const u32 first = GetIcosphereFirstVertex(level) + face * GetIcosphereFaceVertexCount(divisions);
        if (kind == PrimitiveMeshKind::Lines) {
            WriteIcosphereFaceLines(writer, face, first, divisions);
            continue;
        }
        if (kind == PrimitiveMeshKind::Points) {
            WriteIcosphereFacePoints(writer, face, first, divisions);
            continue;
        }
        for (u32 row = 0; row < divisions; ++row) {
            const u32 a = first + GetIcosphereRow(row);
            const u32 b = first + GetIcosphereRow(row + 1);
            for (u32 i = 0; i <= row; ++i) {
                writer.Write(a + i, b + i, b + i + 1);
                if (i < row) writer.Write(a + i, b + i + 1, a + i + 1);
            }
        }
    }
}

// ---- The buffers

/// A block for so many elements of the size, named as the game names all of a shape's
void AllocateShapeMemory(GPUMemBlockBase& memory, sead::Heap* pHeap, u32 count, u32 elementSize) {
    GPUMemBlockDesc desc;
    desc.size = count;
    desc.pHeap = pHeap;
    desc.alignment = 4;
    desc.pName = "agl::PrimitiveShape";
    AllocGPUMemBlockOfKind(memory, desc, static_cast<s32>(elementSize));
}

template <typename T>
T* GetCpuPointer(const GPUMemBlockBase& memory) {
    return reinterpret_cast<T*>(static_cast<u8*>(memory.GetMemoryPool()->GetCpuAddress()) + memory.GetMemoryPoolOffset());
}

void InitializeVertices(GPUMemBlockBase& memory, VertexBuffer& buffer, PrimitiveShape shape, sead::Heap* pHeap) {
    using nn::gfx::NvnFormat;
    const u32 count = GetPrimitiveVertexCount(shape);
    AllocateShapeMemory(memory, pHeap, count, sizeof(PrimitiveVertex));
    WritePrimitiveVertices(GetCpuPointer<PrimitiveVertex>(memory), shape);
    buffer.SetUp(GetGPUMemAddress(memory, 0), sizeof(PrimitiveVertex), count * sizeof(PrimitiveVertex));
    // (the positions and normals as four halves: the fourth is the next element's)
    buffer.SetElement(0, static_cast<u32>(NvnFormat::Rgba16f), NN_OFFSETOF(PrimitiveVertex, position), false);
    buffer.SetElement(1, static_cast<u32>(NvnFormat::Rgba16f), NN_OFFSETOF(PrimitiveVertex, normal), false);
    buffer.SetElement(2, static_cast<u32>(NvnFormat::Rg16f), NN_OFFSETOF(PrimitiveVertex, uv), false);
}

void InitializeIndices(GPUMemBlockBase& memory, IndexStream& stream, PrimitiveShape shape, PrimitiveMeshKind kind,
                       u32 level, sead::Heap* pHeap) {
    const u32 indexSize = GetPrimitiveIndexSize(shape);
    const u32 count = WritePrimitiveIndices(nullptr, shape, kind, level);
    AllocateShapeMemory(memory, pHeap, count, indexSize);
    WritePrimitiveIndices(GetCpuPointer<u8>(memory), shape, kind, level);
    stream.SetUp(GetGPUMemAddress(memory, 0), indexSize == sizeof(u8) ? nn::gfx::IndexType::UnsignedByte : nn::gfx::IndexType::UnsignedShort,
                 count);
}

/// A mesh of the shapes with levels
void InitializeLevel(GPUMemBlockBase& memory, IndexStream& stream, PrimitiveShape shape, PrimitiveMeshKind kind,
                     u32 level, sead::Heap* pHeap) {
    InitializeIndices(memory, stream, shape, kind, level, pHeap);
    const DrawPrimitive primitive = kind == PrimitiveMeshKind::Triangles ? DrawPrimitive::Triangles
                                    : kind == PrimitiveMeshKind::Lines   ? DrawPrimitive::Lines
                                                                         : DrawPrimitive::Points;
    stream.primitive = primitive;
}

void InitializeShape(PrimitiveFlatMeshes& meshes, PrimitiveShape shape, DrawPrimitive linePrimitive, sead::Heap* pHeap) {
    InitializeVertices(meshes.vertexMemory, meshes.vertices, shape, pHeap);
    InitializeIndices(meshes.triangleMemory, meshes.triangles, shape, PrimitiveMeshKind::Triangles, 0, pHeap);
    // (the triangles' primitive stays the constructor's)
    InitializeIndices(meshes.lineMemory, meshes.lines, shape, PrimitiveMeshKind::Lines, 0, pHeap);
    meshes.lines.primitive = linePrimitive;
}

void InitializeShape(PrimitiveRoundMeshes& meshes, PrimitiveShape shape, sead::Heap* pHeap) {
    InitializeVertices(meshes.vertexMemory, meshes.vertices, shape, pHeap);
    for (u32 level = 0; level < PrimitiveLevelCount; ++level) {
        PrimitiveRoundMeshes::LevelMemory& memory = meshes.levelMemory[level];
        PrimitiveRoundMeshes::Level& streams = meshes.levels[level];
        InitializeLevel(memory.triangles, streams.triangles, shape, PrimitiveMeshKind::Triangles, level, pHeap);
        InitializeLevel(memory.lines, streams.lines, shape, PrimitiveMeshKind::Lines, level, pHeap);
        InitializeLevel(memory.points, streams.points, shape, PrimitiveMeshKind::Points, level, pHeap);
    }
}

void InitializeShape(PrimitiveSolidMeshes& meshes, PrimitiveShape shape, sead::Heap* pHeap) {
    InitializeVertices(meshes.vertexMemory, meshes.vertices, shape, pHeap);
    for (u32 level = 0; level < PrimitiveLevelCount; ++level) {
        InitializeLevel(meshes.triangleMemory[level], meshes.triangles[level], shape, PrimitiveMeshKind::Triangles, level,
                        pHeap);
    }
    for (u32 level = 0; level < PrimitiveLevelCount; ++level) {
        InitializeLevel(meshes.lineMemory[level], meshes.lines[level], shape, PrimitiveMeshKind::Lines, level, pHeap);
    }
}

}  // namespace

void detail::InitializePrimitiveMeshes(PrimitiveShapeMeshes* pMeshes, sead::Heap* pHeap) {
    InitializeShape(pMeshes->quad, PrimitiveShape::Quad, DrawPrimitive::LineStrip, pHeap);
    InitializeShape(pMeshes->screenQuad, PrimitiveShape::ScreenQuad, DrawPrimitive::LineStrip, pHeap);
    InitializeShape(pMeshes->box, PrimitiveShape::Box, DrawPrimitive::Lines, pHeap);
    InitializeShape(pMeshes->pyramid, PrimitiveShape::Pyramid, DrawPrimitive::Lines, pHeap);
    InitializeShape(pMeshes->disc, PrimitiveShape::Disc, pHeap);
    InitializeShape(pMeshes->sphere, PrimitiveShape::Sphere, pHeap);
    InitializeShape(pMeshes->hemisphere, PrimitiveShape::Hemisphere, pHeap);
    InitializeShape(pMeshes->cylinder, PrimitiveShape::Cylinder, pHeap);
    InitializeShape(pMeshes->capsule, PrimitiveShape::Capsule, pHeap);
    InitializeShape(pMeshes->cone, PrimitiveShape::Cone, pHeap);
    InitializeShape(pMeshes->torus, PrimitiveShape::Torus, pHeap);
    WriteIcosahedronFaces(pMeshes->icosahedronFaces);
    InitializeShape(pMeshes->icosphere, PrimitiveShape::Icosphere, pHeap);
}

void PackPrimitiveVertex(PrimitiveVertex* pOut, const Float3& position, const Float3& normal, const Float2& uv) {
    pOut->position[0] = ToHalf(position.x);
    pOut->position[1] = ToHalf(position.y);
    pOut->position[2] = ToHalf(position.z);
    pOut->normal[0] = ToHalf(normal.x);
    pOut->normal[1] = ToHalf(normal.y);
    pOut->normal[2] = ToHalf(normal.z);
    pOut->uv[0] = ToHalf(uv.x);
    pOut->uv[1] = ToHalf(uv.y);
}

void WriteIcosahedronFaces(IcosahedronFace* pOut) {
    for (u32 face = 0; face < IcosahedronFaceCount; ++face) {
        for (u32 i = 0; i < 3; ++i) pOut[face].corners[i] = kIcosahedronCorners[kIcosahedronFaces[face][i]];
    }
}

u32 GetPrimitiveVertexCount(PrimitiveShape shape) {
    switch (shape) {
    case PrimitiveShape::Quad: return std::size(kQuadVertices);
    case PrimitiveShape::ScreenQuad: return std::size(kScreenQuadVertices);
    case PrimitiveShape::Box: return std::size(kBoxVertices);
    case PrimitiveShape::Pyramid: return std::size(kPyramidVertices);
    case PrimitiveShape::Disc: return kDiscCenter + 1;
    case PrimitiveShape::Sphere: return kSphereTop + 1;
    case PrimitiveShape::Hemisphere: return kHemisphereTop + 1;
    case PrimitiveShape::Cylinder: return kCylinderBottom + 1;
    case PrimitiveShape::Capsule: return kCapsuleBottom + 1;
    case PrimitiveShape::Cone: return kConeBottom + 1;
    case PrimitiveShape::Torus: return kTorusRings * kSegments;
    case PrimitiveShape::Icosphere: return GetIcosphereFirstVertex(PrimitiveLevelCount);
    }
    return 0;
}

void WritePrimitiveVertices(PrimitiveVertex* pOut, PrimitiveShape shape) {
    VertexWriter writer = {pOut};
    switch (shape) {
    case PrimitiveShape::Quad: return writer.Write(kQuadVertices, std::size(kQuadVertices));
    case PrimitiveShape::ScreenQuad: return writer.Write(kScreenQuadVertices, std::size(kScreenQuadVertices));
    case PrimitiveShape::Box: return writer.Write(kBoxVertices, std::size(kBoxVertices));
    case PrimitiveShape::Pyramid: return writer.Write(kPyramidVertices, std::size(kPyramidVertices));
    case PrimitiveShape::Disc: return WriteDiscVertices(writer);
    case PrimitiveShape::Sphere: return WriteSphereVertices(writer);
    case PrimitiveShape::Hemisphere: return WriteHemisphereVertices(writer);
    case PrimitiveShape::Cylinder: return WriteCylinderVertices(writer);
    case PrimitiveShape::Capsule: return WriteCapsuleVertices(writer);
    case PrimitiveShape::Cone: return WriteConeVertices(writer);
    case PrimitiveShape::Torus: return WriteTorusVertices(writer);
    case PrimitiveShape::Icosphere: return WriteIcosphereVertices(pOut);
    }
}

u32 GetPrimitiveIndexSize(PrimitiveShape shape) {
    return GetIndexTable(shape, PrimitiveMeshKind::Triangles).pIndices != nullptr ? sizeof(u8) : sizeof(u16);
}

u32 WritePrimitiveIndices(u8* pOut, PrimitiveShape shape, PrimitiveMeshKind kind, u32 level) {
    IndexWriter writer = {pOut, GetPrimitiveIndexSize(shape)};
    const u32 step = 1u << level;
    switch (shape) {
    case PrimitiveShape::Disc: WriteDiscIndices(writer, kind, step); break;
    case PrimitiveShape::Sphere: WriteSphereIndices(writer, kind, step); break;
    case PrimitiveShape::Hemisphere: WriteHemisphereIndices(writer, kind, step); break;
    case PrimitiveShape::Cylinder: WriteCylinderIndices(writer, kind, step); break;
    case PrimitiveShape::Capsule: WriteCapsuleIndices(writer, kind, step); break;
    case PrimitiveShape::Cone: WriteConeIndices(writer, kind, step); break;
    case PrimitiveShape::Torus: WriteTorusIndices(writer, kind, step); break;
    case PrimitiveShape::Icosphere: WriteIcosphereIndices(writer, kind, level); break;
    default: {
        const IndexTable table = GetIndexTable(shape, kind);
        for (usize i = 0; i < table.count; ++i) writer.Write(table.pIndices[i]);
        break;
    }
    }
    return writer.count;
}

}  // namespace agl
