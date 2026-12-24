#pragma once

#include "nn/types.h"
#include "nn/util/util_Float16.h"
#include "nn/util/util_MathTypes.h"

// The primitive shapes' vertices and indices, written on the CPU (agl::PrimitiveShape in the game's strings). The shapes'
// buffers are PrimitiveShapeMeshes' (agl_Draw.h), which detail::InitializePrimitiveMeshes (agl_SystemInit.h) fills from here.

namespace agl {

enum class PrimitiveShape : u32 {
    Quad,         // the unit quad in the xy plane, facing +z
    ScreenQuad,   // one triangle that covers the unit quad
    Box,          // the unit box
    Pyramid,      // half an octahedron: a base with its corners on the axes, the apex on +y
    Disc,         // the disc of radius 0.5 in the xy plane, facing +z
    Sphere,       // the sphere of radius 0.5: 16 rings and two poles
    Hemisphere,   // its half above y = 0
    Cylinder,     // of radius 0.5 and height 1 about the y axis
    Capsule,      // of radius 0.5 and height 2 about the y axis
    Cone,         // of radius 0.5 and height 1 about the y axis, the apex up
    Torus,        // about the z axis, of radii 1/3 and 1/6
    Icosphere,    // an icosahedron's faces divided and pushed out to a sphere, the levels' vertices one after another
};

enum class PrimitiveMeshKind : u32 {
    Triangles,
    Lines,
    Points,
};

/// The levels of detail of the round shapes: each level halves the segments (the icosphere's edges are divided by 4, 2, 1)
constexpr u32 PrimitiveLevelCount = 3;

/// A vertex of every primitive shape
struct PrimitiveVertex {
    nn::util::Float16 position[3] = {};  // +0x00
    nn::util::Float16 normal[3] = {};    // +0x06
    nn::util::Float16 uv[2] = {};        // +0x0c
};
static_assert(sizeof(PrimitiveVertex) == 0x10);
static_assert(NN_OFFSETOF(PrimitiveVertex, normal) == 0x06);
static_assert(NN_OFFSETOF(PrimitiveVertex, uv) == 0x0c);

/// A vertex of the three as halves (agl_vertex_pack: this layout only; the shapes are its only callers): the mantissa
/// truncated, magnitudes below the least normal half a zero of the sign, above the largest an infinity
void PackPrimitiveVertex(PrimitiveVertex* pOut, const nn::util::Float3& position, const nn::util::Float3& normal,
                         const nn::util::Float2& uv);

/// The corners of the icosahedron's faces the icosphere is made from
constexpr u32 IcosahedronFaceCount = 20;
struct IcosahedronFace {
    nn::util::Float3 corners[3];
};
static_assert(sizeof(IcosahedronFace) == 0x24);
void WriteIcosahedronFaces(IcosahedronFace* pOut);

u32 GetPrimitiveVertexCount(PrimitiveShape shape);
void WritePrimitiveVertices(PrimitiveVertex* pOut, PrimitiveShape shape);

/// The bytes of a shape's index: 1 for the shapes without levels, else 2
u32 GetPrimitiveIndexSize(PrimitiveShape shape);
/// The indices of a shape's mesh at the level (the shapes without levels: 0) written to pOut; none are written to a null
/// pOut. Their count
u32 WritePrimitiveIndices(u8* pOut, PrimitiveShape shape, PrimitiveMeshKind kind, u32 level);

}  // namespace agl
