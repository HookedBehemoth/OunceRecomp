#pragma once

#include "nn/types.h"
#include "nn/util/util_Float16.h"
#include "nn/util/util_MathTypes.h"

namespace agl {

namespace PrimitiveFormat {
constexpr u32 kRGBA16F = 0x29u;
constexpr u32 kRG16F = 0x11u;
}  // namespace PrimitiveFormat

namespace PrimitiveTopology {
constexpr u32 kLines = 1u;
constexpr u32 kTriangles = 4u;
}  // namespace PrimitiveTopology

constexpr u32 PrimitiveVertexStride = 0x10u;
constexpr u32 PrimitiveBoxVertexCount = 24u;
constexpr u32 PrimitiveBoxVertexBytes = PrimitiveBoxVertexCount * PrimitiveVertexStride;
constexpr u32 PrimitiveBoxTriangleIndexCount = 36u;
constexpr u32 PrimitiveBoxLineIndexCount = 48u;
constexpr u32 PrimitiveQuadVertexCount = 4u;
constexpr u32 PrimitiveQuadVertexBytes = PrimitiveQuadVertexCount * PrimitiveVertexStride;
constexpr u32 PrimitiveQuadTriangleIndexCount = 6u;
constexpr u32 PrimitiveCylinderVertexCount = 0x262u;
constexpr u32 PrimitiveCylinderVertexBytes = PrimitiveCylinderVertexCount * PrimitiveVertexStride;
constexpr u32 PrimitiveCylinderMaxIndexCount = 1280u;

struct PrimitiveVertex {
    nn::util::Float16 position[3] = {};  // +0x00
    nn::util::Float16 normal[3] = {};    // +0x06
    nn::util::Float16 uv[2] = {};        // +0x0c
};
static_assert(sizeof(PrimitiveVertex) == PrimitiveVertexStride);
static_assert(NN_OFFSETOF(PrimitiveVertex, normal) == 0x06);
static_assert(NN_OFFSETOF(PrimitiveVertex, uv) == 0x0c);

struct PrimitiveVertexElement {
    u32 format = 1u;
    u32 offset = 0u;
    u8 enabled = 0u;
    u8 instanced = 0u;
};

struct PrimitiveVertexBufferDesc {
    u32 stride = 0u;
    u32 count = 0u;
    u32 size = 0u;
    PrimitiveVertexElement elements[16] = {};
};

struct PrimitiveIndexMeshDesc {
    u32 indexType = 1u;   // 0: u8, 1: u16, 2: u32
    u32 primitive = PrimitiveTopology::kTriangles;
    u32 count = 0u;
    u32 indexSize = 2u;
};

struct PrimitiveVertexAttrib {
    u32 format = 0u;
    u32 offset = 0u;
    s32 stream = 0;
};

struct PrimitiveVertexStream {
    u32 stride = 0u;
    u32 divisor = 0u;
};

struct PrimitiveVertexArrayDesc {
    PrimitiveVertexAttrib attribs[16] = {};
    PrimitiveVertexStream streams[16] = {};
    u32 bufferCount = 0u;
    const PrimitiveVertexBufferDesc* pBuffers[16] = {};
};

struct PrimitiveVertexBinding {
    s32 slot = -1;
    const PrimitiveVertexBufferDesc* pBuffer = nullptr;
    s32 element = 0;
};

void PackPrimitiveVertex(PrimitiveVertex& out,
                         const nn::util::Float3& position,
                         const nn::util::Float3& normal,
                         const nn::util::Float2& uv);

/// The unit quad in the xy plane facing +z (y up, the uv's v down)
void BuildPrimitiveQuadVertices(PrimitiveVertex out[PrimitiveQuadVertexCount],
                                PrimitiveVertexBufferDesc* pOutDesc = nullptr);
void BuildPrimitiveQuadTriangles(u8 out[PrimitiveQuadTriangleIndexCount], PrimitiveIndexMeshDesc* pOutDesc = nullptr);

void BuildPrimitiveBoxVertices(PrimitiveVertex out[PrimitiveBoxVertexCount],
                               PrimitiveVertexBufferDesc* pOutDesc = nullptr);
void BuildPrimitiveBoxTriangles(u8 out[PrimitiveBoxTriangleIndexCount], PrimitiveIndexMeshDesc* pOutDesc = nullptr);
void BuildPrimitiveBoxLines(u8 out[PrimitiveBoxLineIndexCount], PrimitiveIndexMeshDesc* pOutDesc = nullptr);

void BuildPrimitiveCylinderVertices(PrimitiveVertex out[PrimitiveCylinderVertexCount],
                                    PrimitiveVertexBufferDesc* pOutDesc = nullptr);
u32 BuildPrimitiveCylinderIndices(bool lines, u32 level, u16* pOutIndices, u32 capacity,
                                  PrimitiveIndexMeshDesc* pOutDesc = nullptr);

PrimitiveVertexArrayDesc BuildPrimitiveVertexArray(u32 bufferCount, const PrimitiveVertexBinding* pBindings, u32 count);
PrimitiveVertexArrayDesc BuildPrimitiveBoxVertexArray(const PrimitiveVertexBufferDesc& box);
PrimitiveVertexArrayDesc BuildPrimitiveCylinderVertexArray(const PrimitiveVertexBufferDesc& cylinder);

}  // namespace agl
