#pragma once

#include "nn/g3d/g3d_MemoryBlock.h"
#include "nn/gfx/gfx_Buffer.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"
#include "nn/util/util_MathTypes.h"

namespace gsys {
struct ModelInfo;        // gsys_ModelUnit.h
struct ShapeResource;    // gsys_ModelUnit.h
struct LodMesh;          // gsys_DrawList.h
struct ShapeLocalBox;    // gsys_DrawList.h
struct ShapeSphere;      // gsys_ShapeCull.h
}

namespace sead {
struct CullBox;
}

namespace nn::g3d {

// ---- Vertex attributes & key shapes -----------------------------------------

/// A vertex attribute of the shape's vertex data (bfres FVTX attribute).
struct ResVertexAttr {
    const void* pName = nullptr;                                      // +0x00
    nn::gfx::AttributeFormat format = nn::gfx::AttributeFormat_Undefined;  // +0x08
    u16 offset = 0;                                                   // +0x0c: the byte offset in the vertex
    u8 bufferIndex = 0;                                               // +0x0e
    u8 flag = 0;                                                      // +0x0f: bit 0: key shapes blend it
};
static_assert(sizeof(ResVertexAttr) == 0x10);
static_assert(NN_OFFSETOF(ResVertexAttr, format) == 0x08);
static_assert(NN_OFFSETOF(ResVertexAttr, offset) == 0x0c);
static_assert(NN_OFFSETOF(ResVertexAttr, bufferIndex) == 0x0e);

/// The shape's vertex data (bfres FVTX).
struct ResVertex {
    static constexpr u32 VertexBufferCountMax = 256;

    u8 signature[0x08] = {};                                                  // +0x00
    const ResVertexAttr* pVertexAttrArray = nullptr;                          // +0x08
    const void* pVertexAttrDic = nullptr;                                     // +0x10
    const void* pMemoryPool = nullptr;                                        // +0x18
    void* pUserPtr = nullptr;                                                 // +0x20
    const nn::gfx::Buffer* const* ppVertexBufferArray = nullptr;              // +0x28: per buffer index
    const nn::gfx::BufferInfoData* pVertexBufferInfoArray = nullptr;          // +0x30: per buffer index
    const nn::gfx::VertexBufferStateInfoData* pVertexBufferStateInfoArray = nullptr;  // +0x38: per buffer index
    u8 reserved40[0x0c] = {};                                                 // +0x40
    u8 vertexAttrCount = 0;                                                   // +0x4c
    u8 vertexBufferCount = 0;                                                 // +0x4d
    u8 pad4e[2] = {};                                                         // +0x4e
    u32 vertexCount = 0;                                                      // +0x50
    u8 vertexSkinCount = 0;                                                   // +0x54: the most bones a vertex takes
    u8 pad55[3] = {};                                                         // +0x55
};
static_assert(sizeof(ResVertex) == 0x58);
static_assert(NN_OFFSETOF(ResVertex, pVertexAttrArray) == 0x08);
static_assert(NN_OFFSETOF(ResVertex, ppVertexBufferArray) == 0x28);
static_assert(NN_OFFSETOF(ResVertex, pVertexBufferInfoArray) == 0x30);
static_assert(NN_OFFSETOF(ResVertex, pVertexBufferStateInfoArray) == 0x38);
static_assert(NN_OFFSETOF(ResVertex, vertexBufferCount) == 0x4d);
static_assert(NN_OFFSETOF(ResVertex, vertexCount) == 0x50);
static_assert(NN_OFFSETOF(ResVertex, vertexSkinCount) == 0x54);

/// A key shape: per blendable attribute slot (position, normal, 4 tangents, 4 binormals, 8 colors) the index + 1 of
/// the vertex attribute holding the key shape's values, 0 when the key shape has none.
struct ResKeyShape {
    static constexpr s32 TargetAttribCount = 18;

    u8 targetAttribIndices[TargetAttribCount] = {};  // +0x00
    u8 reserved12[2] = {};                            // +0x12
};
static_assert(sizeof(ResKeyShape) == 0x14);

/// ResShape::flags
enum class ResShapeFlag : u32 {
    None = 0,
    SubMeshBoundaryConsistent = 1u << 2,
};
NN_UTIL_ENUM_FLAGS(ResShapeFlag)

/// The shape resource (bfres FSHP).
struct ResShape {
    /// flags: every LOD has the same submesh boundaries (the nn::g3d name)

    u8 signature[0x04] = {};                     // +0x00
    ResShapeFlag flags = ResShapeFlag::None;                               // +0x04: Flag_*
    const void* pName = nullptr;                 // +0x08
    const ResVertex* pVertex = nullptr;          // +0x10
    const gsys::LodMesh* pMeshArray = nullptr;   // +0x18: one per LOD
    const u16* pSkinBoneIndexArray = nullptr;    // +0x20
    const ResKeyShape* pKeyShapeArray = nullptr; // +0x28: key shape 0 is the base shape
    u8 reserved30[0x08] = {};                    // +0x30
    const gsys::ShapeLocalBox* pSubMeshBounds = nullptr;   // +0x38: each LOD's submeshes' boxes, then the whole mesh's
    const nn::util::Float4* pSphereArray = nullptr;        // +0x40: the local spheres: one, or one per skin bone
    const gsys::ShapeResource* pUserPtr = nullptr;         // +0x48
    u16 index = 0;                               // +0x50: its own number in the model
    u16 materialIndex = 0;                       // +0x52
    u16 boneIndex = 0;                           // +0x54: the bone its visibility follows
    u16 vertexIndex = 0;                         // +0x56
    u16 skinBoneIndexCount = 0;                  // +0x58
    u8 vertexSkinCount = 0;                      // +0x5a
    u8 meshCount = 0;                            // +0x5b: the LODs
    u8 keyShapeCount = 0;                        // +0x5c
    u8 targetAttribCount = 0;                    // +0x5d
    u16 reserved5e = 0;                          // +0x5e: (the shape blocks' first seed)
};
static_assert(sizeof(ResShape) == 0x60);
static_assert(NN_OFFSETOF(ResShape, flags) == 0x04);
static_assert(NN_OFFSETOF(ResShape, pVertex) == 0x10);
static_assert(NN_OFFSETOF(ResShape, pKeyShapeArray) == 0x28);
static_assert(NN_OFFSETOF(ResShape, pMeshArray) == 0x18);
static_assert(NN_OFFSETOF(ResShape, pSubMeshBounds) == 0x38);
static_assert(NN_OFFSETOF(ResShape, pSphereArray) == 0x40);
static_assert(NN_OFFSETOF(ResShape, pUserPtr) == 0x48);
static_assert(NN_OFFSETOF(ResShape, index) == 0x50);
static_assert(NN_OFFSETOF(ResShape, materialIndex) == 0x52);
static_assert(NN_OFFSETOF(ResShape, boneIndex) == 0x54);
static_assert(NN_OFFSETOF(ResShape, vertexSkinCount) == 0x5a);
static_assert(NN_OFFSETOF(ResShape, meshCount) == 0x5b);
static_assert(NN_OFFSETOF(ResShape, keyShapeCount) == 0x5c);

/// The shape uniform block: the world matrix rows and the skinning count, then the user area.
struct ShapeBlock {
    static constexpr usize Size = 0x100;

    nn::util::Float4 worldMtx[3] = {};   // +0x00: the rows of the 4x3 world matrix
    s32 vertexSkinCount = 0;             // +0x30
    u32 seed = 0;                        // +0x34: the LOD seed (gsys::WriteShapeBlockLodSeed); at first the resource's +0x5e
    u8 reserved38[0x08] = {};            // +0x38
    u8 userArea[Size - 0x40] = {};       // +0x40
};
static_assert(sizeof(ShapeBlock) == ShapeBlock::Size);
static_assert(NN_OFFSETOF(ShapeBlock, vertexSkinCount) == 0x30);
static_assert(NN_OFFSETOF(ShapeBlock, userArea) == 0x40);

// ---- Shape object (per-copy shape block & key shape blending) ----------------

class ShapeObj {
public:
    enum Flag : u32 {
        Flag_HasSlots = 1u << 0,              // the shape blocks exist
        Flag_KeyShapeEnabled = 1u << 1,       // the blend shape buffers exist
        Flag_KeyShapeBuffersMade = 1u << 2,   // SetupBlockBuffer made the blend buffers
        Flag_WeightsMask = 3u << 2,           // both: the blend shapes are calculated
    };

    static constexpr f32 BlendWeightThreshold = 0.001f;
    static constexpr usize WorldBlockFlushSize = ShapeBlock::Size;

    /// What Initialize makes, and where in the memory
    struct InitializeArgument {
        const ResShape* pRes = nullptr;          // +0x00
        s32 copyCount = 1;                       // +0x08
        s32 viewCount = 1;                       // +0x0c
        bool viewDependent = false;              // +0x10: a block per view
        bool bounding = true;                    // +0x11
        u8 pad12[6] = {};                        // +0x12
        usize userAreaSize = 0;                  // +0x18
        MemoryLayout layout;                     // +0x20
        MemoryBlock worldBoxes{0x10};            // +0x30: each LOD's submeshes' (not of a skinned shape)
        MemoryBlock shapeBlocks;                 // +0x50
        MemoryBlock blendWeights;                // +0x70: one per key shape
        MemoryBlock blendWeightBits{4};          // +0x90: a bit per key shape
        MemoryBlock worldSphere{0x10};           // +0xb0
        MemoryBlock blendBufferArrays;           // +0xd0: a pointer per vertex buffer
        MemoryBlock blendBuffers;                // +0xf0: the copies of each buffer that key shapes blend
        MemoryBlock userArea;                    // +0x110

        void CalculateMemorySize();
    };

    /// Makes the shape in the memory, no key shape in use; false when the memory is too small
    bool Initialize(const InitializeArgument& arg, void* pMemory, usize memorySize);
    void ClearBlendWeights();
    /// The alignment of its shape blocks (per view and copy) and key shapes' blend buffers in GPU memory
    usize GetBlockBufferAlignment(const nn::gfx::Device* pDevice) const;
    /// The bytes of its shape blocks (per view and copy) and key shapes' blend buffers in GPU memory
    usize CalculateBlockBufferSize(const nn::gfx::Device* pDevice) const;
    /// Its shape blocks (per view and copy) and key shapes' blend buffers made in the pool at the offset, when they fit in memorySize bytes (and there are any): whether they fit
    bool SetupBlockBuffer(const nn::gfx::Device* pDevice, nn::gfx::MemoryPool* pPool, s64 offset, usize memorySize);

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
    void SetResource(const ResShape* pRes) { m_pRes = pRes; }
    gsys::ShapeSphere* GetWorldSphere() const { return m_pWorldSphere; }
    void SetWorldSphere(gsys::ShapeSphere* pSphere) { m_pWorldSphere = pSphere; }
    sead::CullBox* GetWorldBoxes() const { return m_pWorldBoxes; }
    void SetWorldBoxes(sead::CullBox* pBoxes) { m_pWorldBoxes = pBoxes; }
    u32 GetFlags() const { return m_Flags; }
    u8 GetCopyCount() const { return m_ViewCount; }
    bool IsPerView() const { return m_ViewDependent != 0; }
    bool IsEnabled() const { return m_BlockViewCount != 0; }
    bool HasBlocks() const { return (m_Flags & Flag_HasSlots) != 0; }
    u8 GetViewStride() const { return m_CopyCount; }
    void SetShapeBlockArray(nn::gfx::Buffer* pArray) { m_pShapeBlockArray = pArray; }
    /// The copy of a vertex buffer that the key shapes blend, or null (they do not blend it)
    const nn::gfx::Buffer* GetBlendShapeBuffer(u32 index, s32 copy) const {
        if (m_ppBlendShapeBufferArray == nullptr || m_ppBlendShapeBufferArray[index] == nullptr) return nullptr;
        return m_ppBlendShapeBufferArray[index] + copy;
    }
    nn::gfx::Buffer* GetShapeBlockSlot(s64 slotIndex) const {
        return m_pShapeBlockArray ? &m_pShapeBlockArray[slotIndex] : nullptr;
    }

private:
    void InitializeBlendBuffers(const InitializeArgument& arg, void* pMemory);
    /// The shape blocks, at the origin
    void SetupShapeBlocks(const nn::gfx::Device* pDevice, nn::gfx::MemoryPool* pPool, s64 offset);
    /// The blend buffers, with the vertex buffers' contents
    void SetupBlendBuffers(const nn::gfx::Device* pDevice, nn::gfx::MemoryPool* pPool, s64 offset);

    const ResShape* m_pRes = nullptr;                                    // +0x00
    u32 m_Flags = 0;                                                     // +0x08
    u8 m_ViewCount = 0;                                                  // +0x0c
    u8 m_ViewDependent = 0;                                              // +0x0d
    u8 m_BlockViewCount = 0;                                             // +0x0e: the views with a block each
    u8 m_CopyCount = 0;                                                  // +0x0f
    void* m_pMemoryPool = nullptr;                                       // +0x10: the blocks' memory ...
    u64 m_MemoryPoolOffset = 0;                                          // +0x18: ... and their place in it
    nn::gfx::Buffer* m_pShapeBlockArray = nullptr;                       // +0x20: per view and copy
    f32* m_pBlendWeightArray = nullptr;                                  // +0x28: one per key shape
    u32* m_pBlendWeightBits = nullptr;                                   // +0x30: a bit per key shape
    gsys::ShapeSphere* m_pWorldSphere = nullptr;                         // +0x38
    sead::CullBox* m_pWorldBoxes = nullptr;                              // +0x40: each LOD's submeshes' boxes, or null
    nn::gfx::Buffer** m_ppBlendShapeBufferArray = nullptr;               // +0x48: per vertex buffer, its copies
    const void* m_pUserArea = nullptr;                                   // +0x50
    u64 m_UserAreaSize : 34 = 0;                                         // +0x58
    u64 m_Reserved58 : 30 = 0;
    void* m_pUserPtr = nullptr;                                          // +0x60
    void* m_pMemory = nullptr;                                           // +0x68

    friend struct ShapeLayoutAssert;
};
static_assert(sizeof(ShapeObj) == 0x70);

// ---- Uniform block ring & LOD / seed writes ---------------------------------

struct ShapeMemberTable {
    static constexpr s32 Member_World = 0;
    static constexpr s32 Member_SkinCount = 1;
    static constexpr s32 Member_Seed = 2;
    static constexpr s32 Member_Index = 3;    // the instance's number
    static constexpr s32 Member_Unk4 = 4;     // an f32, 0
    static constexpr s32 Member_Offset = 5;
    static constexpr s32 Member_Serial = 6;   // counts up with every instance made
    static constexpr s32 Member_Translation = 7;
    static constexpr s32 Member_Unk8 = 8;     // gsys::ModelInstance::lodNibbles
    static constexpr s32 Member_Opacity = 9;
    static constexpr s32 Member_Rows = 14;
    static constexpr s32 MemberCount = 15;    // the ones used here
    static constexpr s32 RowCount = 8;
    static constexpr u32 RowStride = 0x10;
    static constexpr s32 CopyMax = 3;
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
constexpr u32 CountMask = 3u << CountShift;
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
    u8 unk06 = None;           // +0x06: not None: ShapeGeometryMode_FromByte6
    u8 unk07 = None;           // +0x07: not None (and unk06 None): ShapeGeometryMode_FromByte7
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
    u8 unk158 = 0;                                          // +0x158: its low 3 bits 1: ShapeStateKey::Material158
    u8 reserved159 = 0;                                     // +0x159
    u8 unk15a = 0;                                          // +0x15a: its low 2 bits not 1: ShapeStateKey::Material15a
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
    static_assert(NN_OFFSETOF(ShapeObj, m_ViewCount) == 0x0c);
    static_assert(NN_OFFSETOF(ShapeObj, m_ViewDependent) == 0x0d);
    static_assert(NN_OFFSETOF(ShapeObj, m_BlockViewCount) == 0x0e);
    static_assert(NN_OFFSETOF(ShapeObj, m_CopyCount) == 0x0f);
    static_assert(NN_OFFSETOF(ShapeObj, m_pShapeBlockArray) == 0x20);
    static_assert(NN_OFFSETOF(ShapeObj, m_pBlendWeightArray) == 0x28);
    static_assert(NN_OFFSETOF(ShapeObj, m_ppBlendShapeBufferArray) == 0x48);
    static_assert(NN_OFFSETOF(ShapeObj, m_pUserArea) == 0x50);
    static_assert(NN_OFFSETOF(ShapeObj, m_pMemory) == 0x68);
    static_assert(sizeof(ShapeObj::InitializeArgument) == 0x130);
};

}  // namespace nn::g3d
