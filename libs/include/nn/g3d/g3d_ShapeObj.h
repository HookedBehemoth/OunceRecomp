#pragma once

#include "nn/gfx/gfx_Buffer.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"

namespace nn::g3d {

// ---- Vertex attributes & key shapes -----------------------------------------

/// A vertex attribute of the shape's vertex data (bfres FVTX attribute).
struct ResVertexAttr {
    const void* pName = nullptr;                                      // +0x00
    nn::gfx::AttributeFormat format = nn::gfx::AttributeFormat_Undefined;  // +0x08
    u16 offset = 0;                                                   // +0x0c: the byte offset in the vertex
    u8 bufferIndex = 0;                                               // +0x0e
    u8 flag = 0;                                                      // +0x0f
};
static_assert(sizeof(ResVertexAttr) == 0x10);
static_assert(NN_OFFSETOF(ResVertexAttr, format) == 0x08);
static_assert(NN_OFFSETOF(ResVertexAttr, offset) == 0x0c);
static_assert(NN_OFFSETOF(ResVertexAttr, bufferIndex) == 0x0e);

/// The shape's vertex data (bfres FVTX).
struct ResVertex {
    u8 signature[0x08] = {};                                                  // +0x00
    const ResVertexAttr* pVertexAttrArray = nullptr;                          // +0x08
    const void* pVertexAttrDic = nullptr;                                     // +0x10
    const void* pMemoryPool = nullptr;                                        // +0x18
    void* pUserPtr = nullptr;                                                 // +0x20
    const nn::gfx::Buffer* const* ppVertexBufferArray = nullptr;              // +0x28: per buffer index
    const nn::gfx::BufferInfoData* pVertexBufferInfoArray = nullptr;          // +0x30: per buffer index
    const nn::gfx::VertexBufferStateInfoData* pVertexBufferStateInfoArray = nullptr;  // +0x38: per buffer index
    u8 reserved40[0x0d] = {};                                                 // +0x40
    u8 vertexBufferCount = 0;                                                 // +0x4d
    u8 pad4e[2] = {};                                                         // +0x4e
    u32 vertexCount = 0;                                                      // +0x50
    u8 pad54[4] = {};                                                         // +0x54
};
static_assert(sizeof(ResVertex) == 0x58);
static_assert(NN_OFFSETOF(ResVertex, pVertexAttrArray) == 0x08);
static_assert(NN_OFFSETOF(ResVertex, ppVertexBufferArray) == 0x28);
static_assert(NN_OFFSETOF(ResVertex, pVertexBufferInfoArray) == 0x30);
static_assert(NN_OFFSETOF(ResVertex, pVertexBufferStateInfoArray) == 0x38);
static_assert(NN_OFFSETOF(ResVertex, vertexBufferCount) == 0x4d);
static_assert(NN_OFFSETOF(ResVertex, vertexCount) == 0x50);

/// A key shape: per blendable attribute slot (position, normal, 4 tangents, 4 binormals, 8 colors) the index + 1 of
/// the vertex attribute holding the key shape's values, 0 when the key shape has none.
struct ResKeyShape {
    static constexpr s32 TargetAttribCount = 18;

    u8 targetAttribIndices[TargetAttribCount] = {};  // +0x00
    u8 reserved12[2] = {};                            // +0x12
};
static_assert(sizeof(ResKeyShape) == 0x14);

/// The shape resource (bfres FSHP).
struct ResShape {
    u8 signature[0x08] = {};                     // +0x00
    const void* pName = nullptr;                 // +0x08
    const ResVertex* pVertex = nullptr;          // +0x10
    const void* pMeshArray = nullptr;            // +0x18
    const u16* pSkinBoneIndexArray = nullptr;    // +0x20
    const ResKeyShape* pKeyShapeArray = nullptr; // +0x28: key shape 0 is the base shape
    u8 reserved30[0x24] = {};                    // +0x30
    u16 boneIndex = 0;                           // +0x54
    u16 vertexIndex = 0;                         // +0x56
    u16 skinBoneIndexCount = 0;                  // +0x58
    u8 vertexSkinCount = 0;                      // +0x5a
    u8 meshCount = 0;                            // +0x5b
    u8 keyShapeCount = 0;                        // +0x5c
    u8 targetAttribCount = 0;                    // +0x5d
    u8 pad5e[2] = {};                            // +0x5e
};
static_assert(sizeof(ResShape) == 0x60);
static_assert(NN_OFFSETOF(ResShape, pVertex) == 0x10);
static_assert(NN_OFFSETOF(ResShape, pKeyShapeArray) == 0x28);
static_assert(NN_OFFSETOF(ResShape, boneIndex) == 0x54);
static_assert(NN_OFFSETOF(ResShape, vertexSkinCount) == 0x5a);
static_assert(NN_OFFSETOF(ResShape, keyShapeCount) == 0x5c);

/// The shape uniform block: the world matrix rows and the skinning count, then the user area.
struct ShapeBlock {
    static constexpr usize Size = 0x100;

    nn::util::Float4 worldMtx[3] = {};   // +0x00: the rows of the 4x3 world matrix
    s32 vertexSkinCount = 0;             // +0x30
    u8 reserved34[0x0c] = {};            // +0x34
    u8 userArea[Size - 0x40] = {};       // +0x40
};
static_assert(sizeof(ShapeBlock) == ShapeBlock::Size);
static_assert(NN_OFFSETOF(ShapeBlock, vertexSkinCount) == 0x30);
static_assert(NN_OFFSETOF(ShapeBlock, userArea) == 0x40);

// ---- Shape object (per-copy shape block & key shape blending) ----------------

class ShapeObj {
public:
    static constexpr u32 Flag_HasSlots = 1u << 0;          // the shape blocks exist
    static constexpr u32 Flag_KeyShapeEnabled = 1u << 1;   // the blend shape buffers exist
    static constexpr u32 Flag_WeightsMask = 3u << 2;       // both: the blend shapes are calculated

    static constexpr f32 BlendWeightThreshold = 0.001f;
    static constexpr usize WorldBlockFlushSize = ShapeBlock::Size;

    /// The components of a vertex attribute format that key shapes blend; 0 for any other format.
    static s32 GetVertexFormatComponentCount(nn::gfx::AttributeFormat format);

    /// Writes the shape block: the world matrix rows, the skinning count and the user area.
    void WriteShapeBlock(ShapeBlock* pBlock, const nn::util::MatrixColumnMajor4x3f& worldMtx) const;
    /// Writes and flushes the shape block of view viewIndex (when the blocks are per view), copy bufferIndex.
    void CalculateShape(u32 viewIndex, const nn::util::MatrixColumnMajor4x3f& worldMtx, u32 bufferIndex);

    /// Blends the key shapes into copy bufferIndex of the blend shape vertex buffers: per attribute slot the first key
    /// shape with a weight sets the base attribute to weight * its value, each further one adds weight * its value.
    void CalculateBlendShape(u32 bufferIndex) const;

    const ResShape* GetResource() const { return m_pRes; }
    u32 GetFlags() const { return m_Flags; }
    u8 GetCopyCount() const { return m_BufferingCount; }
    bool IsPerView() const { return m_ViewDependent != 0; }
    bool IsEnabled() const { return m_Enabled != 0; }
    u8 GetViewStride() const { return m_ViewCount; }
    nn::gfx::Buffer* GetShapeBlockSlot(s64 slotIndex) const {
        return m_pShapeBlockArray ? &m_pShapeBlockArray[slotIndex] : nullptr;
    }

private:
    const ResShape* m_pRes = nullptr;                                    // +0x00
    u32 m_Flags = 0;                                                     // +0x08
    u8 m_BufferingCount = 0;                                             // +0x0c
    u8 m_ViewDependent = 0;                                              // +0x0d
    u8 m_Enabled = 0;                                                    // +0x0e
    u8 m_ViewCount = 0;                                                  // +0x0f
    u8 m_Reserved10[0x10] = {};                                          // +0x10
    nn::gfx::Buffer* m_pShapeBlockArray = nullptr;                       // +0x20: per view and copy
    const f32* m_pBlendWeightArray = nullptr;                            // +0x28: one per key shape
    u8 m_Reserved30[0x18] = {};                                          // +0x30
    const nn::gfx::Buffer* const* m_ppBlendShapeBufferArray = nullptr;   // +0x48: per vertex buffer, its copies
    const void* m_pUserArea = nullptr;                                   // +0x50
    u64 m_UserAreaSize : 34 = 0;                                         // +0x58
    u64 m_Reserved58 : 30 = 0;
    u8 m_Reserved60[0x10] = {};                                          // +0x60

    friend struct ShapeLayoutAssert;
};
static_assert(sizeof(ShapeObj) == 0x70);

// ---- Uniform block ring & LOD / seed writes ---------------------------------

struct ShapeMemberTable {
    static constexpr s32 Member_World = 0;
    static constexpr s32 Member_Seed = 2;
    static constexpr s32 Member_Offset = 5;
    static constexpr s32 Member_Translation = 7;
    static constexpr s32 Member_Rows = 14;
    static constexpr u32 RowStride = 0x10;
    static constexpr s32 MemberBitsPerCopy = 18;
    static constexpr u64 CopyMemberBits = 0x3ffffu;
    static constexpr s32 SingleMemberBits = 10;

    static constexpr u32 SingleMemberBytes[SingleMemberBits] = {
        0x30, 4, 4, 4, 4, 0xc, 4, 0xc, 4, 4,
    };

    u32 offset[16] = {};
};
static_assert(sizeof(ShapeMemberTable) == 0x40);

namespace RingState {
constexpr u32 CopyMask = 3u;
constexpr u32 CountShift = 2u;
constexpr u32 WrittenShift = 4u;
}  // namespace RingState

inline u32 RingNext(u32 ringState) {
    const u32 n = (ringState >> RingState::CountShift) & 3u;
    const u32 c = (ringState & RingState::CopyMask) + 1u;
    const u32 q = n ? (c / n) : 0u;
    return c - q * n;
}

constexpr u64 MemberDirtyBit(s32 member, s32 copy) {
    return 1ull << (member + ShapeMemberTable::MemberBitsPerCopy * copy);
}

struct ShapeUnit {
    bool countIsDefault = true;
    s32 countOverride = 0;
    u16 ring = 0;
    u16 shapeCount = 0;
    ShapeObj* pItems = nullptr;
    u64* pDirty = nullptr;
};

class RingBuffer {
public:
    nn::gfx::Buffer* GetSlot(u32 slot) const {
        return (m_pSlots && slot < m_SlotCount) ? &m_pSlots[slot] : nullptr;
    }

    u8* MapBlock(u32 slot) const {
        nn::gfx::Buffer* pBuf = GetSlot(slot);
        return pBuf ? static_cast<u8*>(pBuf->Map()) : nullptr;
    }

    void FlushBlock(u32 slot) const {
        if (nn::gfx::Buffer* pBuf = GetSlot(slot)) {
            pBuf->FlushMappedRange(0, m_BlockSize);
        }
    }

    void SetSlots(nn::gfx::Buffer* pSlots, u32 slotCount, usize blockSize = ShapeObj::WorldBlockFlushSize) {
        m_pSlots = pSlots;
        m_SlotCount = slotCount;
        m_BlockSize = blockSize;
    }

private:
    nn::gfx::Buffer* m_pSlots = nullptr;
    u32 m_SlotCount = 0;
    usize m_BlockSize = ShapeObj::WorldBlockFlushSize;
};

struct ShapeInstance {
    static constexpr u16 Flag_WorldPending = 1u << 1;
    static constexpr u16 Flag_SeedStored = 1u << 4;
    static constexpr u16 Flag_Identity = 1u << 7;
    static constexpr u16 Flag_SplitOffset = 1u << 8;
    static constexpr u16 Flag_SecondSphere = 1u << 9;
    static constexpr u16 Flag_KeepSphere = 1u << 10;

    static constexpr u32 SecondSphere = 32;   // floats to the second world sphere

    RingBuffer* pRingBuffer = nullptr;
    u32 placementHash = 0;
    f32* pWorldOut = nullptr;
    const f32* pSphere = nullptr;
    f32 rows[12] = {};
    f32 scale[3] = {};
    u64 dirty = 0;
    u16 ringIndex = 0;
    u16 flags = 0;
    u16 ring = 0;
    f32* pSpheresOut = nullptr;
};

struct LodSeedBounds {
    u8 reserved00[0xbc] = {};  // +0x00
    f32 boxMax[3] = {};        // +0xbc
    f32 boxMin[3] = {};        // +0xc8
};
static_assert(sizeof(LodSeedBounds) == 0xd4);
static_assert(NN_OFFSETOF(LodSeedBounds, boxMax) == 0xbc);
static_assert(NN_OFFSETOF(LodSeedBounds, boxMin) == 0xc8);

struct LodSeedUnitInfo {
    static constexpr s32 Flag_WaterFogTypeBit = 18;

    u8 reserved00[0x40] = {};        // +0x00
    f32 lodStartDistCoef = 0.0f;     // +0x40
    f32 lodMaxLevelDistScale = 0.0f; // +0x44
    u8 reserved48[0x40] = {};        // +0x48
    u32 flags = 0;                   // +0x88
    u8 reserved8c[0x0c] = {};        // +0x8c
};
static_assert(sizeof(LodSeedUnitInfo) == 0x98);
static_assert(NN_OFFSETOF(LodSeedUnitInfo, lodStartDistCoef) == 0x40);
static_assert(NN_OFFSETOF(LodSeedUnitInfo, lodMaxLevelDistScale) == 0x44);
static_assert(NN_OFFSETOF(LodSeedUnitInfo, flags) == 0x88);

struct LodSeedUnit;

struct LodSeedPlacement {
    static constexpr u32 Flag_Written = 0x100000u;

    u32 flags = 0;
    u32 row5[3] = {};
    const LodSeedBounds* pBounds = nullptr;
    LodSeedUnit* pUnit = nullptr;
    f32 generalInstanceParams[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    f32 lodStartDistCoef = 1.0f;
    f32 lodMaxLevelDistScale = 1.0f;
    s32 waterFogType = 0;
};

struct LodSeedUnit {
    ShapeUnit shapes;
    LodSeedUnitInfo* pInfo = nullptr;
    bool hasInstanceSet = false;
};

struct LodSeedEntry {
    ShapeInstance* pInstance = nullptr;
    LodSeedPlacement* pPlacement = nullptr;
    u32 word18 = 0;
};

struct LodSeedList {
    s32 count = 0;
    LodSeedEntry* pEntries = nullptr;
};

/// The instance rows of the shape block (ShapeMemberTable::Member_Rows + RowStride * row).
enum InstanceRow : s32 {
    Row_Scale = 1,
    Row_BoundsMin = 2,
    Row_BoundsMax = 3,
    Row_Unk4 = 4,
    Row_Params = 5,
    Row_Id = 6,
    Row_GeneralInstanceParams = 7,
};

/// A row into the next copy of every shape's block; the other copies are behind (shape_user_param_write)
void WriteShapeUnitRow(ShapeUnit& unit, const ShapeMemberTable& table, s32 row, const nn::util::Float4& value);

void WriteShapeUnitSeed(f32 seed,
                        ShapeUnit& unit,
                        const ShapeMemberTable& table);

void StoreShapeInstanceSeed(ShapeInstance& inst,
                            const ShapeMemberTable& table);

void WriteShapeBlockLodSeed(LodSeedList& list,
                            const ShapeMemberTable& table);

// ---- Shape draw state (ResMesh) ---------------------------------------------

enum MeshKind : u8 {
    MeshKind_Indexed = 0,
    MeshKind_MeshTasks = 1,
    MeshKind_MeshTaskGroups = 2,
};

enum ShapeGeometryMode : u8 {
    ShapeGeometryMode_None = 0,
    ShapeGeometryMode_FromByte6 = 1,
    ShapeGeometryMode_FromByte7 = 2,
};

struct GeometryModeBytes {
    static constexpr u8 None = 0xffu;

    u8 reserved00[0x06] = {};  // +0x00
    u8 unk06 = None;           // +0x06
    u8 unk07 = None;           // +0x07
};
static_assert(sizeof(GeometryModeBytes) == 0x08);
static_assert(NN_OFFSETOF(GeometryModeBytes, unk06) == 0x06);
static_assert(NN_OFFSETOF(GeometryModeBytes, unk07) == 0x07);

struct GeometryModeOwner {
    u8 reserved00[0xb8] = {};                  // +0x00
    const GeometryModeBytes* pBytes = nullptr; // +0xb8
};
static_assert(sizeof(GeometryModeOwner) == 0xc0);
static_assert(NN_OFFSETOF(GeometryModeOwner, pBytes) == 0xb8);

struct GeometryModeSource {
    u8 reserved00[0x28] = {};                  // +0x00
    const GeometryModeOwner* pOwner = nullptr; // +0x28
};
static_assert(sizeof(GeometryModeSource) == 0x30);
static_assert(NN_OFFSETOF(GeometryModeSource, pOwner) == 0x28);

struct ResMaterialProgram {
    static constexpr u32 MeshKindLimit = 4u;

    u8 reserved00[0x22c] = {};  // +0x000
    u32 meshKindWord = 0;       // +0x22c
};
static_assert(sizeof(ResMaterialProgram) == 0x230);
static_assert(NN_OFFSETOF(ResMaterialProgram, meshKindWord) == 0x22c);

struct ResShapeMaterial {
    static constexpr u8 Unk158Mask = 7u;
    static constexpr u8 Unk15aMask = 3u;

    u8 reserved00[0x20] = {};                               // +0x000
    s32 programCount = 0;                                   // +0x020
    u8 pad24[4] = {};                                       // +0x024
    const ResMaterialProgram* const* ppPrograms = nullptr;  // +0x028
    u8 reserved30[0x128] = {};                              // +0x030
    u8 unk158 = 0;                                          // +0x158
    u8 reserved159 = 0;                                     // +0x159
    u8 unk15a = 0;                                          // +0x15a
    u8 pad15b[5] = {};                                      // +0x15b
};
static_assert(sizeof(ResShapeMaterial) == 0x160);
static_assert(NN_OFFSETOF(ResShapeMaterial, programCount) == 0x20);
static_assert(NN_OFFSETOF(ResShapeMaterial, ppPrograms) == 0x28);
static_assert(NN_OFFSETOF(ResShapeMaterial, unk158) == 0x158);
static_assert(NN_OFFSETOF(ResShapeMaterial, unk15a) == 0x15a);

struct ShapeStateSlot {
    u8 reserved00[0x18] = {};                        // +0x00
    const GeometryModeSource* pProgram = nullptr;    // +0x18
    const void* pProgramObject = nullptr;            // +0x20: hashed by its address into the state key
    u8 reserved28[0x10] = {};  // +0x28
    u32 stateKey = 0;          // +0x38
    u8 pad3c[4] = {};          // +0x3c
};
static_assert(sizeof(ShapeStateSlot) == 0x40);
static_assert(NN_OFFSETOF(ShapeStateSlot, pProgram) == 0x18);
static_assert(NN_OFFSETOF(ShapeStateSlot, pProgramObject) == 0x20);
static_assert(NN_OFFSETOF(ShapeStateSlot, stateKey) == 0x38);

namespace ShapeStateKey {
constexpr s32 ModeShift = 20;
constexpr u32 Material158 = 1u;
constexpr u32 Material15a = 2u;
constexpr u32 GeometryFromByte7 = 4u;
constexpr u32 GeometryNone = 8u;
constexpr s32 ProgramHashShift = 7;
constexpr u32 ProgramHashMask = 0x1fffu;
constexpr u32 NameHashMask = 0x7fu;
}  // namespace ShapeStateKey

/// Gives a mesh's handle back to the engine's handle table (not ported)
void ReleaseShapeHandle(s32* pHandle);

struct ResMesh {
    static constexpr s32 SlotCount = 23;
    static constexpr s32 NoHandle = -1;

    void SetDrawState(const ResShapeMaterial& material);

    ShapeStateSlot slots[SlotCount];                     // +0x000..+0x5bf
    u8 reserved5c0[0xde] = {};                           // +0x5c0
    u8 geometryMode = ShapeGeometryMode_None;            // +0x69e
    MeshKind meshKind = MeshKind_Indexed;                // +0x69f
    u8 reserved6a0[4] = {};                              // +0x6a0
    u32 meshTaskCount = 0;                               // +0x6a4
    s32 handle = NoHandle;                               // +0x6a8
    u8 reserved6ac[4] = {};                              // +0x6ac
    u32 nameHash = 0;                                    // +0x6b0
    u8 pad6b4[4] = {};                                   // +0x6b4
};
static_assert(sizeof(ResMesh) == 0x6b8);
static_assert(NN_OFFSETOF(ResMesh, slots) == 0x000);
static_assert(NN_OFFSETOF(ResMesh, geometryMode) == 0x69e);
static_assert(NN_OFFSETOF(ResMesh, meshKind) == 0x69f);
static_assert(NN_OFFSETOF(ResMesh, meshTaskCount) == 0x6a4);
static_assert(NN_OFFSETOF(ResMesh, handle) == 0x6a8);
static_assert(NN_OFFSETOF(ResMesh, nameHash) == 0x6b0);

struct ShapeLayoutAssert {
    static_assert(NN_OFFSETOF(ShapeObj, m_pRes) == 0x00);
    static_assert(NN_OFFSETOF(ShapeObj, m_Flags) == 0x08);
    static_assert(NN_OFFSETOF(ShapeObj, m_BufferingCount) == 0x0c);
    static_assert(NN_OFFSETOF(ShapeObj, m_ViewDependent) == 0x0d);
    static_assert(NN_OFFSETOF(ShapeObj, m_Enabled) == 0x0e);
    static_assert(NN_OFFSETOF(ShapeObj, m_ViewCount) == 0x0f);
    static_assert(NN_OFFSETOF(ShapeObj, m_pShapeBlockArray) == 0x20);
    static_assert(NN_OFFSETOF(ShapeObj, m_pBlendWeightArray) == 0x28);
    static_assert(NN_OFFSETOF(ShapeObj, m_ppBlendShapeBufferArray) == 0x48);
    static_assert(NN_OFFSETOF(ShapeObj, m_pUserArea) == 0x50);
    static_assert(NN_OFFSETOF(ShapeObj, m_Reserved60) == 0x60);
};

}  // namespace nn::g3d
