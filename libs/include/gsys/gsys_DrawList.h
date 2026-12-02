#pragma once

#include "gsys/gsys_Occluder.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/gfx/gfx_GpuAddress.h"
#include "nn/types.h"
#include "sead/sead_Frustum.h"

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

/// The triangles an index count draws (a triangle list's).
inline s32 TrianglesFromIndices(s32 indexCount) {
    return indexCount / 3;
}

/// The intersection of two sorted run lists (each ended by a run of count 0), written to pOut and ended the same way;
/// a run's LOD is the larger of the two. Returns the runs written.
s32 IntersectSubmeshRunLists(SubmeshRun* pOut, const SubmeshRun* pA, const SubmeshRun* pB);
/// The most runs IntersectSubmeshRunLists can write for a mesh, the end run included.
s32 GetRunListIntersectBound(s32 lodCount, s32 submeshCount);
/// The index count of the submeshes [first, first + count) and the first one's byte offset into the index buffer.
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

// ---- Submesh world boxes, run building, and visible run drawing -------------

namespace SubmeshPathFlag {
constexpr u32 kSubmeshesA = 1u << 0;
constexpr s32 kViewListBit = 1;
constexpr u32 kViewList = 1u << kViewListBit;
constexpr s32 kGateABit = 3;
constexpr u32 kGateA = 1u << kGateABit;
constexpr s32 kStoredListBit = 4;
constexpr u32 kStoredList = 1u << kStoredListBit;
constexpr s32 kGateBBit = 5;
constexpr u32 kGateB = 1u << kGateBBit;
constexpr u32 kSubmeshesB = 1u << 6;
constexpr s32 kOccluderBit = 7;
constexpr u32 kOccluder = 1u << kOccluderBit;
constexpr u32 kNotWholeMesh = kSubmeshesA | kStoredList | kSubmeshesB;
constexpr u32 kPerSubmesh = kSubmeshesA | kSubmeshesB;
}  // namespace SubmeshPathFlag

struct ShapeLocalBox {
    nn::util::Float3 center = {};      // +0x00
    nn::util::Float3 halfExtent = {};  // +0x0c
};
static_assert(sizeof(ShapeLocalBox) == 0x18);
static_assert(NN_OFFSETOF(ShapeLocalBox, halfExtent) == 0x0c);

struct ShapeLodBoxes {
    u16 boxCount = 0;  // +0x00
};
static_assert(sizeof(ShapeLodBoxes) == 0x02);

struct ShapeWorldBoxesDesc {
    const ShapeLodBoxes* pLods = nullptr;
    const ShapeLocalBox* pLocalBoxes = nullptr;
    u16 rigidMatrix = 0;
    u8 skinned = 0;
    u8 lodCount = 0;
};

struct ShapeFshpDesc {
    u8 reserved00[0x18] = {};          // +0x00
    const LodMesh* pLodMeshes = nullptr;  // +0x18
    u8 reserved20[0x34] = {};          // +0x20
    u16 bone = 0;                      // +0x54
    u8 reserved56[0x04] = {};          // +0x56
    u8 blockWord30 = 0;                // +0x5a
    u8 lodCount = 0;                   // +0x5b
    u8 reserved5c[0x04] = {};          // +0x5c
};
static_assert(sizeof(ShapeFshpDesc) == 0x60);
static_assert(NN_OFFSETOF(ShapeFshpDesc, pLodMeshes) == 0x18);
static_assert(NN_OFFSETOF(ShapeFshpDesc, bone) == 0x54);
static_assert(NN_OFFSETOF(ShapeFshpDesc, blockWord30) == 0x5a);
static_assert(NN_OFFSETOF(ShapeFshpDesc, lodCount) == 0x5b);

struct ShapeCullEntry {
    const ShapeFshpDesc* pFshp = nullptr;     // +0x00
    u32 flags = 0;                            // +0x08
    u8 copyCount = 0;                         // +0x0c
    u8 perView = 0;                           // +0x0d
    u8 enabled = 0;                           // +0x0e
    u8 viewStride = 0;                        // +0x0f
    u8 reserved10[0x10] = {};                 // +0x10
    void* pSlots = nullptr;                   // +0x20
    u8 reserved28[0x10] = {};                 // +0x28
    const f32* pWorldSphere = nullptr;        // +0x38
    const sead::CullBox* pWorldBoxes = nullptr;  // +0x40
    u8 reserved48[0x08] = {};                 // +0x48
    const u8* pStaging = nullptr;             // +0x50
    u64 stagingSize = 0;                      // +0x58
    u8 reserved60[0x10] = {};                 // +0x60
};
static_assert(sizeof(ShapeCullEntry) == 0x70);
static_assert(NN_OFFSETOF(ShapeCullEntry, pFshp) == 0x00);
static_assert(NN_OFFSETOF(ShapeCullEntry, flags) == 0x08);
static_assert(NN_OFFSETOF(ShapeCullEntry, copyCount) == 0x0c);
static_assert(NN_OFFSETOF(ShapeCullEntry, perView) == 0x0d);
static_assert(NN_OFFSETOF(ShapeCullEntry, enabled) == 0x0e);
static_assert(NN_OFFSETOF(ShapeCullEntry, viewStride) == 0x0f);
static_assert(NN_OFFSETOF(ShapeCullEntry, pSlots) == 0x20);
static_assert(NN_OFFSETOF(ShapeCullEntry, pWorldSphere) == 0x38);
static_assert(NN_OFFSETOF(ShapeCullEntry, pWorldBoxes) == 0x40);
static_assert(NN_OFFSETOF(ShapeCullEntry, pStaging) == 0x50);
static_assert(NN_OFFSETOF(ShapeCullEntry, stagingSize) == 0x58);

/// The walk NextVisibleSubmeshRun advances: the next submesh to test, the run it found.
struct SubmeshCursor {
    s32 next = 0;     // +0x00
    s32 unk04 = -1;   // +0x04: (meaning unknown; not read here)
    s32 start = 0;    // +0x08
    s32 count = 0;    // +0x0c
    s32 unk10 = 0;    // +0x10: (meaning unknown; not read here)
};
static_assert(sizeof(SubmeshCursor) == 0x14);
static_assert(NN_OFFSETOF(SubmeshCursor, start) == 0x08);
static_assert(NN_OFFSETOF(SubmeshCursor, count) == 0x0c);

void UpdateSubmeshWorldBoxes(sead::CullBox* pWorldBoxes,
                             const ShapeWorldBoxesDesc& desc,
                             const f32* pMatrices,
                             s32 lod);

bool NextVisibleSubmeshRun(const ShapeCullEntry& entry,
                           SubmeshCursor& cursor,
                           const sead::CameraVolume& volume,
                           s32 lod);

bool BuildSubmeshRuns(SubmeshRun* pOutRuns,
                      const ShapeCullEntry& entry,
                      s32 lod,
                      u32 drawFlags,
                      const GridOccluder* pOccluder,
                      const sead::CameraVolume& volume);

s32 DrawVisibleSubmeshRuns(nn::gfx::CommandBuffer* pCmd,
                           const sead::CameraVolume& volume,
                           const ShapeCullEntry& entry,
                           u32 lod,
                           nn::gfx::GpuAddress indexBufferAddress = {});

s32 DrawUnoccludedSubmeshRuns(nn::gfx::CommandBuffer* pCmd,
                              const sead::CameraVolume& volume,
                              const GridOccluder& occluder,
                              s32 indexThreshold,
                              const ShapeCullEntry& entry,
                              u32 lod,
                              nn::gfx::GpuAddress indexBufferAddress = {});

// ---- Shape list records & items ---------------------------------------------

struct ShapeListItem;

struct ShapeListRecord {
    u64 sortKey = 0;                    // +0x00
    u32 mask = 0;                       // +0x08
    u16 subIndex = 0;                   // +0x0c
    u16 state = 0;                      // +0x0e
    const ShapeListItem* pItem = nullptr;  // +0x10
};
static_assert(sizeof(ShapeListRecord) == 0x18);
static_assert(NN_OFFSETOF(ShapeListRecord, mask) == 0x08);
static_assert(NN_OFFSETOF(ShapeListRecord, subIndex) == 0x0c);
static_assert(NN_OFFSETOF(ShapeListRecord, state) == 0x0e);
static_assert(NN_OFFSETOF(ShapeListRecord, pItem) == 0x10);

struct ShapeListMaterial {
    u32 flags = 0;         // +0x00
    u32 reserved04 = 0;    // +0x04
    u32 reserved08 = 0;    // +0x08
    u16 groupId = 0;       // +0x0c
    u16 passFlags = 0;     // +0x0e: the material's pass flags (the shadow lists' ShadowListPassFlag)
    u8 stateClass = 0;     // +0x10
    u8 viewMask = 0;       // +0x11
    u8 reserved12[2] = {}; // +0x12
};
static_assert(sizeof(ShapeListMaterial) == 0x14);
static_assert(NN_OFFSETOF(ShapeListMaterial, groupId) == 0x0c);
static_assert(NN_OFFSETOF(ShapeListMaterial, stateClass) == 0x10);
static_assert(NN_OFFSETOF(ShapeListMaterial, viewMask) == 0x11);

struct ItemSlots {
    const ShapeFshpDesc* pFshp = nullptr;
    u32 passWords[10] = {};
};

struct ItemMaterials {
    const ShapeListMaterial* pMaterials = nullptr;
};

struct ShapeListModelView {
    f32 unk60 = 0.0f;
};

struct ShapeListItemModel {
    const ItemMaterials* pParams = nullptr;
    const ShapeListModelView* pViews = nullptr;
    const f32* pSphere = nullptr;
    bool sphereInline = true;
    const ShapeCullEntry* pShapeEntries = nullptr;
};

struct ItemSubmeshRuns {
    SubmeshRun* pRuns = nullptr;               // +0x00
    const SubmeshRun* pSecondRuns = nullptr;   // +0x08
    u8 lod = 0xff;                             // +0x10
    u8 flags = 0;                              // +0x11
    u8 pad12[6] = {};                          // +0x12
    static constexpr u8 kCulledLod = 0xff;
    static constexpr s32 kBuildBit = 0;
};
static_assert(sizeof(ItemSubmeshRuns) == 0x18);
static_assert(NN_OFFSETOF(ItemSubmeshRuns, pSecondRuns) == 0x08);
static_assert(NN_OFFSETOF(ItemSubmeshRuns, lod) == 0x10);
static_assert(NN_OFFSETOF(ItemSubmeshRuns, flags) == 0x11);

struct ShapeViewLocals;
struct ShapeListItem;

/// The shape items' default part count, sphere, LOD test and pass word (their virtuals' base bodies)
s32 CalcShapeItemPartCount(const ShapeListItem& item, s32 lod);
void GetShapeItemEntrySphere(const ShapeListItem& item, f32 sph[4]);
u32 TestShapeItemLod(const ShapeListItem& item, ShapeViewLocals& locals);
u32 GetShapeItemSlotPassWord(const ShapeListItem& item, s32 k);

struct ShapeListItem {
    virtual ~ShapeListItem() = default;
    const ShapeListItemModel* pModel = nullptr;
    u32 unk10 = 0;
    u16 entryIndex = 0;
    u16 materialIndex = 0;
    u16 flags = 0;
    u8 keyLow = 0;
    u16 keyHigh = 0;
    u32 unk28 = 0;
    u32 drawFlags = 0;
    const ItemSlots* pSlots = nullptr;
    ItemSubmeshRuns* pSubmeshRuns = nullptr;
    const void* pSlotObject = nullptr;

    /// The parts (submeshes) at `lod`: by default the fshp's LOD mesh's submesh count, 0 without LOD meshes
    virtual s32 GetPartCount(s32 lod) const { return CalcShapeItemPartCount(*this, lod); }
    virtual void GetPartBox(u32 a1, s32 part, f32 box[6]) const {}
    /// The world sphere when the model's is not inline: by default the cull entry's (centre, radius at +0x10)
    virtual void GetSphere(f32 sph[4]) const { GetShapeItemEntrySphere(*this, sph); }
    /// A view's LOD test, whether the item is drawn: by default the near and side planes, the parts' submesh runs
    /// against the view's occluder and cull volume, and the geometry slot's allocation
    virtual u32 TestLod(ShapeViewLocals& locals) const { return TestShapeItemLod(*this, locals); }
    /// The pass word k: by default the slots' word
    virtual u32 GetPassWord(s32 k) const { return GetShapeItemSlotPassWord(*this, k); }
};

}  // namespace gsys
