#pragma once

#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/gfx/gfx_GpuAddress.h"
#include "nn/types.h"

namespace gsys {

struct MeshSubmesh {
    u32 indexOffset = 0;  // +0x00
    s32 indexCount = 0;   // +0x04
};
static_assert(sizeof(MeshSubmesh) == 0x08);

struct LodMesh {
    const MeshSubmesh* pSubmeshes = nullptr;            // +0x00
    u8 reserved08[0x08] = {};                           // +0x08
    const void* pIndexBuffer = nullptr;                 // +0x10
    u8 reserved18[0x0c] = {};                           // +0x18
    nn::gfx::PrimitiveTopology primitive = nn::gfx::PrimitiveTopology_TriangleList;  // +0x24
    nn::gfx::IndexFormat indexFormat = nn::gfx::IndexFormat_Uint16;                  // +0x28
    u8 reserved2c[0x04] = {};                           // +0x2c
    u32 baseVertex = 0;                                 // +0x30
    u16 submeshCount = 0;                               // +0x34
    u8 pad36[2] = {};                                   // +0x36
};
static_assert(sizeof(LodMesh) == 0x38);
static_assert(NN_OFFSETOF(LodMesh, pIndexBuffer) == 0x10);
static_assert(NN_OFFSETOF(LodMesh, primitive) == 0x24);
static_assert(NN_OFFSETOF(LodMesh, indexFormat) == 0x28);
static_assert(NN_OFFSETOF(LodMesh, baseVertex) == 0x30);
static_assert(NN_OFFSETOF(LodMesh, submeshCount) == 0x34);

struct SubmeshRun {
    u16 first = 0;  // +0x00
    u16 count = 0;  // +0x02
    u16 lod = 0;    // +0x04
};
static_assert(sizeof(SubmeshRun) == 0x06);

constexpr s32 ShapeSlotCount = 23;

struct ShapeMaterialSlot {
    u8 reserved00[0x18] = {};          // +0x00
    u64 program = 0;                   // +0x18
    u64 programObject = 0;             // +0x20
    const u8* pRenderState = nullptr;  // +0x28
    u8 reserved30[0x0d] = {};          // +0x30
    u8 ownerSlot = 0;                  // +0x3d
    u8 pad3e[2] = {};                  // +0x3e
};
static_assert(sizeof(ShapeMaterialSlot) == 0x40);
static_assert(NN_OFFSETOF(ShapeMaterialSlot, program) == 0x18);
static_assert(NN_OFFSETOF(ShapeMaterialSlot, programObject) == 0x20);
static_assert(NN_OFFSETOF(ShapeMaterialSlot, pRenderState) == 0x28);
static_assert(NN_OFFSETOF(ShapeMaterialSlot, ownerSlot) == 0x3d);

inline s32 TrianglesFromIndices(s32 n) {
    const s64 p = static_cast<s64>(n) * 0x55555556ll;
    return static_cast<s32>(static_cast<u64>(p) >> 32) + static_cast<s32>(static_cast<u64>(p) >> 63);
}

s32 IntersectSubmeshRunLists(SubmeshRun* pOut, const SubmeshRun* pA, const SubmeshRun* pB);
s32 GetRunListIntersectBound(s32 lodCount, s32 submeshCount);
s32 CalcSubmeshRangeIndexCount(const LodMesh& mesh, s32 first, s32 count, u32* pOutFirstOffset);

void DrawMeshSubmeshRange(const LodMesh& mesh,
                          nn::gfx::CommandBuffer* pCmd,
                          s32 first,
                          s32 count,
                          s32 instanceCount,
                          s32 baseInstance,
                          nn::gfx::GpuAddress indexBufferAddress);

s32 DrawMeshSubmeshRangeTris(const LodMesh& mesh,
                             nn::gfx::CommandBuffer* pCmd,
                             s32 first,
                             s32 count,
                             s32 instanceCount,
                             s32 baseInstance,
                             nn::gfx::GpuAddress indexBufferAddress);

void BuildShapeMaterialSlotTable(const ShapeMaterialSlot slots[ShapeSlotCount], u8 outTable[ShapeSlotCount]);

}  // namespace gsys
