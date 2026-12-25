#pragma once

#include "engine/engine_Boundary.h"
#include "agl/agl_Draw.h"
#include "engine/engine_Boundary.h"
#include "agl/agl_DrawHolder.h"
#include "agl/agl_DrawContext.h"
#include "agl/agl_OcclusionDepth.h"
#include "agl/agl_Parameter.h"
#include "agl/agl_RenderTarget.h"
#include "agl/agl_TextureSampling.h"
#include "gsys/gsys_EnvUniformBlock.h"
#include "gsys/gsys_FoliageRes.h"
#include "gsys/gsys_PointerRing.h"
#include "gsys/gsys_ResourceLoad.h"
#include "nn/os/os_Atomic.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"
#include "nn/os/os_Mutex.h"
#include "sead/sead_OffsetList.h"
#include "sead/sead_Random.h"
#include "nn/util/util_EnumFlags.h"

namespace sead {
class Heap;
}  // namespace sead

namespace gsys {

struct GameBancParamResource;
struct FoliageStage;

struct RmViewRecord;   // gsys_Env.h

struct NamedFlagTable;   // (gsys_Env.h)

// ---- Foliage parameter ID map & Murmur3-32 (foliage/param_id_lookup) --------

struct FoliageParamIdSlot {
    u32 key = 0;
    u32 value = 0;
};

struct FoliageParamIdMap {
    FoliageParamIdSlot* pSlots = nullptr;   // +0x00
    u32 used = 0;                           // +0x08
    u32 capacity = 0;                       // +0x0c

    void Clear();
    // The key with the value, unless the map holds it
    void Insert(u32 key, u32 value = 0u);
    void Set(u32 key, u32 value);
    const FoliageParamIdSlot* FindSlot(u32 key) const;
    s32 Find(u32 key) const;
    s32 LookupByPath(const char* pPath) const;
    // The engine's lookups of a parameter's id by its name (below 0: none), in the shoot branches' map and the shoot
    // leaves'
    GUEST_CALL(vegetation_shootbranch_id_lookup) s32 FindShootBranchId(const char* pName) const;
    GUEST_CALL(vegetation_shootleaf_id_lookup) s32 FindShootLeafId(const char* pName) const;
};

static_assert(NN_OFFSETOF(FoliageParamIdMap, used) == 0x08);
static_assert(sizeof(FoliageParamIdMap) == 0x10);

usize ExtractFoliageParamPathStem(const char* pPath, char* pOut, usize outCapacity);

// ---- The foliage culling objects (engine layouts) -------------------------------------------------------------------
//
// The foliage system F (the singleton), its vegetation manager, the culling context C and its scene culling object,
// the mesh objects, the views, and the storage block lists the compute passes bind. Every field at its engine offset;
// the reserved bytes are the parts these functions do not read.

// A ring of storage blocks (0x28 bytes): the current block is the one the ring's index selects (the first when the
// index is past the count)
class StorageBlockList {
public:
    virtual ~StorageBlockList() = default;

    agl::ShaderStorageBlock& GetCurrentBlock() const {
        const u32 index = currentIndex < blockCount ? currentIndex : 0u;
        return pBlocks[static_cast<s32>(index)];
    }

    // The other block, when there are several
    void SwapBuffer() {
        if (bufferCount >= 2) currentIndex = 1u - currentIndex;
    }

    u32 unk08 = 0;
    u32 bufferCount = 0;                         // +0x0c: the double buffering swaps the index when 2 or more
    u32 currentIndex = 0;                        // +0x10
    u32 reserved14 = 0;
    u32 blockCount = 0;                          // +0x18
    u32 reserved1c = 0;
    agl::ShaderStorageBlock* pBlocks = nullptr;  // +0x20
};
static_assert(NN_OFFSETOF(StorageBlockList, bufferCount) == 0x0c);
static_assert(NN_OFFSETOF(StorageBlockList, currentIndex) == 0x10);
static_assert(NN_OFFSETOF(StorageBlockList, blockCount) == 0x18);
static_assert(NN_OFFSETOF(StorageBlockList, pBlocks) == 0x20);
static_assert(sizeof(StorageBlockList) == 0x28);

// The FoliageShader.sharcb programs, in the shader table's order
enum class FoliageProgram : u32 {
    DrawList = 0,          // foliage_draw_list
    DrawListUnified = 1,   // foliage_draw_list_unified: VFC_TYPE ENABLE_GRASS_CUT UPDATE_PROJ_SHADOW_CULLING IS_OUTPUT_GATHER_QUERY
    MeshTurf = 2,          // foliage_mesh_turf: STEP MOTION_OUTPUT_ENABLED ENABLE_VFOC SPECIAL_MODE
    MeshLeaf = 3,          // foliage_mesh_leaf: STEP FOLIAGE_TYPE ENABLE_VFOC MOTION SPECIAL
    MeshImpostor = 4,      // foliage_mesh_impostor: FOLIAGE_TYPE VFC_TYPE IS_DEPTH_SHADOW MOTION SPECIAL
};

// The foliage system's shader table
struct FoliageShaderTable {
    u8 reserved00[0x10] = {};
    u32 programCount = 0;                                   // +0x10
    u32 reserved14 = 0;
    const agl::ShaderProgram* const* ppPrograms = nullptr;  // +0x18: FoliageProgram order

    // The program (the first when the table is shorter)
    const agl::ShaderProgram& GetProgram(FoliageProgram program) const {
        const u32 index = static_cast<u32>(program);
        return *ppPrograms[programCount > index ? index : 0u];
    }
};
static_assert(NN_OFFSETOF(FoliageShaderTable, programCount) == 0x10);
static_assert(NN_OFFSETOF(FoliageShaderTable, ppPrograms) == 0x18);

struct FoliageResShootBranch;
struct FoliageResShootLeaf;
struct FoliageShootLeafRecord;       // gsys_FoliageParam.h
struct FoliageShootLeafDrawRecord;
struct FoliageResDefaultLeaf;
struct FoliageResFlower;
struct FoliageResShapeParamEx;
struct FoliageResTexSet;
struct FoliageResStone;
struct FoliageResMoss;
struct FoliageResTurf;
struct FoliageResTexArray;

// The parameters of one kind: their ids by name, and the resources by id
template <typename T>
struct FoliageParamList {
    FoliageParamIdMap ids;                              // +0x00
    u32 shapeParamHashCount = 0;                        // +0x10
    u32* pShapeParamHashes = nullptr;                   // +0x18: the hash of each parameter's file name's stem (a
                                                        // ShapeParamEx's: what branches and leaves refer to it by)
    s32 handleCount = 0;                                // +0x20
    FoliageResHandle<T>** ppHandles = nullptr;          // +0x28
    s32 fileCount = 0;                                  // +0x30
    u32 pad34 = 0;
    FoliageResFileRef* pFiles = nullptr;                // +0x38: the pack's files of the list, during the load
    u8 reserved40[8] = {};
    const char* pSuffix = nullptr;                      // +0x48: the end of the list's file names in the pack
    const char* pPrefix = nullptr;                      // +0x50: their start (a folder)
    u8 reserved58[8] = {};
};
static_assert(NN_OFFSETOF(FoliageParamList<void>, pFiles) == 0x38);
static_assert(NN_OFFSETOF(FoliageParamList<void>, pPrefix) == 0x50);
static_assert(sizeof(FoliageParamList<void>) == 0x60);

// The textures of one kind: their ids by name, and the resources by id
struct FoliageTexTable {
    // Its textures' list file asked for through the batch (f_82c04000); the list read, its textures asked for and
    // their ids made (f_82c04200); the textures' resources taken (f_82c04a00)
    GUEST_CALL(vegetation_tex_table_request) void Request(FoliageResBatch* pBatch);
    GUEST_REPLACE(vegetation_tex_table_load) void Load(FoliageResBatch* pBatch, sead::Heap* pHeap, sead::Heap* pWorkHeap);
    GUEST_CALL(vegetation_tex_table_bind) void Bind();

    u32 kind = 0;                                                       // +0x00: 0..5, the table's list file
    u32 reserved04 = 0;
    FoliageParamIdMap ids;                                              // +0x08
    u32 handleCount = 0;                                                // +0x18
    FoliageResHandle<FoliageResTexArray>* const* ppHandles = nullptr;   // +0x20
    FoliageResRef listRef;                                              // +0x28: its list file's
    s32 refCount = 0;                                                   // +0x30
    u32 pad34 = 0;
    FoliageResRef* pRefs = nullptr;                                     // +0x38: its textures', during the load

    // The id of the texture a name (a path) refers to, 0 for none
    s32 FindId(const char* pName) const;
    // Its slot, null for none (f_80cb21f0)
    const FoliageParamIdSlot* Find(const char* pName) const;
};
static_assert(NN_OFFSETOF(FoliageTexTable, handleCount) == 0x18);
static_assert(NN_OFFSETOF(FoliageTexTable, pRefs) == 0x38);
static_assert(sizeof(FoliageTexTable) == 0x40);

// What a cut plant is to the game: a shoot leaf's (one a shoot leaf parameter, vegetation_shoot_param_pack)
struct FoliageUnitKind {
    u32 leafTexture;               // its leaf texture's id in the shoot textures
    f32 grassCutEffectEmitRate;    // GrassCutEffectEmitRate
};
static_assert(sizeof(FoliageUnitKind) == 0x8);

// A flower's (one a flower parameter)
struct FoliageShootKind {
    u32 texture;      // its texture's id in the flower textures
    s32 shapeType;    // ShapeType; 0: the cut plant's kind is 1, else 2
    f32 width;        // FlowerWidth, of the cut plant's unk18
    f32 height;       // FlowerHeight, of the cut plant's unk1c
};
static_assert(sizeof(FoliageShootKind) == 0x10);

// VegetationManager::drawnMeshes: an impostor kind whose info file was read
namespace VegetationDrawnMesh {
constexpr u32 Ornament = 1u << 0;
constexpr u32 LowTreeShootLeaf = 1u << 1;
constexpr u32 LowTree = 1u << 2;
}  // namespace VegetationDrawnMesh

// A parameter's slot: its shoot leaf's SoundType and NoDrop, whether it has the leaf's (a shoot branch's: its first
// leaf's slot)
struct FoliageLeafSlot {
    s32 soundType = 0;      // +0x0
    u8 noDrop = 0;          // +0x4
    u8 hasLeaf = 0;         // +0x5
    u8 pad06[2] = {};
};
static_assert(sizeof(FoliageLeafSlot) == 8);

// A slot a parameter, cleared (f_810aaab0)
struct FoliageLeafSlots {
    s32 count = 0;                   // +0x0
    u32 pad04 = 0;
    FoliageLeafSlot* pSlots = nullptr;   // +0x8

    GUEST_CALL(vegetation_leaf_slots_create) void Create(s32 slotCount, sead::Heap* pHeap);
};
static_assert(sizeof(FoliageLeafSlots) == 0x10);

struct VegetationManager {
    // The parameter lists, resource lists and node trees read from their files, and the GPU blocks made and filled
    // (flags bit 0: the files' handles kept for a load of the same files after this one)
    GUEST_REPLACE(vegetation_res_lists_load) void LoadResLists(sead::Heap* pHeap, sead::Heap* pWorkHeap, u32 flags);
    // Every parameter block packed from the lists, then the cut plants' kinds (flags bit 0: the names of what misses
    // a part read)
    GUEST_REPLACE(vegetation_shoot_param_pack) void PackShootParams(u32 flags);
    // leafSlots and branchSlots filled from the shoot leaves and branches (f_80cb3150)
    GUEST_REPLACE(vegetation_leaf_slots_fill) void FillLeafSlots();
    // Pack the parameters of each kind into the GPU blocks (flags: bit 0 reads the names of what misses a part)
    GUEST_REPLACE(vegetation_shootbranch_params) void UpdateShootBranchParams(u32 flags);
    GUEST_REPLACE(vegetation_undergrowth_leaf_params) void UpdateShootLeafParams(u32 flags);
    // The defaults' shoot leaf parameters, after the slots above (four leaves, then eight)
    GUEST_REPLACE(vegetation_default4leaf_params) void UpdateDefault4LeafParams(u32 flags);
    GUEST_REPLACE(vegetation_default8leaf_params) void UpdateDefault8LeafParams(u32 flags);
    // One shoot leaf's two records packed from its handle and its shape's (flags bit 0 as above): a null or empty handle
    // clears record +0, +0xb, +4 and the draw record's textures
    GUEST_REPLACE(vegetation_shoot_param_register) void RegisterShootLeaf(u32 flags, FoliageShootLeafRecord* pRecord,
                                                                         FoliageShootLeafDrawRecord* pDraw,
                                                                         FoliageResHandle<FoliageResShootLeaf>* const* ppLeaf,
                                                                         FoliageResHandle<FoliageResShapeParamEx>* const* ppShape);
    // The flowers' records and their textures' records (flowerParam), the texture sets' and their textures'
    // (texSetParam); flags bit 0 as above
    GUEST_REPLACE(vegetation_flower_params) void UpdateFlowerParams(u32 flags);
    GUEST_REPLACE(vegetation_tex_param_block_pack) void UpdateTexSetParams(u32 flags);
    // The stones' (stoneParam), the moss's (mossParam) and the turf's (turfParam) parameters: the engine's
    GUEST_REPLACE(vegetation_stone_params) void UpdateStoneParams(u32 flags);
    GUEST_REPLACE(vegetation_moss_params) void UpdateMossParams(u32 flags);
    GUEST_REPLACE(vegetation_turf_params) void UpdateTurfParams(u32 flags);

    u8 reserved000[4] = {};
    u32 drawnMeshes = 0;                         // +0x004: which impostors are drawn (VegetationDrawnMesh: their info read)
    u8 reserved008[0x18 - 8] = {};
    agl::ShaderStorageBlock nodeTree;            // +0x018: SsboNodeTree
    agl::UniformBlock shootBranchParam;          // +0x0a8: UboShootBranchParam
    agl::UniformBlock shootLeafParam;            // +0x130: UboShootLeafParam
    agl::UniformBlock shootLeafDrawParam;        // +0x1b8
    u32 shootLeafFirst = 0;                      // +0x240: the first leaf parameter's slot
    u32 shootLeafCount = 0;                      // +0x244
    u32 shootLeafEnd = 0;                        // +0x248: the slot after the default four-leaf ones
    u32 reserved24c = 0;
    agl::UniformBlock shootTexParam;             // +0x250: the shoot textures' records
    agl::UniformBlock flowerParam;               // +0x2d8
    agl::UniformBlock stoneParam;                // +0x360: cStoneParam
    agl::UniformBlock mossParam;                 // +0x3e8: of the moss and the frost
    agl::UniformBlock turfParam;                 // +0x470: cTurfParam (the turf binds it as UboShootLeafParam)
    agl::UniformBlock texSetParam;               // +0x4f8: the texture sets and their textures' records
    agl::ShaderStorageBlock behaviourOrnament;   // +0x580: SsboVegeBehaviour(_Ornament)
    agl::ShaderStorageBlock behaviourLowTree;    // +0x610: SsboVegeBehaviour(_LowTree)
    FoliageTexTable shootTextures;               // +0x6a0
    FoliageTexTable mossTextures;                // +0x6e0
    FoliageTexTable flowerTextures;              // +0x720
    FoliageTexTable stoneTextures;               // +0x760
    FoliageTexTable turfTextures;                // +0x7a0
    FoliageTexTable setTextures;                 // +0x7e0
    FoliageParamList<FoliageResShootBranch> shootBranches;        // +0x820
    FoliageParamList<FoliageResShootLeaf> shootLeaves;            // +0x880
    FoliageParamList<FoliageResFlower> flowers;                   // +0x8e0
    FoliageParamList<void> branchNodeTrees;                       // +0x940
    FoliageParamList<void> leafNodeTrees;                         // +0x9a0
    FoliageParamList<FoliageResShapeParamEx> leafShapeParams;     // +0xa00
    FoliageParamList<FoliageResShapeParamEx> branchShapeParams;   // +0xa60
    FoliageResList<FoliageResDefaultLeaf> default4Leaves;        // +0xac0: ResShootLeafUndergrowthList/Default4Leaf
    FoliageResList<FoliageResDefaultLeaf> default8Leaves;        // +0xaf0: ResShootLeafUndergrowthList/Default8Leaf
    FoliageResList<FoliageResStone> stones;                      // +0xb20: ResStoneList/Default
    FoliageResList<FoliageResMoss> mosses;                       // +0xb50: ResMossList/Default
    FoliageResList<FoliageResTurf> turfs;                        // +0xb80: ResTurfList/Default
    FoliageResList<FoliageResTexSet> texSets;                    // +0xbb0: ResForestList/Default
    u32 unitKindCount = 0;                                        // +0xbe0: what the cut plants are to the game
    u32 reservedbe4 = 0;
    FoliageUnitKind* pUnitKinds = nullptr;                        // +0xbe8
    u32 shootKindCount = 0;                                       // +0xbf0
    u32 reservedbf4 = 0;
    FoliageShootKind* pShootKinds = nullptr;                      // +0xbf8
    FoliageLeafSlots leafSlots;                                   // +0xc00: one a shoot leaf parameter (f_80cb3150)
    FoliageLeafSlots branchSlots;                                 // +0xc10: one a shoot branch parameter
};
static_assert(NN_OFFSETOF(VegetationManager, nodeTree) == 0x18);
static_assert(NN_OFFSETOF(VegetationManager, shootBranchParam) == 0xa8);
static_assert(NN_OFFSETOF(VegetationManager, shootLeafParam) == 0x130);
static_assert(NN_OFFSETOF(VegetationManager, shootTexParam) == 0x250);
static_assert(NN_OFFSETOF(VegetationManager, turfParam) == 0x470);
static_assert(NN_OFFSETOF(VegetationManager, behaviourOrnament) == 0x580);
static_assert(NN_OFFSETOF(VegetationManager, behaviourLowTree) == 0x610);
static_assert(NN_OFFSETOF(VegetationManager, shootTextures) == 0x6a0);
static_assert(NN_OFFSETOF(VegetationManager, shootBranches) == 0x820);
static_assert(NN_OFFSETOF(VegetationManager, branchShapeParams) == 0xa60);
static_assert(NN_OFFSETOF(VegetationManager, default4Leaves) == 0xac0);
static_assert(NN_OFFSETOF(VegetationManager, texSets) == 0xbb0);
static_assert(NN_OFFSETOF(VegetationManager, pShootKinds) == 0xbf8);
static_assert(NN_OFFSETOF(VegetationManager, branchSlots) == 0xc10);

// The stride of a block member's elements in words, the member in the current copy, the flush of the current copy to
// the GPU (when its pool is CPU cached)
u32 GetMemberStride(const agl::UniformBlock& block, s32 member);
u8* GetMemberData(const agl::UniformBlock& block, s32 member);
void FlushCurrentCopy(const agl::UniformBlock& block);

// FoliageSystem::flags (read as a byte, a halfword or a doubleword; only these bits are tested)
enum class FoliageSystemFlag : u64 {
    None = 0,
    MeshDrawsOff = 1u << 1,   // the mesh drawers draw nothing
    GatherOff = 1u << 0,   // the gathered actors and points are not taken
    DrawListsOff = 1u << 2,   // the dispatches return at once
    ProjShadowCulling = 1u << 3,   // ORed into UPDATE_PROJ_SHADOW_CULLING
    LowTreeImpostorOff = 1u << 4,
    OrnamentOff = 1u << 5,   // no Ornament impostor, no Ornament leaf mesh
    Undergrowth4LeafOff = 1u << 6,
    Undergrowth8LeafOff = 1u << 7,
    TurfOff = 1u << 8,   // also no gather draws
    MossOff = 1u << 9,   // also no frost
    StoneOff = 1u << 10,
    ForestOff = 1u << 11,
    GridLeafOff = 1u << 12,
    OrnamentLeafOff = 1u << 13,
    SystemWaitFlushOff = 7u << 14,   // any of them: a system wait drawer flushes nothing
    LowTreeLeafOff = (1u << 4) | (1u << 13),
    GatherDrawAnyPass = 1u << 14,   // the gather draw's flush-for-read skipped
    GatherDrawFlush = 1u << 15,   // the gather draw flushes its list in every pass
    GatherDrawFlushByKind = 1u << 16,   // the gather draw flushes by its kind and the pass
    LodSetting = 1u << 18,   // the stage's LodSetting (else LodSetting_hh)
};
NN_UTIL_ENUM_FLAGS(FoliageSystemFlag)

enum class FoliageSystemLodFlag : u64 {
    None = 0,
    OrnamentOn = 1u << 22,   // with the argument's override: the Ornament distance far
    OrnamentFar = 1u << 23,   // (off: the Ornament distance 0)
    LowTreeOn = 1u << 24,
    LowTreeNear = 1u << 25,
    LowTreeFar = 1u << 26,
};
NN_UTIL_ENUM_FLAGS(FoliageSystemLodFlag)

enum class FoliageSystemFlag31 : u8 {
    None = 0,
    FrostDraw = 1u << 0,
    GatherDraw = 1u << 1,
    StoneDraw = 1u << 2,
    ForestDraw = 1u << 3,
};
NN_UTIL_ENUM_FLAGS(FoliageSystemFlag31)

// The update's argument (0x32 bytes): words holding FoliageCtxArgUnset are not set
constexpr u32 FoliageCtxArgUnset = 0x7fc00000u;
constexpr usize FoliageCtxArgSize = 0x32;

struct FoliageCtxArg {
    u8 forceFarBands = 0;                        // +0x00: the LOD overrides of the system's flags 22 / 24 on
    u8 dispatchOff = 0;                          // +0x01: bit 0: the dispatches return at once
    u8 forestOff = 0;                            // +0x02: bit 0
    u8 reserved03 = 0;
    u32 globalParam14 = FoliageCtxArgUnset;      // +0x04: the global parameters' +0x14
    u32 specialMode = FoliageCtxArgUnset;         // +0x08: sets the flags word's bit 0; the global parameters' +0x15c
    u32 turfStart = FoliageCtxArgUnset;          // +0x0c: the turf band's start (TurfStart)
    u32 turfEnd = FoliageCtxArgUnset;            // +0x10: its end (written 0 when only the start is set)
    u32 turf1PolyLen = FoliageCtxArgUnset;       // +0x14: Turf_1PolyLen
    u32 turfFarPow = FoliageCtxArgUnset;         // +0x18: TurfFarPow
    u8 flags1c = 0;                              // +0x1c: the flags word's bits 18..
    u8 overrideDistances = 0;                    // +0x1d: bit 0 the distances below
    u8 reserved1e[2] = {};
    f32 distOrnament = 0.0f;                     // +0x20
    f32 distLowTreeShootLeaf = 0.0f;             // +0x24
    f32 distLowTree = 0.0f;                      // +0x28
    f32 unitDrawDistance = 0.0f;                 // +0x2c: the global parameters' unitDrawDistance (else 100)
    u8 clearFlags = 0;                           // +0x30: clears the flags word's bits 1 and 3
    u8 flags31 = 0;                              // +0x31: the flags word's bits 5..
};
static_assert(NN_OFFSETOF(FoliageCtxArg, globalParam14) == 0x04);
static_assert(NN_OFFSETOF(FoliageCtxArg, turfFarPow) == 0x18);
static_assert(NN_OFFSETOF(FoliageCtxArg, flags1c) == 0x1c);
static_assert(NN_OFFSETOF(FoliageCtxArg, distOrnament) == 0x20);

// The foliage system (the engine's singleton)
struct FoliageCullContext;
struct FrameTimer;
struct ModelView;
enum class FoliageGatherSubmit : u32;
struct FoliageGatherQuery;

/// FoliageSystem::flags30
enum class FoliageSystemFlag30 : u8 {
    None = 0,
    NoShaderTable = 1u << 0,
    Running = 1u << 3,
    MossDraw = 1u << 7,
};
NN_UTIL_ENUM_FLAGS(FoliageSystemFlag30)

struct FoliageSystem {
    u8 reserved000[0x30] = {};

    FoliageSystemFlag30 flags30 = FoliageSystemFlag30::None;  // +0x030
    FoliageSystemFlag31 flags31 = FoliageSystemFlag31::None;  // +0x031
    u8 reserved032[0xb8 - 0x32] = {};
    sead::OffsetList<FoliageCullContext> contexts;      // +0x0b8
    nn::os::MutexType contextMutex;              // +0x0d0: for the contexts
    const FoliageCullContext* pCullContext = nullptr;   // +0x0f0
    const FoliageShaderTable* pShaderTable = nullptr;   // +0x0f8
    u8 reserved100[0x120 - 0x100] = {};
    VegetationManager* pManager = nullptr;       // +0x120
    u8 reserved128[0x140 - 0x128] = {};
    FoliageCtxArg ctxArg;                        // +0x140: the contexts' argument of the frame
    u8 reserved174[0x178 - 0x174] = {};
    engine::res::Handle pack;                    // +0x178: the foliage's pack (its parameter files)
    u8 reserved1a0[0x2b0 - 0x1a0] = {};
    FoliageSystemFlag flags = FoliageSystemFlag::None;  // +0x2b0
    FoliageSystemLodFlag lodFlags = FoliageSystemLodFlag::None;  // +0x2b8

    static FoliageSystem* s_pInstance;

    // Queues a query in the first culling context
    FoliageGatherSubmit PostGatherQuery(FoliageGatherQuery* pQuery);

    // The frame's compute work of every context: the draw lists and the impostors (cull_pass_calls_a_scene), the meshes'
    // placement (cull_pass_vegetation), the depth shadow's impostors (cull_pass_calls_c)
    void DispatchCulling(agl::DrawHolder& holder, RmViewRecord& view);
    void DispatchMeshPlacement(agl::DrawHolder& holder, RmViewRecord& view);
    void DispatchShadowImpostors(agl::DrawHolder& holder, RmViewRecord& view);

private:
    template <typename F>
    void ForEachContext(F dispatch);
};
static_assert(NN_OFFSETOF(FoliageSystem, contextMutex) == 0xd0);
static_assert(NN_OFFSETOF(FoliageSystem, flags31) == 0x31);
static_assert(NN_OFFSETOF(FoliageSystem, contexts) == 0xb8);
static_assert(NN_OFFSETOF(FoliageSystem, pCullContext) == 0xf0);
static_assert(NN_OFFSETOF(FoliageSystem, pShaderTable) == 0xf8);
static_assert(NN_OFFSETOF(FoliageSystem, pManager) == 0x120);
static_assert(NN_OFFSETOF(FoliageSystem, ctxArg) == 0x140);
static_assert(NN_OFFSETOF(FoliageSystem, pack) == 0x178);
static_assert(NN_OFFSETOF(FoliageSystem, flags) == 0x2b0);
static_assert(NN_OFFSETOF(FoliageSystem, lodFlags) == 0x2b8);

// A dynamic unit as the GPU reads it (SsboUnitPlacement)
struct FoliageTaskRecord {
    nn::util::Float3 position{};                 // +0x00
    u8 reserved0c[0x30 - 0x0c] = {};
    u16 kind = 0;                                // +0x30
    u8 reserved32[0x40 - 0x32] = {};
};
static_assert(NN_OFFSETOF(FoliageTaskRecord, kind) == 0x30);
static_assert(sizeof(FoliageTaskRecord) == 0x40);

/// FoliageCutRecord::flags
enum class FoliageCutRecordFlag : u32 {
    None = 0,
    Task = 1u << 0,                              // of a unit the game placed,
    LowTree = 1u << 1,                           // of the LowTree kind (else the Ornament)
};
NN_UTIL_ENUM_FLAGS(FoliageCutRecordFlag)

// A unit the GPU cut (SsboGrassCut)
struct FoliageCutRecord {
    nn::util::Float3 position{};                 // +0x00
    u32 kind = 0;                                // +0x0c
    FoliageCutRecordFlag flags = FoliageCutRecordFlag::None;  // +0x10
    u32 reserved14 = 0;
    u32 reserved18 = 0;
    u32 reserved1c = 0;
};
static_assert(sizeof(FoliageCutRecord) == 0x20);

/// FoliageGrassCutQuery::flags
enum class FoliageGrassCutQueryFlag : u8 {
    None = 0,
    Swept = 1u << 0,                             // along sweep with a scale,
    SweptByRadius = 1u << 1,                     // with both: along radiusSweep, by the radius
    Unk2 = 1u << 2,                              // the GPU's flag 2
};
NN_UTIL_ENUM_FLAGS(FoliageGrassCutQueryFlag)

// A cut to test the grass with: a sphere, or one swept both ways along a vector
struct FoliageGrassCutQuery {
    nn::util::Float3 position{};                 // +0x00
    f32 radius = 0.0f;                           // +0x0c
    f32 unk10 = 0.0f;
    FoliageGrassCutQueryFlag flags = FoliageGrassCutQueryFlag::None;  // +0x14
    u8 reserved15[0x24 - 0x15] = {};
    // The swept cut's directions, from the middle both ways (none when the x is the default not-a-number)
    // +0x24: FoliageGrassCutQueryFlag::Swept's, scaled by 0.35 (FoliageGrassCutQueryFlag::SweptByRadius too) or 0.75
    nn::util::Float3 sweep{};
    // +0x30: FoliageGrassCutQueryFlag::Swept with FoliageGrassCutQueryFlag::SweptByRadius: scaled by the radius
    nn::util::Float3 radiusSweep{};
};
static_assert(NN_OFFSETOF(FoliageGrassCutQuery, flags) == 0x14);
static_assert(NN_OFFSETOF(FoliageGrassCutQuery, sweep) == 0x24);
static_assert(sizeof(FoliageGrassCutQuery) == 0x3c);

// The grass cut block's members
namespace FoliageGrassCutMember {
enum : s32 { Start, Radius, Direction, Length, RecordCount, Unk5, Flags, Unk7, Records };
}  // namespace FoliageGrassCutMember

// A ring of messages with the free ones of their array
template <typename T>
struct FoliageMessagePool {
    // The free list's head: the first free message's index (-1 none), and a count of the changes
    static constexpr u32 None = 0xffffffffu;
    static constexpr u64 ChangeStep = 1ull << 32;
    static constexpr u64 ChangeMask = 0xffffffff00000000ull;

    PointerRing<T> ring;                         // +0x00
    T* pMessages = nullptr;                      // +0x28
    u64 freeHead = 0;                            // +0x30

    // A free message, or null (its first word is the next one's index)
    T* Allocate() {
        nn::os::AtomicRef<u64> head(freeHead);
        u64 seen = head.load(nn::os::MemoryOrder_Acquire);
        for (;;) {
            const u32 index = static_cast<u32>(seen);
            if (index == None) return nullptr;
            T& message = pMessages[index];
            s32 next;
            nn::util::CopyMemory(&next, &message, sizeof(next));
            const u64 changed = ((seen & ChangeMask) + ChangeStep) | static_cast<u64>(static_cast<s64>(next));
            if (head.compare_exchange_strong(seen, changed)) return &message;
        }
    }
    void Free(T* pMessage) {
        nn::os::AtomicRef<u64> head(freeHead);
        u64 seen = head.load(nn::os::MemoryOrder_Acquire);
        for (;;) {
            const u32 next = static_cast<u32>(seen);
            nn::util::CopyMemory(pMessage, &next, sizeof(next));
            const u64 index = static_cast<u64>(pMessage - pMessages);
            if (head.compare_exchange_strong(seen, index | ((seen & ChangeMask) + ChangeStep))) return;
        }
    }
};

// Who hears of the cuts
struct FoliageCutReceiver {
    u8 reserved000[0x80] = {};
    FoliageMessagePool<FoliageCutRecord> cuts;   // +0x080
    u8 reserved0b8[0x1b8 - 0xb8] = {};
    u8 hasCutItems = 0;                          // +0x1b8: the gather list has cut plants
};
static_assert(NN_OFFSETOF(FoliageCutReceiver, cuts) == 0x80);
static_assert(NN_OFFSETOF(FoliageCutReceiver, hasCutItems) == 0x1b8);

/// FoliageTask::flags
enum class FoliageTaskFlag : u32 {
    None = 0,
    Cut = 1u << 0,
};
NN_UTIL_ENUM_FLAGS(FoliageTaskFlag)

// A unit the game placed
struct FoliageTask {
    u8 reserved00[0xc] = {};
    FoliageTaskFlag flags = FoliageTaskFlag::None;  // +0x0c
    FoliageTaskRecord record;                    // +0x10
    u8 reserved50[0x60 - 0x50] = {};
    void* pOwner = nullptr;                      // +0x60: told of the cut

    // grass_cut_task_notify
    void NotifyCut();
    // The engine's (f_82e39e40): the owner's actor gets the event, or is deleted
    GUEST_CALL(grass_cut_owner_event) static void NotifyOwner(void* pOwner);
};
static_assert(NN_OFFSETOF(FoliageTask, flags) == 0x0c);
static_assert(NN_OFFSETOF(FoliageTask, pOwner) == 0x60);

// A kind's units the game placed (0x98 bytes)
struct FoliageTaskList {
    u8 reserved00[0x28] = {};
    nn::os::MutexType mutex;                     // +0x28
    u8 reserved48[0x70 - 0x48] = {};
    s32 taskCount = 0;                           // +0x70
    u32 reserved74 = 0;
    FoliageTask** ppTasks = nullptr;             // +0x78
    u8 reserved80[0x98 - 0x80] = {};

    // grass_cut_task_match: the units a cut is of are told; whether one of them was not cut yet
    bool NotifyCut(const FoliageCutRecord& cut);
};
static_assert(NN_OFFSETOF(FoliageTaskList, mutex) == 0x28);
static_assert(NN_OFFSETOF(FoliageTaskList, ppTasks) == 0x78);
static_assert(sizeof(FoliageTaskList) == 0x98);

// A unit placement record (0x48 bytes): the units of one kind (0 LowTree, 1 Ornament) of a set (0 the dynamic units,
// 1 the placement files)
struct FoliageUnitRecord {
    u8 reserved00[8] = {};
    u32 flags = 0;                               // +0x08: bit 0 filled (the file loader clears it in the word)
    u32 kind = 0;                                // +0x0c: 0 LowTree, 1 Ornament (its placement file's name)
    u32 enabled = 0;                             // +0x10
    s32 unk14 = 0;                               // +0x14: above 0: the blocks are made already
    u32 blockSetCount = 0;                       // +0x18: 2 for the dynamic units (double buffered), else 1
    u32 currentIndex = 0;                        // +0x1c: the headers' and lists' index
    u32 unitCount = 0;                           // +0x20
    u32 reserved24 = 0;
    u32 headerCount = 0;                         // +0x28
    u32 reserved2c = 0;
    agl::ShaderStorageBlock* pHeaders = nullptr; // +0x30: SsboUnitPlacement
    u32 listCount = 0;                           // +0x38
    u32 reserved3c = 0;
    StorageBlockList* pLists = nullptr;          // +0x40: SsboUnitPlacementForWrite

    // cull_veg_task_records_write: a dynamic record's units into the current blocks
    void WriteTasks(const FoliageTaskList& tasks);
    bool IsFilled() const { return (flags & 1u) != 0; }
    bool IsDynamic() const { return enabled == 0; }
    // The record's blocks (its headers and lists), for n units and the file's word and byte counts; the dynamic units'
    // are two sets of 0x400 units
    GUEST_REPLACE(cull_task_block_create) void CreateTaskBlocks(sead::Heap* pHeap, s32 n, s32 sWords, s32 bBytes);
    // An enabled record's blocks, from its placement file when it is loaded, else empty
    GUEST_REPLACE(cull_task_block_fill) void Fill(ResourceLoadHandle& handle, sead::Heap* pHeap);
    // The engine's: its kind's placement file (Foliage/Placement/<folder>/<banc>.<kind>.flnt) asked for in the handle
    GUEST_CALL(foliage_unit_placement_file_load) void LoadFile(ResourceLoadHandle* pHandle, const char* pFolder, const char* pBanc);
    // The engine's: the blocks given back
    GUEST_CALL(cull_task_blocks_destroy) void DestroyTaskBlocks();
    bool HasUnits() const { return IsFilled() && unitCount != 0; }
    const StorageBlockList& GetCurrentList() const {
        const u32 index = currentIndex < listCount ? currentIndex : 0u;
        return pLists[static_cast<s32>(index)];
    }
    const agl::ShaderStorageBlock& GetCurrentHeader() const {
        const u32 index = currentIndex < headerCount ? currentIndex : 0u;
        return pHeaders[static_cast<s32>(index)];
    }
};
static_assert(NN_OFFSETOF(FoliageUnitRecord, flags) == 0x08);
static_assert(NN_OFFSETOF(FoliageUnitRecord, currentIndex) == 0x1c);
static_assert(NN_OFFSETOF(FoliageUnitRecord, unitCount) == 0x20);
static_assert(NN_OFFSETOF(FoliageUnitRecord, headerCount) == 0x28);
static_assert(NN_OFFSETOF(FoliageUnitRecord, pHeaders) == 0x30);
static_assert(NN_OFFSETOF(FoliageUnitRecord, listCount) == 0x38);
static_assert(NN_OFFSETOF(FoliageUnitRecord, pLists) == 0x40);
static_assert(sizeof(FoliageUnitRecord) == 0x48);

// A list the GPU fills whose counters the game takes each frame (engine: actor_records_read_b)
struct FoliageCounterList {
    static constexpr u32 ArgumentCount = 3;

    u8 reserved00[0x9] = {};
    u8 argument = 0;                             // +0x09: into the block's indirect arguments
    u8 reserved0a[0x2] = {};
    u32 counts[3] = {};                          // +0x0c: the counters read back (0, 1 and 3)
    StorageBlockList blocks;                     // +0x18

    // Takes the current block's counters and starts it anew
    void ReadBack();
    // The indirect arguments' first contents: no groups, the argument's size; each buffer when double buffered
    GUEST_REPLACE(cull_draw_list_args_init) void InitArguments();
};
static_assert(NN_OFFSETOF(FoliageCounterList, argument) == 0x09);
static_assert(NN_OFFSETOF(FoliageCounterList, counts) == 0x0c);
static_assert(NN_OFFSETOF(FoliageCounterList, blocks) == 0x18);

// A grid placement record (0x130 bytes): placement types 4..9
struct FoliageGridRecord {
    u8 reserved00[8] = {};
    u8 loaded = 0;                               // +0x08: 1 when the file is loaded
    u8 reserved09[0x0c - 0x09] = {};
    s32 unk0c = 0;                               // +0x0c: above 0: the blocks are given back before a file fills them
    u8 reserved10 = 0;
    u8 tooLarge = 0;                             // +0x11: the file's words did not fit in the heap
    u8 reserved12[2] = {};
    u32 cellCount = 0;                           // +0x14
    // +0x18: the placement file's words 2..7 (version 3 on): placement type 7's (and 8's) band values the UboCtx reads
    // (type 9's: words)
    f32 fileValues[6] = {};
    u32 type = 0;                                // +0x30: which of the six (0 Undergrowth4 ..; its placement file's name)
    u8 reserved34[0x38 - 0x34] = {};
    agl::ShaderStorageBlock unitPlacement;       // +0x38: SsboUnitPlacement (the GPU address of the cells' block)
    StorageBlockList cells;                      // +0x0c8: the file's words
    FoliageCounterList drawList;                 // +0x0f0: SsboUnitPlacement_DrawList (the indirect arguments)

    // The blocks from the placement file when the type is enabled and its file loaded, else empty; then the draw
    // list's arguments
    GUEST_REPLACE(foliage_grid_block_fill) void Fill(ResourceLoadHandle& handle, u32 enabled, sead::Heap* pHeap);
    // The cells' block for the words of that many cells and extra values, and the header with its address; the words,
    // or 0 when the heap has no room for them
    GUEST_REPLACE(cull_address_block_create) s32 CreateBlocks(sead::Heap* pHeap, s32 cellCount, s32 extraCount);
    // The engine's: the cells' blocks given back
    GUEST_CALL(cull_block_list_release) static void ReleaseBlocks(StorageBlockList* pList);
    // The engine's: its type's placement file (Foliage/Placement/<folder>/<banc>.<area>.<kind>.flnt) asked for in the
    // handle when the type is enabled
    GUEST_CALL(foliage_placement_file_load) void LoadFile(ResourceLoadHandle* pHandle, const char* pFolder, const char* pBanc, const char* pArea, bool enabled);
};
static_assert(NN_OFFSETOF(FoliageGridRecord, loaded) == 0x08);
static_assert(NN_OFFSETOF(FoliageGridRecord, cellCount) == 0x14);
static_assert(NN_OFFSETOF(FoliageGridRecord, fileValues) == 0x18);
static_assert(NN_OFFSETOF(FoliageGridRecord, type) == 0x30);
static_assert(NN_OFFSETOF(FoliageGridRecord, tooLarge) == 0x11);
static_assert(NN_OFFSETOF(FoliageGridRecord, unitPlacement) == 0x38);
static_assert(NN_OFFSETOF(FoliageGridRecord, cells) == 0xc8);
static_assert(NN_OFFSETOF(FoliageGridRecord, drawList) == 0xf0);
static_assert(sizeof(FoliageGridRecord) == 0x130);

// A plant the GPU cut, as the game takes it.
struct FoliageCutItem {
    s32 kind = 0;                    // +0x00: 0: textureIndex is of the manager's unit kinds, 1 and 2: of its shoot kinds
    u32 unk04 = 0;
    f32 young = 0.0f;                // +0x08: the leaf particle's Young
    f32 wither = 0.0f;               // +0x0c: its Wither
    u32 unitKind = 0;                // +0x10
    u32 textureIndex = 0;            // +0x14: the leaf particle's texture index
    nn::util::Float2 scale = {};     // +0x18: its scale; y is the item's height
    nn::util::Float3 position = {};  // +0x20: in the world
    nn::util::Float3 direction = {}; // +0x2c: with the normal, the leaf's rotation
    nn::util::Float3 normal = {};    // +0x38: a kind 2 item's place is half its height along it
};
static_assert(NN_OFFSETOF(FoliageCutItem, scale) == 0x18);
static_assert(NN_OFFSETOF(FoliageCutItem, normal) == 0x38);
static_assert(sizeof(FoliageCutItem) == 0x44);

/// FoliageActorRecord::flags
enum class FoliageActorRecordFlag : u32 {
    None = 0,
    Bit31 = 1u << 0,                 // (the bits of the GPU's flags)
    Bit30 = 1u << 1,
    Bit29 = 1u << 2,
};
NN_UTIL_ENUM_FLAGS(FoliageActorRecordFlag)

// What the GPU found near a moving thing: where it is and how it moved since the last frame
struct FoliageActorRecord {
    FoliageActorRecordFlag flags = FoliageActorRecordFlag::None;  // +0x00
    u32 kind = 0;                    // +0x04
    u32 key = 0;                     // +0x08: names the thing over the frames
    u32 unk0c = 0;
    u32 unk10 = 0;
    u32 unk14 = 0;
    nn::util::Float3 position = {};  // +0x18
    u32 age = 0;                     // +0x24: the frames it has been found
    nn::util::Float3 direction = {}; // +0x28
    f32 speed = 0.0f;                // +0x34
    nn::util::Float3 movement = {};  // +0x38: since the last frame (NaN at first)
    f32 turn = 0.0f;                 // +0x44: the angle between the directions
    f32 speedChange = 0.0f;          // +0x48
};
static_assert(NN_OFFSETOF(FoliageActorRecord, position) == 0x18);
static_assert(NN_OFFSETOF(FoliageActorRecord, direction) == 0x28);
static_assert(NN_OFFSETOF(FoliageActorRecord, movement) == 0x38);

// A point the GPU found
struct FoliageGatherPoint {
    nn::util::Float3 position = {};  // +0x00
    u32 unk0c = 0;
    nn::util::Float3 unk10 = {};
    u32 unk1c = 0;
    u32 unk20 = 0;
    u32 unk24 = 0;
};
static_assert(sizeof(FoliageGatherPoint) == 0x28);

// Records in use and those that are free (a free one's first word links the next)
template <typename T>
struct FoliageRecordPool {
    s32 count = 0;                   // +0x00
    s32 capacity = 0;
    T** ppItems = nullptr;           // +0x08
    T* pFree = nullptr;              // +0x10
    u64 reserved18 = 0;

    void FreeAll() {
        for (s32 i = 0; i < count; i++) {
            nn::util::CopyMemory(ppItems[i], &pFree, sizeof(pFree));
            pFree = ppItems[i];
        }
        count = 0;
    }
    T* Alloc() {
        T* pItem = pFree;
        if (pItem != nullptr) nn::util::CopyMemory(&pFree, pItem, sizeof(pFree));
        if (count < capacity) ppItems[count++] = pItem;
        return pItem;
    }
};
static_assert(sizeof(FoliageRecordPool<FoliageActorRecord>) == 0x20);

// Finds the index of a key (open addressing; key 0: a free slot)
struct FoliageKeyTable {
    struct Slot {
        u32 key;
        s32 index;
    };
    static constexpr s32 NotFound = -1;

    Slot* pSlots = nullptr;          // +0x00
    u32 count = 0;
    u32 capacity = 0;

    s32 Find(u32 key) const;
    void Clear();
    void Insert(u32 key, s32 index);
};
static_assert(sizeof(FoliageKeyTable) == 0x10);

struct FoliageCutItemBuffer {
    u32 capacity = 0;
    u32 reserved04 = 0;
    FoliageCutItem* pItems = nullptr;
};
static_assert(sizeof(FoliageCutItemBuffer) == 0x10);

// A gather list (0x128 bytes): the GPU's gather counters and records, double buffered
struct FoliageGatherList {
    u8 kind = 0;                                 // +0x00: 1 counts members 1 and 4 too
    u8 reserved01[7] = {};
    StorageBlockList blocks;                     // +0x08: FoliageSsboGather
    u32 actorCount = 0;                          // +0x30: the counters read back (members 0, 2, 3, 6..11, 1 and 4)
    u32 actorBuffer = 0;                         // +0x34: actors[]'s current one
    u32 pointBuffer = 0;                         // +0x38: points[]'s
    u32 cutItemCount = 0;                        // +0x3c: the items taken
    u32 cutCount = 0;                            // +0x40
    u32 unk44 = 0;                               // member 2's (libs reads neither this nor the next ones)
    u32 unk48 = 0;                               // member 3's
    u32 pointCount = 0;                          // +0x4c
    u32 unk50[2] = {};                           // members 6 and 7's
    u32 triangleCounts[4] = {};                  // +0x58: what a moss, frost, stone or forest draw adds
    FoliageRecordPool<FoliageActorRecord> actors[2];   // +0x68
    FoliageKeyTable actorKeys;                   // +0xa8: of the current actors
    u32 cutItemBuffer = 0;                       // +0xb8
    u32 cutItemCounts[2] = {};                   // +0xbc
    u32 reservedc4 = 0;
    FoliageCutItemBuffer cutItems[2];            // +0xc8
    FoliageRecordPool<FoliageGatherPoint> points[2];   // +0xe8

    // The buffer swap at the frame's start: the other block when double buffered; returns the current block's index
    u32 SwapBuffer();
    // The current block's counters cleared (its records are the GPU's)
    void ClearCounters();
    // The frame's start: takes what the GPU gathered (the cut plants, the actors with last frame's, the points)
    void ReadBack(const FoliageSystem& system, sead::Random& random);

private:
    void ReadCounters();
    void ReadCutItems(const VegetationManager& manager, sead::Random& random);
    void ReadActors();
    void ReadPoints();
};
static_assert(NN_OFFSETOF(FoliageGatherList, blocks) == 0x08);
static_assert(NN_OFFSETOF(FoliageGatherList, actors) == 0x68);
static_assert(NN_OFFSETOF(FoliageGatherList, actorKeys) == 0xa8);
static_assert(NN_OFFSETOF(FoliageGatherList, cutItems) == 0xc8);
static_assert(NN_OFFSETOF(FoliageGatherList, points) == 0xe8);
static_assert(sizeof(FoliageGatherList) == 0x128);

// A gather list's counters cleared in its current block (members 0 to 4 and 6 to 11), at its creation
GUEST_REPLACE(cull_gather_counters_init) void InitGatherCounters(StorageBlockList* pBlocks);

// The engine's: count words from the source into a member's elements from the first, at the member's stride
GUEST_CALL(ubo_member_words_write) void WriteMemberWordsOfGame(const agl::UniformBlock* pBlock, u8* pCpu, s32 member,
                                                               const void* pSource, u32 first, u32 count);

namespace FoliageSceneState {
constexpr u32 TasksChanged = 1u << 0;   // (cleared when the dynamic units' blocks are written)
constexpr u32 Ready = 1u << 1;
}  // namespace FoliageSceneState

// The scene load's argument (foliage_scene_setup's, 0x350 bytes)
struct FoliageSceneLoadArg {
    // A name in its own buffer (0x110 bytes)
    struct Name {
        char* pBuffer = nullptr;                 // +0x00
        s32 bufferSize = 0;                      // +0x08
        u8 reserved0c[0x110 - 0x0c] = {};

        // The name, cut at the buffer's end (the engine writes the last byte each time it reads one)
        const char* Get() const {
            pBuffer[bufferSize - 1] = '\0';
            return pBuffer;
        }
    };

    sead::Heap* pHeap = nullptr;                 // +0x000: the blocks' heap
    u8 reserved008[0x18 - 0x08] = {};
    FoliageStage* pStage = nullptr;              // +0x018: the stage object (null: none)
    Name folder;                                 // +0x020: the placement folder
    Name banc;                                   // +0x130: the banc
    Name area;                                   // +0x240: the grid files' third part
};
static_assert(NN_OFFSETOF(FoliageSceneLoadArg, pStage) == 0x18);
static_assert(NN_OFFSETOF(FoliageSceneLoadArg, banc) == 0x130);
static_assert(NN_OFFSETOF(FoliageSceneLoadArg, area) == 0x240);
static_assert(sizeof(FoliageSceneLoadArg) == 0x350);

extern const agl::utl::ParameterTypeId FoliageStageParamTypeId;

// The scene culling object: the unit and grid placements, the draw lists, the gather lists
struct FoliageScene {
    u8 reserved000[8] = {};
    u32 state = 0;                               // +0x008: FoliageSceneState (read with acquire)
    u32 unk00c = 0;
    s32 grassCutOff = 0;                         // +0x010: the frames since the last cut; ENABLE_GRASS_CUT when 0
    u32 reserved014 = 0;
    FoliageCutReceiver* pCutReceiver = nullptr;  // +0x018
    FoliageMessagePool<FoliageGrassCutQuery> grassCutQueries;   // +0x020
    StorageBlockList grassCut;                   // +0x058: SsboGrassCut (FoliageGrassCutMember)
    FoliageGatherList gather;                    // +0x080: SsboGather
    FoliageGatherList gridGather;                // +0x1a8: the grid leaf meshes' FoliageSsboGather
    FoliageGatherList drawGather;                // +0x2d0: the gather draws' list
    FoliageTaskList tasks[2];                    // +0x3f8: the dynamic units' (LowTree, Ornament)
    u8 reserved528[0x580 - 0x528] = {};
    u32 unk580 = 0;                              // +0x580: the Ornament lie states have 64 more for each
    u8 reserved584[0x598 - 0x584] = {};
    FoliageUnitRecord units[2][2];               // +0x598: [set][kind]
    FoliageCounterList drawListLowTree;          // +0x6b8: SsboUnitPlacement_DrawList of LowTree
    FoliageCounterList drawListOrnament;         // +0x6f8: of Ornament
    StorageBlockList lieStateOrnament;           // +0x738: SsboLieState of the Ornament leaf mesh
    StorageBlockList lieStateLowTree;            // +0x760: of the LowTree leaf mesh
    StorageBlockList transStateShootLeafOrnament;        // +0x788: SsboImpostorTransState_ShootLeaf
    StorageBlockList transStateShootLeafLowTree;         // +0x7b0
    StorageBlockList transStateShootBranchLowTree;       // +0x7d8: SsboImpostorTransState_ShootBranch
    StorageBlockList transStateShootLeafOrnamentShadow;  // +0x800: the depth shadow's
    StorageBlockList transStateShootLeafLowTreeShadow;   // +0x828
    StorageBlockList transStateShootBranchLowTreeShadow; // +0x850
    FoliageGridRecord grids[6];                  // +0x878: placement types 4..9

    // The frame's start: the dynamic units' blocks written, the counters and what the GPU cut and gathered taken, the
    // next cut posted
    void BeginFrame(const FoliageSystem& system, sead::Random& random);
    // The scene's load: the placement files read into the unit and grid records' blocks, the lie and impostor state
    // lists made and filled; then the scene is ready
    GUEST_REPLACE(cull_scene_blocks_init) void Load(FoliageSceneLoadArg& arg);

    const FoliageUnitRecord& GetDynamicUnits(u32 kind) const { return units[0][kind]; }
    const FoliageUnitRecord& GetFileUnits(u32 kind) const { return units[1][kind]; }
    // The kind has units when its dynamic or its file record is filled and not empty
    bool HasUnits(u32 kind) const { return GetDynamicUnits(kind).HasUnits() || GetFileUnits(kind).HasUnits(); }
};
static_assert(NN_OFFSETOF(FoliageScene, state) == 0x08);
static_assert(NN_OFFSETOF(FoliageScene, grassCutOff) == 0x10);
static_assert(NN_OFFSETOF(FoliageScene, grassCut) == 0x58);
static_assert(NN_OFFSETOF(FoliageScene, gather) == 0x80);
static_assert(NN_OFFSETOF(FoliageScene, gridGather) == 0x1a8);
static_assert(NN_OFFSETOF(FoliageScene, drawGather) == 0x2d0);
static_assert(NN_OFFSETOF(FoliageScene, units) == 0x598);
static_assert(NN_OFFSETOF(FoliageScene, drawListLowTree) == 0x6b8);
static_assert(NN_OFFSETOF(FoliageScene, drawListOrnament) == 0x6f8);
static_assert(NN_OFFSETOF(FoliageScene, lieStateOrnament) == 0x738);
static_assert(NN_OFFSETOF(FoliageScene, lieStateLowTree) == 0x760);
static_assert(NN_OFFSETOF(FoliageScene, transStateShootLeafOrnament) == 0x788);
static_assert(NN_OFFSETOF(FoliageScene, transStateShootBranchLowTreeShadow) == 0x850);
static_assert(NN_OFFSETOF(FoliageScene, grids) == 0x878);
static_assert(sizeof(FoliageScene) == 0xf98);

// A mesh placement's results, whose counts the CPU reads back
struct FoliageMeshPlacement {
    static constexpr u32 ArgumentCount = 3;
    static constexpr u32 Kind_ThreeArguments = 1;   // the three indirect arguments' counts too

    u32 kind = 0;                           // +0x00
    u32 unk04 = 0;
    agl::ShaderStorageBlock block;          // +0x08
    u32 unk98 = 0;                          // +0x98: the counts read back: member 0's last word,
    u32 unk9c = 0;                          // +0x9c: its first,
    u32 argumentCounts[ArgumentCount] = {}; // +0xa0: the last word of each of member 1's arguments
    s32 recordCount = 0;                    // +0xac: the records the block holds (by the index)

    // The frame's start: takes the counts of the other copy and clears them
    GUEST_REPLACE(report_reader_b) void ReadBack();
    // The block for the kind's records (index: 0 Ornament's leaves, 1 LowTree's, 2 LowTree's branches), both copies'
    // counts cleared
    GUEST_REPLACE(cull_gpu_results_create) void Create(u32 kindValue, u32 index, sead::Heap* pHeap);
};
static_assert(NN_OFFSETOF(FoliageMeshPlacement, block) == 0x08);
static_assert(NN_OFFSETOF(FoliageMeshPlacement, unk98) == 0x98);
static_assert(NN_OFFSETOF(FoliageMeshPlacement, argumentCounts) == 0xa0);
static_assert(sizeof(FoliageMeshPlacement) == 0xb0);

// The mesh placement results of one depth pass (0x210 bytes; the main pass, then the depth shadow's)
struct FoliageMeshPlacementSet {
    FoliageMeshPlacement shootLeafOrnament;      // +0x000: SsboMeshPlacement_ShootLeaf (Ornament)
    FoliageMeshPlacement shootLeafLowTree;       // +0x0b0: SsboMeshPlacement_ShootLeaf (LowTree)
    FoliageMeshPlacement shootBranchLowTree;     // +0x160: SsboMeshPlacement_ShootBranch
};
static_assert(sizeof(FoliageMeshPlacementSet) == 0x210);

// A list of mesh placements with the two counts the CPU reads back (0x38 bytes)
struct FoliageCountedList {
    u8 reserved00[8] = {};
    StorageBlockList list;                       // +0x08
    u32 count = 0;                               // +0x30: member 1, the elements the GPU listed
    u32 drawn = 0;                               // +0x34: member 0's first word

    // The frame's start: swaps the list's buffer, takes the counts the GPU wrote and clears them
    GUEST_REPLACE(cull_gpu_list_reset_one) void Reset();
};
static_assert(NN_OFFSETOF(FoliageCountedList, list) == 0x08);
static_assert(NN_OFFSETOF(FoliageCountedList, count) == 0x30);
static_assert(sizeof(FoliageCountedList) == 0x38);

// The mesh culling object: the mesh placements and their temporary lists
struct FoliageMeshObjects {
    FoliageCountedList flower;                   // +0x000: FoliageSsboFlower (its drawn count is not read)
    StorageBlockList leaf;                       // +0x038: SsboMeshPlacement_Leaf
    u32 leafCount = 0;                           // +0x060
    u32 leafDrawn = 0;                           // +0x064
    u32 leafMax = 0;                             // +0x068: into the list's member 10
    u32 reserved06c = 0;
    StorageBlockList meshTempUndergrowth4;       // +0x070: SsboMeshTemp of the leaf groups
    StorageBlockList meshTempUndergrowth8;       // +0x098
    StorageBlockList meshTempOrnament;           // +0x0c0 (not bound)
    StorageBlockList meshTempLowTree;            // +0x0e8
    StorageBlockList blade;                      // +0x110: SsboMeshPlacement_Blade
    u32 bladeCount = 0;                          // +0x138
    u32 bladeDrawn = 0;                          // +0x13c
    u32 bladeMax = 0;                            // +0x140: into the list's member 6
    u32 reserved144 = 0;
    StorageBlockList stalk;                      // +0x148: SsboMeshPlacement_Stalk
    u32 stalkCount = 0;                          // +0x170
    u32 stalkDrawn = 0;                          // +0x174
    u32 stalkMax = 0;                            // +0x178: into the list's member 6
    u32 reserved17c = 0;
    // +0x180: SsboMeshPlacement1, the gather draws' indirect arguments (count: the triangles a gather draw adds)
    FoliageCountedList meshPlacement1;
    FoliageCountedList meshPlacement4;           // +0x1b8: SsboMeshPlacement4 (count: a turf draw's)
    FoliageMeshPlacementSet placements[2];       // +0x1f0: the main pass's, the depth shadow's
    StorageBlockList turfTemp;                   // +0x610: SsboMeshTemp of the turf

    // The frame's start: swaps every list's buffer, takes the counts the GPU wrote and clears them
    GUEST_REPLACE(cull_gpu_lists_reset) void ResetLists();
};
static_assert(NN_OFFSETOF(FoliageMeshObjects, flower) == 0x00);
static_assert(NN_OFFSETOF(FoliageMeshObjects, leaf) == 0x38);
static_assert(NN_OFFSETOF(FoliageMeshObjects, meshTempUndergrowth4) == 0x70);
static_assert(NN_OFFSETOF(FoliageMeshObjects, meshTempLowTree) == 0xe8);
static_assert(NN_OFFSETOF(FoliageMeshObjects, blade) == 0x110);
static_assert(NN_OFFSETOF(FoliageMeshObjects, stalk) == 0x148);
static_assert(NN_OFFSETOF(FoliageMeshObjects, meshPlacement1) == 0x180);
static_assert(NN_OFFSETOF(FoliageMeshObjects, leafMax) == 0x68);
static_assert(NN_OFFSETOF(FoliageMeshObjects, bladeMax) == 0x140);
static_assert(NN_OFFSETOF(FoliageMeshObjects, stalkMax) == 0x178);
static_assert(NN_OFFSETOF(FoliageMeshObjects, meshPlacement4) == 0x1b8);
static_assert(NN_OFFSETOF(FoliageMeshObjects, placements) == 0x1f0);
static_assert(NN_OFFSETOF(FoliageMeshObjects, turfTemp) == 0x610);

// A culling view (0x498 bytes): its camera, the planes the culling tests, the light test's view, and its UboCtx copies
struct FoliageCullView {
    u32 index = 0;                               // +0x000: the context objects' update argument
    s32 cullViewId = -1;                         // +0x004: the cull's view (below 0: none)
    u8 reserved008[0x10 - 0x8] = {};
    nn::util::Float3 eye{};                      // +0x010
    nn::util::Float3 unk01c{};                   // +0x01c: UboCtx member 2
    nn::util::Float3 direction{};                // +0x028
    f32 unk034 = 0.0f;                           // +0x034
    f32 fovyScale = 0.0f;                        // +0x038: the bands' view scale
    u8 reserved03c[0x48 - 0x3c] = {};
    nn::util::Float4 lightPlanes[4]{};           // +0x048: the light test's planes, in view space
    u8 reserved088[0x148 - 0x88] = {};
    nn::util::MatrixColumnMajor4x3f viewMatrix{};   // +0x148: world to view (the light test's)
    u8 reserved188[0x208 - 0x188] = {};
    f32 nearDistance = 0.0f;                     // +0x208
    f32 farDistance = 0.0f;                      // +0x20c
    u8 reserved210[0x230 - 0x210] = {};
    nn::util::Float4 planes[6]{};                // +0x230: UboCtx member 9
    u8 reserved290[0x2bc - 0x290] = {};
    nn::util::Float4 cascadePlanes[18]{};        // +0x2bc: UboCtx member 10
    nn::util::Float3 sunDirection{};             // +0x3dc
    u8 reserved3e8 = 0;
    u8 projShadowCulling = 0;                    // +0x3e9: ORed into UPDATE_PROJ_SHADOW_CULLING
    u8 reserved3ea[2] = {};
    nn::util::Float4 unk3ec[6]{};                // +0x3ec: the global parameters' +0x1a0.. (with unk44c)
    nn::util::Float3 unk44c{};                   // +0x44c
    nn::util::Float3 unk458{};                   // +0x458
    f32 unk464 = 0.0f;                           // +0x464
    f32 unk468 = 0.0f;                           // +0x468
    u32 reserved46c = 0;
    const nn::util::MatrixRowMajor4x3f* pViewMatrix = nullptr;         // +0x470
    const nn::util::MatrixRowMajor4x4f* pProjectionMatrix = nullptr;   // +0x478
    s32 ctxBlockCount = 0;                       // +0x480
    u32 reserved484 = 0;
    agl::UniformBlock* pCtxBlocks = nullptr;     // +0x488: UboCtx, one per cascade slot
    u8 reserved490[0x498 - 0x490] = {};
};
static_assert(NN_OFFSETOF(FoliageCullView, eye) == 0x10);
static_assert(NN_OFFSETOF(FoliageCullView, direction) == 0x28);
static_assert(NN_OFFSETOF(FoliageCullView, fovyScale) == 0x38);
static_assert(NN_OFFSETOF(FoliageCullView, lightPlanes) == 0x48);
static_assert(NN_OFFSETOF(FoliageCullView, viewMatrix) == 0x148);
static_assert(NN_OFFSETOF(FoliageCullView, nearDistance) == 0x208);
static_assert(NN_OFFSETOF(FoliageCullView, planes) == 0x230);
static_assert(NN_OFFSETOF(FoliageCullView, cascadePlanes) == 0x2bc);
static_assert(NN_OFFSETOF(FoliageCullView, sunDirection) == 0x3dc);
static_assert(NN_OFFSETOF(FoliageCullView, projShadowCulling) == 0x3e9);
static_assert(NN_OFFSETOF(FoliageCullView, unk3ec) == 0x3ec);
static_assert(NN_OFFSETOF(FoliageCullView, unk44c) == 0x44c);
static_assert(NN_OFFSETOF(FoliageCullView, unk468) == 0x468);
static_assert(NN_OFFSETOF(FoliageCullView, pViewMatrix) == 0x470);
static_assert(NN_OFFSETOF(FoliageCullView, ctxBlockCount) == 0x480);
static_assert(NN_OFFSETOF(FoliageCullView, pCtxBlocks) == 0x488);
static_assert(sizeof(FoliageCullView) == 0x498);

extern const agl::utl::ParameterTypeId FoliageLodSettingTypeId;

// The LOD distances of a stage (game::foliage::ResLodSetting, a parameter object)
struct FoliageLodSetting : agl::utl::InheritedParameterObj<FoliageLodSetting> {
    FoliageLodSetting() {
        distLowTree = 135.0f;
        distLowTreeShadow = 40.0f;
        distLowTreeShootLeaf = 30.0f;
        distOrnament = 35.0f;
        distUndergrowth0 = 40.0f;
        distUndergrowth1 = 60.0f;
        rangeLowTree01 = 10.0f;
        rangeLowTree12 = 45.0f;
        turf1PolyLen = 0.3f;
    }

    u8 reserved28[0x38 - 0x28] = {};
    f32 distLowTree = 0.0f;                      // +0x38: Dist_LowTree
    f32 distLowTreeShadow = 0.0f;                // +0x3c: Dist_LowTreeShadow
    f32 distLowTreeShootLeaf = 0.0f;             // +0x40: Dist_LowTreeShootLeaf
    f32 distOrnament = 0.0f;                     // +0x44: Dist_Ornament
    f32 distUndergrowth0 = 0.0f;                 // +0x48: Dist_Undergrowth0
    f32 distUndergrowth1 = 0.0f;                 // +0x4c: Dist_Undergrowth1
    f32 rangeLowTree01 = 0.0f;                   // +0x50: Range_LowTree01
    f32 rangeLowTree12 = 0.0f;                   // +0x54: Range_LowTree12
    f32 turf1PolyLen = 0.0f;                     // +0x58: Turf_1PolyLen
    u8 ownDistUndergrowth0 = 0;                  // +0x5c
    u8 ownDistUndergrowth1 = 0;                  // +0x5d
    u8 ownDistOrnament = 0;                      // +0x5e
    u8 ownDistLowTreeShootLeaf = 0;              // +0x5f
    u8 ownDistLowTreeShadow = 0;                 // +0x60
    u8 ownDistLowTree = 0;                       // +0x61
    u8 ownRangeLowTree01 = 0;                    // +0x62
    u8 ownRangeLowTree12 = 0;                    // +0x63
    u8 ownTurf1PolyLen = 0;                      // +0x64
    u8 reserved65[3] = {};
};
static_assert(NN_OFFSETOF(FoliageLodSetting, distLowTree) == 0x38);
static_assert(NN_OFFSETOF(FoliageLodSetting, turf1PolyLen) == 0x58);
static_assert(NN_OFFSETOF(FoliageLodSetting, ownDistUndergrowth0) == 0x5c);
static_assert(NN_OFFSETOF(FoliageLodSetting, ownTurf1PolyLen) == 0x64);
static_assert(sizeof(FoliageLodSetting) == 0x68);
/// FoliageLodSetting's inherited values with their own bytes (in the order of its field visitor, the own bytes' order; a
/// comment: the engine's getter of the value)
constexpr agl::utl::InheritTable<&FoliageLodSettingTypeId,
                                 agl::utl::Inherit<&FoliageLodSetting::distUndergrowth0,
                                                   &FoliageLodSetting::ownDistUndergrowth0>,
                                 agl::utl::Inherit<&FoliageLodSetting::distUndergrowth1,
                                                   &FoliageLodSetting::ownDistUndergrowth1>,
                                 agl::utl::Inherit<&FoliageLodSetting::distOrnament,
                                                   &FoliageLodSetting::ownDistOrnament>,
                                 agl::utl::Inherit<&FoliageLodSetting::distLowTreeShootLeaf,
                                                   &FoliageLodSetting::ownDistLowTreeShootLeaf>,
                                 agl::utl::Inherit<&FoliageLodSetting::distLowTreeShadow,
                                                   &FoliageLodSetting::ownDistLowTreeShadow>,
                                 agl::utl::Inherit<&FoliageLodSetting::distLowTree, &FoliageLodSetting::ownDistLowTree>,
                                 agl::utl::Inherit<&FoliageLodSetting::rangeLowTree01,
                                                   &FoliageLodSetting::ownRangeLowTree01>,
                                 agl::utl::Inherit<&FoliageLodSetting::rangeLowTree12,
                                                   &FoliageLodSetting::ownRangeLowTree12>,
                                 agl::utl::Inherit<&FoliageLodSetting::turf1PolyLen,
                                                   &FoliageLodSetting::ownTurf1PolyLen>>
InheritedValues(const FoliageLodSetting*) { return {}; }

// The stage's foliage parameters (game::foliage::ResSceneParam, a parameter object; its type object is the game's
// static engine::pFoliageStageType). It is not the stage's GameBancParam (that one has pBakeName at +0x90).
struct FoliageStageParam : agl::utl::InheritedParameterObj<FoliageStageParam> {
    /// The flags' getters: the flag's byte in the object of the `$parent` chain that holds it
    GUEST_REPLACE(foliage_stage_grid0_flag) const u8* GetIsEnableUndergrowth4() const;
    GUEST_REPLACE(foliage_stage_grid1_flag) const u8* GetIsEnableUndergrowth8() const;
    GUEST_REPLACE(foliage_stage_grid2_flag) const u8* GetIsEnableMoss() const;
    GUEST_REPLACE(foliage_stage_grid3_flag) const u8* GetIsEnableTurf() const;
    GUEST_REPLACE(foliage_stage_grid4_flag) const u8* GetIsEnableStone() const;
    GUEST_REPLACE(foliage_stage_grid5_flag) const u8* GetIsEnableForest() const;
    /// The flag foliage_scene_setup keeps as the foliage system's flag bit 8 (F+0x30), between grid types 2 and 3
    GUEST_REPLACE(foliage_stage_flag8b) const u8* GetIsEnableFrost() const;
    /// The object's `$parent` as this class (null: none, or not one); the game passes the object's hasParent field
    GUEST_REPLACE(foliage_stage_param_parent) static const FoliageStageParam* GetParentOf(const u64* pHasParent);

    u8 reserved28[0x10] = {};
    const void* pDropParam = nullptr;             // +0x38: DropParam
    const FoliageLodSetting* pLodSetting = nullptr;          // +0x40: LodSetting
    const FoliageLodSetting* pLodSettingHandheld = nullptr;  // +0x48: LodSetting_hh
    f32 frostEmissionRate = 0.0f;                // +0x50: FrostEmissionRate
    f32 gridSize = 0.0f;                         // +0x54: GridSize
    f32 impostorTransRate = 0.0f;                // +0x58: ImpostorTransRate
    f32 impostorTransRateNoShdw = 0.0f;          // +0x5c: ImpostorTransRateNoShdw
    f32 leafShadowMargin = 0.0f;                 // +0x60: LeafShadowMargin
    f32 leafShadowMarginEx = 0.0f;               // +0x64: LeafShadowMarginEx
    f32 turfDensity = 0.0f;                      // +0x68: TurfDensity
    f32 turfFarPow = 0.0f;                       // +0x6c: TurfFarPow
    s32 turfMinBlades = 0;                       // +0x70: TurfMinBlades
    f32 turfRoughness = 0.0f;                    // +0x74: TurfRoughness
    f32 turfShadowAlpha = 0.0f;                  // +0x78: TurfShadowAlpha
    f32 turfStart = 0.0f;                        // +0x7c: TurfStart
    f32 undergrowth8DistCoef = 0.0f;             // +0x80: Undergrowth8DistCoef
    u8 disableBlade = 0;                         // +0x84: DisableBlade: no blades are drawn
    u8 disableLieError = 0;                      // +0x85: DisableLieError
    u8 disableTurfShdw = 0;                      // +0x86: DisableTurfShdw
    u8 disableVfocImpostor = 0;                  // +0x87: DisableVfocImpostor
    u8 fixedProjShdwCull = 0;                    // +0x88: FixedProjShdwCull
    // +0x89: HandheldAggressive: no stones are drawn, at the handheld settings
    u8 handheldAggressive = 0;
    // +0x8a: IsEnableForest (the grid types' enables: foliage_scene_setup, FoliageScene::Load)
    u8 isEnableForest = 0;
    u8 isEnableFrost = 0;                        // +0x8b: IsEnableFrost
    u8 isEnableMoss = 0;                         // +0x8c: IsEnableMoss
    u8 isEnableStone = 0;                        // +0x8d: IsEnableStone
    u8 isEnableTurf = 0;                         // +0x8e: IsEnableTurf
    u8 isEnableUndergrowth4 = 0;                 // +0x8f: IsEnableUndergrowth4
    u8 isEnableUndergrowth8 = 0;                 // +0x90: IsEnableUndergrowth8
    u8 isExistLakeHylia = 0;                     // +0x91: IsExistLakeHylia
    u8 mossBoost = 0;                            // +0x92: MossBoost
    u8 stoneBoost = 0;                           // +0x93: StoneBoost
    u8 ownIsEnableUndergrowth4 = 0;                         // +0x94
    u8 ownIsEnableUndergrowth8 = 0;                         // +0x95
    u8 ownIsEnableMoss = 0;                         // +0x96
    u8 ownIsEnableTurf = 0;                         // +0x97
    u8 ownIsEnableStone = 0;                         // +0x98
    u8 ownIsEnableForest = 0;                         // +0x99
    u8 ownIsEnableFrost = 0;                            // +0x9a
    u8 ownDropParam = 0;                         // +0x9b
    u8 ownTurfDensity = 0;                       // +0x9c
    u8 ownTurfMinBlades = 0;                     // +0x9d
    u8 ownTurfRoughness = 0;                     // +0x9e
    u8 ownTurfShadowAlpha = 0;                   // +0x9f
    u8 ownFrostEmissionRate = 0;                 // +0xa0
    u8 ownImpostorTransRate = 0;                 // +0xa1
    u8 ownImpostorTransRateNoShdw = 0;           // +0xa2
    u8 ownGridSize = 0;                          // +0xa3
    u8 ownFixedProjShdwCull = 0;                 // +0xa4
    u8 ownDisableTurfShdw = 0;                   // +0xa5
    u8 ownDisableLieError = 0;                   // +0xa6
    u8 ownIsExistLakeHylia = 0;                  // +0xa7
    u8 ownDisableBlade = 0;                      // +0xa8
    u8 ownHandheldAggressive = 0;                      // +0xa9
    u8 ownDisableVfocImpostor = 0;               // +0xaa
    u8 ownMossBoost = 0;                         // +0xab
    u8 ownStoneBoost = 0;                        // +0xac
    u8 ownUndergrowth8DistCoef = 0;              // +0xad
    u8 ownLeafShadowMargin = 0;                  // +0xae
    u8 ownLeafShadowMarginEx = 0;                // +0xaf
    u8 ownTurfStart = 0;                         // +0xb0
    u8 ownTurfFarPow = 0;                        // +0xb1
    u8 ownLodSetting = 0;                        // +0xb2
    u8 ownLodSettingHandheld = 0;                // +0xb3
};
static_assert(NN_OFFSETOF(FoliageStageParam, pLodSetting) == 0x40);
static_assert(NN_OFFSETOF(FoliageStageParam, frostEmissionRate) == 0x50);
static_assert(NN_OFFSETOF(FoliageStageParam, turfMinBlades) == 0x70);
static_assert(NN_OFFSETOF(FoliageStageParam, undergrowth8DistCoef) == 0x80);
static_assert(NN_OFFSETOF(FoliageStageParam, disableVfocImpostor) == 0x87);
static_assert(NN_OFFSETOF(FoliageStageParam, isEnableForest) == 0x8a);
static_assert(NN_OFFSETOF(FoliageStageParam, isEnableUndergrowth8) == 0x90);
static_assert(NN_OFFSETOF(FoliageStageParam, mossBoost) == 0x92);
static_assert(NN_OFFSETOF(FoliageStageParam, ownIsEnableUndergrowth4) == 0x94);
static_assert(NN_OFFSETOF(FoliageStageParam, ownIsEnableFrost) == 0x9a);
static_assert(NN_OFFSETOF(FoliageStageParam, ownTurfDensity) == 0x9c);
static_assert(NN_OFFSETOF(FoliageStageParam, ownDisableVfocImpostor) == 0xaa);
static_assert(NN_OFFSETOF(FoliageStageParam, ownLodSettingHandheld) == 0xb3);
/// FoliageStageParam's inherited values with their own bytes (in the order of its field visitor, the own bytes' order; a
/// comment: the engine's getter of the value)
constexpr agl::utl::InheritTable<&FoliageStageParamTypeId,
                                 agl::utl::Inherit<&FoliageStageParam::isEnableUndergrowth4,
                                                   &FoliageStageParam::ownIsEnableUndergrowth4>,
                                 agl::utl::Inherit<&FoliageStageParam::isEnableUndergrowth8,
                                                   &FoliageStageParam::ownIsEnableUndergrowth8>,
                                 agl::utl::Inherit<&FoliageStageParam::isEnableMoss,
                                                   &FoliageStageParam::ownIsEnableMoss>,
                                 agl::utl::Inherit<&FoliageStageParam::isEnableTurf,
                                                   &FoliageStageParam::ownIsEnableTurf>,
                                 agl::utl::Inherit<&FoliageStageParam::isEnableStone,
                                                   &FoliageStageParam::ownIsEnableStone>,
                                 agl::utl::Inherit<&FoliageStageParam::isEnableForest,
                                                   &FoliageStageParam::ownIsEnableForest>,
                                 agl::utl::Inherit<&FoliageStageParam::isEnableFrost,
                                                   &FoliageStageParam::ownIsEnableFrost>,
                                 agl::utl::Inherit<&FoliageStageParam::turfDensity, &FoliageStageParam::ownTurfDensity>,
                                 agl::utl::Inherit<&FoliageStageParam::turfMinBlades,
                                                   &FoliageStageParam::ownTurfMinBlades>,
                                 agl::utl::Inherit<&FoliageStageParam::turfRoughness,
                                                   &FoliageStageParam::ownTurfRoughness>,
                                 agl::utl::Inherit<&FoliageStageParam::turfShadowAlpha,
                                                   &FoliageStageParam::ownTurfShadowAlpha>,
                                 agl::utl::Inherit<&FoliageStageParam::frostEmissionRate,
                                                   &FoliageStageParam::ownFrostEmissionRate>,
                                 agl::utl::Inherit<&FoliageStageParam::impostorTransRate,
                                                   &FoliageStageParam::ownImpostorTransRate>,
                                 agl::utl::Inherit<&FoliageStageParam::impostorTransRateNoShdw,
                                                   &FoliageStageParam::ownImpostorTransRateNoShdw>,
                                 agl::utl::Inherit<&FoliageStageParam::gridSize, &FoliageStageParam::ownGridSize>,
                                 agl::utl::Inherit<&FoliageStageParam::disableBlade,
                                                   &FoliageStageParam::ownDisableBlade>,
                                 agl::utl::Inherit<&FoliageStageParam::handheldAggressive,
                                                   &FoliageStageParam::ownHandheldAggressive>,
                                 agl::utl::Inherit<&FoliageStageParam::disableVfocImpostor,
                                                   &FoliageStageParam::ownDisableVfocImpostor>,
                                 agl::utl::Inherit<&FoliageStageParam::mossBoost, &FoliageStageParam::ownMossBoost>,
                                 agl::utl::Inherit<&FoliageStageParam::stoneBoost, &FoliageStageParam::ownStoneBoost>,
                                 agl::utl::Inherit<&FoliageStageParam::undergrowth8DistCoef,
                                                   &FoliageStageParam::ownUndergrowth8DistCoef>,
                                 agl::utl::Inherit<&FoliageStageParam::leafShadowMargin,
                                                   &FoliageStageParam::ownLeafShadowMargin>,
                                 agl::utl::Inherit<&FoliageStageParam::leafShadowMarginEx,
                                                   &FoliageStageParam::ownLeafShadowMarginEx>,
                                 agl::utl::Inherit<&FoliageStageParam::turfStart, &FoliageStageParam::ownTurfStart>,
                                 agl::utl::Inherit<&FoliageStageParam::turfFarPow, &FoliageStageParam::ownTurfFarPow>,
                                 agl::utl::Inherit<&FoliageStageParam::pLodSetting, &FoliageStageParam::ownLodSetting>,
                                 agl::utl::Inherit<&FoliageStageParam::pLodSettingHandheld,
                                                   &FoliageStageParam::ownLodSettingHandheld>>
InheritedValues(const FoliageStageParam*) { return {}; }

// The stage object the culling context holds while a stage is loaded: the engine's referenced parameter resource
// (laid out as GameBancParamResource, released the same way), whose object is the stage's foliage parameters
struct FoliageStage {
    u8 reserved000[0x150] = {};
    const FoliageStageParam* pParam = nullptr;   // +0x150
    u8 reserved158[0x164 - 0x158] = {};
    u32 refCount = 0;                            // +0x164

    GameBancParamResource* AsParamResource() { return reinterpret_cast<GameBancParamResource*>(this); }
};
static_assert(NN_OFFSETOF(FoliageStage, pParam) == 0x150);
static_assert(NN_OFFSETOF(FoliageStage, refCount) == 0x164);

// What a submit of a gather query gave.
enum class FoliageGatherSubmit : u32 {
    Queued = 0,
    NoContext = 1,   // no culling context yet
    Full = 2,
    Waiting = 3,     // it is queued already
    Done = 4,        // its results are not taken yet
};

// A gather query: the unified draw list's shader writes the units it finds into the query's blocks
struct FoliageGatherQuery {
    static constexpr s32 MaxResults = 0x400;
    static constexpr u32 State_Free = 0;
    static constexpr u32 State_Queued = 1;
    static constexpr u32 State_Done = 2;

    u8 reserved00[0x8] = {};
    u32 state = State_Free;                      // +0x08
    u8 reserved0c[0x18 - 0xc] = {};
    u32 unk18 = 0;                               // +0x18
    u32 bufferCount = 0;                         // +0x1c
    u32 currentIndex = 0;                        // +0x20
    u32 reserved24 = 0;
    u32 blockCount = 0;                          // +0x28
    u32 reserved2c = 0;
    agl::ShaderStorageBlock* pBlocks = nullptr;  // +0x30
    s32 resultCount = 0;                         // +0x38

    agl::ShaderStorageBlock& GetCurrentBlock() const {
        return pBlocks[currentIndex < blockCount ? currentIndex : 0u];
    }
    // Queues the query for the next draw list
    FoliageGatherSubmit Submit();
    // Takes the number of results the GPU wrote
    void ReadBack();
    // Makes a done query free again and its blocks empty
    void Reset();
};
static_assert(NN_OFFSETOF(FoliageGatherQuery, state) == 0x08);
static_assert(NN_OFFSETOF(FoliageGatherQuery, unk18) == 0x18);
static_assert(NN_OFFSETOF(FoliageGatherQuery, currentIndex) == 0x20);
static_assert(NN_OFFSETOF(FoliageGatherQuery, blockCount) == 0x28);
static_assert(NN_OFFSETOF(FoliageGatherQuery, pBlocks) == 0x30);
static_assert(NN_OFFSETOF(FoliageGatherQuery, resultCount) == 0x38);

// The queries waiting for the cull
struct FoliageGatherQueryQueue : PointerRing<FoliageGatherQuery> {
    // The oldest query, or null
    FoliageGatherQuery* Pop();
    // False when the ring is full or the query null
    bool PushBack(FoliageGatherQuery* pQuery);
};
static_assert(sizeof(FoliageGatherQueryQueue) == 0x28);

// A projection shadow's texture (0x5d8 bytes)
struct ProjectionShadowTexture {
    u8 reserved000[0x1c0] = {};
    agl::TextureSampler sampler;                 // +0x1c0
    u8 reserved2b8[0x5d8 - 0x2b8] = {};
};
static_assert(NN_OFFSETOF(ProjectionShadowTexture, sampler) == 0x1c0);
static_assert(sizeof(ProjectionShadowTexture) == 0x5d8);

// The occlusion depth's owner: its DepthBufferEx (whose current slot's occlusion data the culling reads)
struct OcclusionDepthOwner {
    u8 reserved000[0x1c0] = {};
    agl::DepthBufferEx depthBuffer;              // +0x1c0
};
static_assert(NN_OFFSETOF(OcclusionDepthOwner, depthBuffer) == 0x1c0);

struct OcclusionDepthHolder {
    u8 reserved00[0x10] = {};
    OcclusionDepthOwner* pOwner = nullptr;       // +0x10
};
static_assert(NN_OFFSETOF(OcclusionDepthHolder, pOwner) == 0x10);

// The scene's depth resources: the projection shadows' textures and the occlusion depth
struct SceneDepthResources {
    u8 reserved0000[0x19b8] = {};
    u32 projectionShadowCount = 0;               // +0x19b8
    u32 reserved19bc = 0;
    const ProjectionShadowTexture* pProjectionShadows = nullptr;   // +0x19c0
    u8 reserved19c8[0x1b70 - 0x19c8] = {};
    const OcclusionDepthHolder* pOcclusionDepth = nullptr;         // +0x1b70

    const agl::ShaderStorageBlock& GetOcclusionDepthData() const {
        const agl::DepthBufferEx& depthBuffer = pOcclusionDepth->pOwner->depthBuffer;
        return depthBuffer.occlusionData[depthBuffer.currentSlot];
    }
    const agl::TextureSampler& GetProjectionShadowTexture0() const { return pProjectionShadows[0].sampler; }
    // The second shadow's, the first's when there is one
    const agl::TextureSampler& GetProjectionShadowTexture1() const {
        return pProjectionShadows[projectionShadowCount > 1 ? 1 : 0].sampler;
    }
};
static_assert(NN_OFFSETOF(SceneDepthResources, projectionShadowCount) == 0x19b8);
static_assert(NN_OFFSETOF(SceneDepthResources, pProjectionShadows) == 0x19c0);
static_assert(NN_OFFSETOF(SceneDepthResources, pOcclusionDepth) == 0x1b70);

// The engine's singletons the foliage passes read (the engine's globals; declared, defined by the integration)
__attribute__((weak)) extern FoliageSystem* const s_pFoliageSystem;

// The binds by the program's block name (cull_ubo_bind_named: the program's slot `slotHint` first; cull_header_bind_named
// with its debug label; cull_list_bind_named: the list's current block): gsys_FoliageBind.cpp
void BindUniformBlockByName(agl::DrawHolder& holder, const agl::ShaderProgram& program, const char* pName, s32 slotHint,
                            const agl::UniformBlock& block, s32 element);
void BindStorageBlockByName(agl::DrawHolder& holder, const agl::ShaderProgram& program, const char* pName,
                            const agl::ShaderStorageBlock& block, const char* pLabel);
void BindStorageBlockListByName(agl::DrawHolder& holder, const agl::ShaderProgram& program, const char* pName,
                                const StorageBlockList& list, s32 element);

// ---- The UboCtx update (vegetation_ctx_update) ------------------------------------------------------------------

static_assert(NN_OFFSETOF(FoliageCtxArg, unitDrawDistance) == 0x2c);
static_assert(NN_OFFSETOF(FoliageCtxArg, flags31) == 0x31);

// An object of the culling context's list: a FoliageDrawer (the update for a view does nothing in any of the classes).
struct GUEST_CLASS(vt_foliage_drawer) FoliageCtxObject {
    const void* pVtable = nullptr;               // +0x00
    u32 reserved08 = 0;
    u32 flags = 0;                               // +0x0c: both bits 0 and 1: in use

    /// Whether its dispatch (+0x60) is the drawers' empty one, which every drawer class keeps
    GUEST_VIRTUAL_IS(0x60, vegetation_drawer_dispatch_none) bool HasNoDispatch() const;
};
static_assert(NN_OFFSETOF(FoliageCtxObject, flags) == 0x0c);

// A point light of the context's lists (the node 0x18 bytes into it)
struct FoliagePointLight {
    nn::util::Float3 position{};                 // +0x00
    f32 radius = 0.0f;                           // +0x0c
    f32 distanceSq = 0.0f;                       // +0x10: to the view's eye, written by the update
    u8 flag0 = 0;                                // +0x14
    u8 flag1 = 0;                                // +0x15
    u8 flag2 = 0;                                // +0x16
    u8 reserved17 = 0;
    sead::ListNode node{};                       // +0x18
};
static_assert(NN_OFFSETOF(FoliagePointLight, distanceSq) == 0x10);
static_assert(NN_OFFSETOF(FoliagePointLight, flag0) == 0x14);
static_assert(NN_OFFSETOF(FoliagePointLight, node) == 0x18);

// A line light (the node 0x28 bytes into it)
struct FoliageLineLight {
    nn::util::Float3 start{};                    // +0x00
    nn::util::Float3 end{};                      // +0x0c
    f32 radius = 0.0f;                           // +0x18
    f32 distanceSq = 0.0f;                       // +0x1c: of the start to the view's eye, written by the update
    u8 negateLength = 0;                         // +0x20: bit 0
    u8 maskBit = 0;                              // +0x21: bit 0
    u8 reserved22[6] = {};
    sead::ListNode node{};                       // +0x28
};
static_assert(NN_OFFSETOF(FoliageLineLight, radius) == 0x18);
static_assert(NN_OFFSETOF(FoliageLineLight, negateLength) == 0x20);
static_assert(NN_OFFSETOF(FoliageLineLight, node) == 0x28);

// A light list (the head, the count) and the storage its lights lie in. The game's code puts the nodes at their fixed
// place in the lights and keeps no node offset at +0x14
struct FoliagePointLightList : sead::OffsetList<FoliagePointLight, NN_OFFSETOF(FoliagePointLight, node)> {
    u8 unk18[0x800 - 0x18] = {};
};
static_assert(NN_OFFSETOF(FoliagePointLightList, count) == 0x10);
static_assert(sizeof(FoliagePointLightList) == 0x800);

struct FoliageLineLightList : sead::OffsetList<FoliageLineLight, NN_OFFSETOF(FoliageLineLight, node)> {
    u8 unk18[0xb20 - 0x18] = {};
};
static_assert(NN_OFFSETOF(FoliageLineLightList, count) == 0x10);
static_assert(sizeof(FoliageLineLightList) == 0xb20);

// The point / line lights the global parameters carry
struct FoliagePointLightEntry {
    nn::util::Float3 position{};
    u32 flags = 0;                               // bits 0..2 the light's flags, 16.. its radius / 10 in 1 / 65535
};
static_assert(sizeof(FoliagePointLightEntry) == 0x10);

struct FoliageLineLightEntry {
    nn::util::Float3 start{};
    f32 radius = 0.0f;
    nn::util::Float3 end{};
    f32 length = 0.0f;                           // negative with the light's negate bit
};
static_assert(sizeof(FoliageLineLightEntry) == 0x20);

constexpr s32 FoliagePointLightMax = 8;
constexpr s32 FoliageLineLightMax = 12;

// The global parameters (cFoliageGlobalParam, 0x430 bytes: UboCtx member 8). Named for what the FoliageShader programs
// do with them (tools/dump/sharcb.py, tools/shaders/cbufreads); none of them reads +0x14's neighbours +0x28, +0x2c,
// +0x6c, +0xcc, +0x110..+0x12c, +0x140, +0x144, +0x160 and +0x190 (the Foliage.bfsha draws may)
struct FoliageGlobalParam {
    f32 turfEndScale = 0.0f;                     // +0x000
    f32 band1EndScale = 0.0f;                    // +0x004
    f32 gridSize = 0.0f;                         // +0x008
    f32 frostEmissionRate = 0.0f;                // +0x00c
    f32 envValue = 0.0f;                         // +0x010
    u32 unk014 = 0;                              // +0x014
    f32 stepFade = 0.0f;                         // +0x018: 1 - 0.866^step
    f32 stepFade2 = 0.0f;                        // +0x01c: 0.99^step
    f32 unk020 = 0.0f;                           // +0x020: the view's +0x34
    u32 reserved024 = 0;
    f32 unk028 = 0.0f;                           // +0x028
    f32 unk02c = 0.0f;                           // +0x02c
    nn::util::Float3 bendPoint{};                // +0x030: impostors and leaves bend away from it (up to 0.85 above)
    u32 reserved03c = 0;
    nn::util::Float3 bendSegment0Middle{};       // +0x040: the leaves bend away from the segments' middles
    u32 reserved04c = 0;
    nn::util::Float3 bendSegment1Middle{};       // +0x050
    u32 reserved05c = 0;
    nn::util::Float3 bendSegment0Start{};        // +0x060: turf bends away from these two segments
    f32 unk06c = 0.0f;                           // +0x06c
    nn::util::Float3 bendSegment1Start{};        // +0x070
    f32 unitDrawDistance = 0.0f;                 // +0x07c: units farther are not drawn (flag bit 1: 800)
    nn::util::Float3 bendSegment0End{};          // +0x080
    f32 undergrowthEndScale = 0.0f;              // +0x08c: Undergrowth cells past twice it are not drawn
    nn::util::Float3 bendSegment1End{};          // +0x090
    f32 mossDrawDistance = 0.0f;                 // +0x09c: Moss cells farther are not drawn (30 or 22)
    u32 reserved0a0 = 0;
    f32 turfDensity = 0.0f;                      // +0x0a4
    f32 turfLeanMin = 0.0f;                      // +0x0a8: the Turf file's words 2..7: a blade's lean
    f32 turfLeanMax = 0.0f;                      // +0x0ac
    f32 turfHeightMin = 0.0f;                    // +0x0b0: a blade's height, by a record byte
    f32 turfHeightMax = 0.0f;                    // +0x0b4
    f32 turfTallHeightMin = 0.0f;                // +0x0b8: added, by a record byte to the 10th power
    f32 turfTallHeightMax = 0.0f;                // +0x0bc
    f32 turfDensityInverse = 0.0f;               // +0x0c0: 200 / TurfDensity
    f32 turfMinBlades = 0.0f;                    // +0x0c4: (TurfMinBlades + 0.0001) / TurfDensity
    u32 turf1PolyLen = 0;                        // +0x0c8
    f32 unk0cc = 0.0f;                           // +0x0cc
    nn::util::Float3 direction{};                // +0x0d0
    u32 leafShadowMargin = 0;                    // +0x0dc
    u32 turfFarPow = 0;                          // +0x0e0
    u32 turfRoughness = 0;                       // +0x0e4
    nn::util::Float2 nearBand{};                 // +0x0e8
    nn::util::Float2 turfBand{};                 // +0x0f0
    nn::util::Float2 lodBand2{};                 // +0x0f8
    nn::util::Float2 undergrowthBand{};          // +0x100
    nn::util::Float2 lodBand0{};                 // +0x108
    nn::util::Float3 unk110{};                   // +0x110: the context's +0x384
    f32 unk11c = 0.0f;                           // +0x11c
    nn::util::Float3 unk120{};                   // +0x120: +0x390
    u32 reserved12c = 0;
    f32 leafDetailSizeScale = 0.0f;              // +0x130: a leaf this large per distance is marked 64
    f32 leafMinSizeScale = 0.0f;                 // +0x134: smaller leaves are scaled up to it (at most 10x)
    u32 undergrowth8DistCoef = 0;                // +0x138
    u32 leafShadowMarginEx = 0;                  // +0x13c
    f32 unk140 = 0.0f;                           // +0x140
    f32 unk144 = 0.0f;                           // +0x144
    nn::util::Float2 lodBand1{};                 // +0x148
    nn::util::Float3 sunDirection{};             // +0x150
    u32 debugValue = 0;                          // +0x15c
    nn::util::Float4 unk160{};                   // +0x160
    f32 distOrnament = 0.0f;                     // +0x170
    f32 distLowTreeShootLeaf = 0.0f;             // +0x174
    f32 distLowTree = 0.0f;                      // +0x178
    f32 distLowTreeShadow = 0.0f;                // +0x17c
    f32 rangeLowTree01 = 0.0f;                   // +0x180
    f32 rangeLowTree12 = 0.0f;                   // +0x184
    u32 impostorTransRate = 0;                   // +0x188
    f32 impostorTransRateNoShdw = 0.0f;          // +0x18c
    f32 unk190[4] = {};                          // +0x190: grid record 5's words
    nn::util::Float4 unk1a0[8]{};                // +0x1a0: the view's +0x3ec..
    FoliagePointLightEntry pointLights[FoliagePointLightMax]{};   // +0x220
    u32 pointLightCount = 0;                     // +0x2a0
    u32 lineLightCount = 0;                      // +0x2a4
    u32 lineLightMask = 0;                       // +0x2a8
    u32 reserved2ac = 0;
    FoliageLineLightEntry lineLights[FoliageLineLightMax]{};      // +0x2b0
};
static_assert(NN_OFFSETOF(FoliageGlobalParam, bendPoint) == 0x30);
static_assert(NN_OFFSETOF(FoliageGlobalParam, turfDensity) == 0xa4);
static_assert(NN_OFFSETOF(FoliageGlobalParam, direction) == 0xd0);
static_assert(NN_OFFSETOF(FoliageGlobalParam, nearBand) == 0xe8);
static_assert(NN_OFFSETOF(FoliageGlobalParam, unk110) == 0x110);
static_assert(NN_OFFSETOF(FoliageGlobalParam, lodBand1) == 0x148);
static_assert(NN_OFFSETOF(FoliageGlobalParam, unk160) == 0x160);
static_assert(NN_OFFSETOF(FoliageGlobalParam, distOrnament) == 0x170);
static_assert(NN_OFFSETOF(FoliageGlobalParam, unk190) == 0x190);
static_assert(NN_OFFSETOF(FoliageGlobalParam, pointLights) == 0x220);
static_assert(NN_OFFSETOF(FoliageGlobalParam, pointLightCount) == 0x2a0);
static_assert(NN_OFFSETOF(FoliageGlobalParam, lineLights) == 0x2b0);
static_assert(sizeof(FoliageGlobalParam) == 0x430);

// A LOD band (0xc bytes): the fade factors of the distances start .. end
struct FoliageLodBand {
    f32 start = 0.0f;                            // +0x0
    f32 end = 0.0f;                              // +0x4
    u8 enabled = 0;                              // +0x8: 1
    u8 reserved9[3] = {};

    // {(s * end / fovyScale)^2 * r, r} with r = a / (end^2 - a), a the start (at most end - 0.01) squared; {0, -1} off
    nn::util::Float2 CalcFade(const FoliageCullView& view) const;
};
static_assert(sizeof(FoliageLodBand) == 0xc);

// The near band (the turf's first polygons)
struct FoliageNearBand {
    u8 enabled = 0;                              // +0x0: 1
    u8 reserved1[3] = {};
    f32 start = 0.0f;                            // +0x4
    f32 end = 0.0f;                              // +0x8

    nn::util::Float2 CalcFade(const FoliageCullView& view) const;
};
static_assert(sizeof(FoliageNearBand) == 0xc);

// The engine's LOD bands (three statics next to each other)
struct FoliageLodBands {
    FoliageLodBand band0;                        // +0x00
    FoliageLodBand band1;                        // +0x0c
    FoliageLodBand band2;                        // +0x18
};
static_assert(sizeof(FoliageLodBands) == 0x24);

// The context's turf state (0x48 bytes, the context's +0x2a48)
struct FoliageTurfState {
    u8 reserved00[0x18] = {};
    s32 localShadowIndex = -1;                   // +0x18: the local shadow entry TurfShadowAlpha goes to (-1 none)
    u8 reserved1c[0x2c - 0x1c] = {};
    f32 turfShadowAlpha = 0.0f;                  // +0x2c: the last TurfShadowAlpha
    u32 reserved30 = 0;
    f32 unk34 = 0.0f;                            // +0x34
    u32 reserved38 = 0;
    f32 unk3c = 0.0f;                            // +0x3c: scaled by the scene's +0xef4 and rounded
    f32 unk40 = 0.0f;                            // +0x40
    u32 reserved44 = 0;

    // {round(unk3c * the scene's +0xef4), unk40, 0, unk34}
    nn::util::Float4 CalcUnk160() const;
};
static_assert(NN_OFFSETOF(FoliageTurfState, localShadowIndex) == 0x18);
static_assert(NN_OFFSETOF(FoliageTurfState, turfShadowAlpha) == 0x2c);
static_assert(NN_OFFSETOF(FoliageTurfState, unk3c) == 0x3c);
static_assert(sizeof(FoliageTurfState) == 0x48);

// The wind source (the wind manager's +0x578): its words for the UboCtx
struct GUEST_CLASS(vt_wind_source) FoliageWindSource {
    static constexpr u32 WindCount = 6;

    // A wind's words (+0x148; the class's own, wind_entry_get: the words at +0x12bc, the first for an index past them)
    GUEST_VIRTUAL(0x148) const nn::util::Float4& GetWind(s32 index) const;

    const void* pVtable = nullptr;               // +0x0000
    u8 reserved0008[0x12bc - 0x8] = {};
    nn::util::Float4 wind[WindCount]{};          // +0x12bc
};
static_assert(NN_OFFSETOF(FoliageWindSource, wind) == 0x12bc);

// The wind manager (the engine's singleton; gsys_Env.h's EnvE898)
struct FoliageWindManager {
    u8 reserved000[0x578] = {};
    const FoliageWindSource* pSource = nullptr;  // +0x578
};
static_assert(NN_OFFSETOF(FoliageWindManager, pSource) == 0x578);

// The environment values (the engine's singleton): entries sorted by key; an entry's object holds the value
struct FoliageEnvValueObject {
    u8 reserved000[0x150] = {};
    const void* pValue = nullptr;                // +0x150: what GetEnvValue reads
};
static_assert(NN_OFFSETOF(FoliageEnvValueObject, pValue) == 0x150);

struct FoliageEnvValueEntry {
    u32 key = 0;                                 // +0x0
    u32 reserved4 = 0;
    const FoliageEnvValueObject* pObject = nullptr;   // +0x8
};
static_assert(NN_OFFSETOF(FoliageEnvValueEntry, pObject) == 0x8);

struct FoliageEnvValues {
    u8 reserved00[0x28] = {};
    const FoliageEnvValueObject* pOwner = nullptr;    // +0x28: none (or no value): the fallback lookup
    u8 reserved30[0x40 - 0x30] = {};
    s32 entryCount = 0;                          // +0x40
    u32 reserved44 = 0;
    const FoliageEnvValueEntry* const* ppEntries = nullptr;   // +0x48
};
static_assert(NN_OFFSETOF(FoliageEnvValues, pOwner) == 0x28);
static_assert(NN_OFFSETOF(FoliageEnvValues, entryCount) == 0x40);
static_assert(NN_OFFSETOF(FoliageEnvValues, ppEntries) == 0x48);

constexpr u32 FoliageEnvValueKey = 0x1a17bbc8u;

// The engine's (not ported): the value of an environment value object, the fallback object lookup (the current key
// and the object of a key), and the game data flag by name hash
const f32* GetEnvValue(const void* pValue);
GUEST_CALL(env_value_key_current) u64 GetCurrentEnvValueKey();
GUEST_CALL(env_value_find) const void* FindEnvValue(const u64* pKey);
bool GetGameDataBool(const NamedFlagTable& table, bool* pOut, u32 hash);

// The UboBindless block's data (0x180 bytes): the GPU addresses of the scene's placement blocks
struct FoliageBindlessAddress {
    u64 address = 0;
    u64 reserved08 = 0;
};
struct FoliageBindlessData {
    FoliageBindlessAddress unitHeaders[2][2];    // +0x000: [set][kind]
    FoliageBindlessAddress unitLists[2][2];      // +0x040
    FoliageBindlessAddress gridHeaders[6];       // +0x080
    FoliageBindlessAddress drawLists[2][2];      // +0x0e0: [set][kind] (the kind's draw list)
    FoliageBindlessAddress gridDrawLists[6];     // +0x120
};
static_assert(NN_OFFSETOF(FoliageBindlessData, gridHeaders) == 0x80);
static_assert(NN_OFFSETOF(FoliageBindlessData, drawLists) == 0xe0);
static_assert(NN_OFFSETOF(FoliageBindlessData, gridDrawLists) == 0x120);
static_assert(sizeof(FoliageBindlessData) == 0x180);

// The UboCtx members (UniformBlockLayout order), with the names the foliage programs' reflection gives (FoliageShader
// .sharcb, tools/dump/sharcb.py --blocks --block UboCtx); members 0, 2, 3 and 12 are read by none of them
enum class FoliageCtxMember : s32 {
    ViewProjection = 0,
    LodViewPos = 1,                     // +0x40: cLodViewPos
    Unk2 = 2,
    CopyIndex = 3,
    DebugFlag = 4,                      // +0x60: cDebugFlag
    CurrFrameCount = 5,                 // +0x64: cFoliageCurrFrameCount
    CurrFrameStepRate = 6,              // +0x68: cFoliageCurrFrameStepRate
    WindParam = 7,                      // +0x70: cFoliageWindParam
    GlobalParam = 8,                    // +0x90: cFoliageGlobalParam
    Frustums = 9,                       // +0x4c0: cFrustums (the view's six planes, then the cascades')
    CascadePlanes = 10,                 // (cFrustums' other three frustums)
    ViewFrustumShadowMarginScale = 11,  // +0x640: cViewFrustumShadowMarginScale
    One = 12,
    SubgroupsPerType = 13,              // +0x660: cSubgroupsPerType
};
inline u32 GetMemberStride(const agl::UniformBlock& block, FoliageCtxMember member) {
    return GetMemberStride(block, static_cast<s32>(member));
}
inline u8* GetMemberData(const agl::UniformBlock& block, FoliageCtxMember member) {
    return GetMemberData(block, static_cast<s32>(member));
}

// The engine's singletons the UboCtx update reads (defined by the integration; weak defaults: empty objects)
struct NamedFlagTable;
__attribute__((weak)) extern const NamedFlagTable* const s_pNamedFlags;
__attribute__((weak)) extern const FoliageLodBands s_FoliageLodBands;
__attribute__((weak)) extern const FoliageWindManager* const s_pFoliageWindManager;
__attribute__((weak)) extern const FoliageEnvValues* const s_pFoliageEnvValues;

enum class FoliageCullFlag : u32 {
    None = 0,
    OcclusionOffNext = 1u << 10, OcclusionOffNow = 1u << 11, OcclusionOffLast = 1u << 12,   // (a frame each)
    Occlusion = 1u << 2,
    ComputeMode = 1u << 7,   // its dispatches are recorded in compute mode
    UnifiedDrawList = 1u << 8,
    OcclusionOff = (1u << 11) | (1u << 12),
    GridInVegetationPass = 1u << 13,
    DrawListVfcMask = 0x180cu, DrawListVfcOn = 0xcu,
    LeafVfocMask = 0x1814u, LeafVfocOn = 0x14u,
    TurfVfocMask = 0x1844u, TurfVfocOn = 0x44u,
    ImpostorVfc = (1u << 2) | (1u << 5),
};
NN_UTIL_ENUM_FLAGS(FoliageCullFlag)

// The foliage culling context C
// What a view slot draws of the foliage
struct FoliageDrawView {
    u32 reserved0 = 0;
    s32 viewIndex = 0;                           // +0x4: the culling view; below 0 none
    u8 enabled = 0;                              // +0x8
    u8 reserved9[3] = {};
};
static_assert(sizeof(FoliageDrawView) == 0xc);

struct FoliageCullContext {
    u8 reserved0000[0x118] = {};
    u32 ctxFlags = 0;                            // +0x0118: the UboCtx flags word's base (bit 0 replaced)
    f32 unk011c = 0.0f;                          // +0x011c
    u8 reserved0120[0x138 - 0x120] = {};
    FoliageCullFlag flags = FoliageCullFlag::None;  // +0x0138
    u8 reserved013c[0x278 - 0x13c] = {};
    u32 objectCount = 0;                         // +0x0278
    u32 reserved027c = 0;
    FoliageCtxObject** ppObjects = nullptr;      // +0x0280: the drawers
    s32 drawViewCount = 0;                       // +0x0288
    u32 reserved028c = 0;
    const FoliageDrawView* pDrawViews = nullptr; // +0x0290: by the draw context's view slot
    u32 viewCount = 0;                           // +0x0298
    u32 reserved029c = 0;
    FoliageCullView* pViews = nullptr;           // +0x02a0
    agl::UniformBlock bindlessBlock;             // +0x02a8: UboBindless
    u8 reserved0330[0x338 - 0x330] = {};
    FoliageScene* pScene = nullptr;              // +0x0338
    FoliageMeshObjects* pMeshObjects = nullptr;  // +0x0340
    nn::util::Float3 bendPoint{};                // +0x0348: the global parameters' bendPoint
    nn::util::Float3 bendSegment0Start{};        // +0x0354: the two segments the turf bends away from
    nn::util::Float3 bendSegment1Start{};        // +0x0360
    nn::util::Float3 bendSegment0End{};          // +0x036c
    nn::util::Float3 bendSegment1End{};          // +0x0378
    nn::util::Float3 unk0384{};                  // +0x0384
    nn::util::Float3 unk0390{};                  // +0x0390
    f32 unk039c = 0.0f;                          // +0x039c
    u8 reserved03a0[0x3a8 - 0x3a0] = {};
    nn::os::MutexType pointLightMutex;           // +0x03a8
    u32 pointLightListIndex = 0;                 // +0x03c8: the current list (the first when past 1)
    u32 reserved03cc = 0;
    FoliagePointLightList pointLights[2];        // +0x03d0
    nn::os::MutexType lineLightMutex;            // +0x13d0
    u32 lineLightListIndex = 0;                  // +0x13f0
    u32 reserved13f4 = 0;
    FoliageLineLightList lineLights[2];          // +0x13f8
    u32 reserved2a38 = 0;
    f32 stepRate = 0.0f;                         // +0x2a3c
    u32 frameCount = 0;                          // +0x2a40
    u32 reserved2a44 = 0;
    FoliageTurfState turfState;                  // +0x2a48
    const FoliageStage* pStage = nullptr;        // +0x2a90
    FoliageCtxArg ctxArg;                        // +0x2a98: the system's, taken at the frame's start
    u8 reserved2acc[0x2ad0 - 0x2acc] = {};
    FoliageGatherQueryQueue gatherQueries;       // +0x2ad0
    FoliageGatherQueryQueue gatherQueriesTaken;  // +0x2af8

    // cull_pass_calls_a: the objects' own work, the draw lists, the impostors
    void DispatchCulling(agl::DrawHolder& holder, RmViewRecord& view);
    // What the context's objects that are ready dispatch
    /// Stops the game at an object with a dispatch of its own (none has one)
    void CheckObjects() const;
    // cull_grass_cut_dispatch: the unified draw list's dispatch (foliage_draw_list_unified): every unit set and kind,
    // and with includeGrids the grid records, in one dispatch of a group per 128 units
    void DispatchUnifiedDrawList(agl::DrawHolder& holder, bool includeGrids);
    // vegetation_draw_list_dispatch: the draw lists' dispatches (foliage_draw_list), one per unit set and kind, for when
    // the unified draw list is off
    void DispatchDrawLists(agl::DrawHolder& holder);
    // vegetation_grid_draw_list_dispatch: the grid records' draw lists, one dispatch per loaded record
    void DispatchGridDrawLists(agl::DrawHolder& holder) const;
    // cull_dispatch_lists: the impostor mesh dispatches (foliage_mesh_impostor), LowTree then Ornament, indirect from
    // their draw lists (the depth shadow's record with isDepthShadow)
    void DispatchImpostorMeshes(agl::DrawHolder& holder, RmViewRecord& view, u32 isDepthShadow) const;
    // vegetation_mesh_placement: the mesh placement dispatches (foliage_mesh_turf, foliage_mesh_leaf) of both steps
    void DispatchMeshPlacement(agl::DrawHolder& holder, RmViewRecord& view) const;
    // vegetation_ctx_update: the view's UboCtx copies and UboBindless swapped and written for the frame (the copy
    // index, the view's matrices and planes, the flags, the wind, the global parameters with the nearest lights; the
    // lights' lists sorted by distance in place), after the update list's objects are updated
    void UpdateCtxBlocks(FoliageCullView& view, FoliageCtxArg& arg);
    // cull_frame_begin: the frame's start of the scene, the mesh lists and the views the cull has (with their blocks)
    void BeginFrame(const FoliageSystem& system, const FrameTimer& timer, sead::Random& random,
                    const ModelView* pCullViews, s32 cullViewCount);
    // cull_frame_begin as the game calls it: the foliage system, the frame timer and the random the game's own
    GUEST_REPLACE(cull_frame_begin) void BeginFrame(const ModelView* pCullViews, s32 cullViewCount);
};
static_assert(NN_OFFSETOF(FoliageCullContext, ctxFlags) == 0x118);
static_assert(NN_OFFSETOF(FoliageCullContext, pDrawViews) == 0x290);
static_assert(NN_OFFSETOF(FoliageCullContext, flags) == 0x138);
static_assert(NN_OFFSETOF(FoliageCullContext, objectCount) == 0x278);
static_assert(NN_OFFSETOF(FoliageCullContext, ppObjects) == 0x280);
static_assert(NN_OFFSETOF(FoliageCullContext, bendPoint) == 0x348);
static_assert(NN_OFFSETOF(FoliageCullContext, unk039c) == 0x39c);
static_assert(NN_OFFSETOF(FoliageCullContext, pointLightMutex) == 0x3a8);
static_assert(NN_OFFSETOF(FoliageCullContext, pointLightListIndex) == 0x3c8);
static_assert(NN_OFFSETOF(FoliageCullContext, pointLights) == 0x3d0);
static_assert(NN_OFFSETOF(FoliageCullContext, lineLightMutex) == 0x13d0);
static_assert(NN_OFFSETOF(FoliageCullContext, lineLightListIndex) == 0x13f0);
static_assert(NN_OFFSETOF(FoliageCullContext, lineLights) == 0x13f8);
static_assert(NN_OFFSETOF(FoliageCullContext, stepRate) == 0x2a3c);
static_assert(NN_OFFSETOF(FoliageCullContext, frameCount) == 0x2a40);
static_assert(NN_OFFSETOF(FoliageCullContext, turfState) == 0x2a48);
static_assert(NN_OFFSETOF(FoliageCullContext, viewCount) == 0x298);
static_assert(NN_OFFSETOF(FoliageCullContext, pViews) == 0x2a0);
static_assert(NN_OFFSETOF(FoliageCullContext, bindlessBlock) == 0x2a8);
static_assert(NN_OFFSETOF(FoliageCullContext, pScene) == 0x338);
static_assert(NN_OFFSETOF(FoliageCullContext, pMeshObjects) == 0x340);
static_assert(NN_OFFSETOF(FoliageCullContext, pStage) == 0x2a90);
static_assert(NN_OFFSETOF(FoliageCullContext, ctxArg) == 0x2a98);
static_assert(NN_OFFSETOF(FoliageCullContext, gatherQueries) == 0x2ad0);
static_assert(NN_OFFSETOF(FoliageCullContext, gatherQueriesTaken) == 0x2af8);

// ---- The mesh draws' programs and settings (gsys_FoliageDraws.h has the drawers) ---------------------------------

struct JobShapeResource;
// Where a program's blocks are bound: location words (agl::LocationWord) by the block's name, which starts at -1
struct MeshBlockLocations {
    const u32* pUniform = nullptr;               // +0x00
    const u32* pStorage = nullptr;               // +0x08

    u32 GetUniformLocation(s32 name) const { return pUniform[name + 1]; }
    u32 GetStorageLocation(s32 name) const { return pStorage[name + 1]; }
};
struct MeshDrawProgram {
    u64 reserved00 = 0;
    const MeshBlockLocations* pLocations = nullptr;   // +0x08
};
static_assert(NN_OFFSETOF(MeshDrawProgram, pLocations) == 0x08);

/// FoliageMeshDrawSettings::flags
enum class FoliageMeshDrawSettingsFlag : u8 {
    None = 0,
    Indirect = 1u << 0,                               // the indirect mesh tasks
};
NN_UTIL_ENUM_FLAGS(FoliageMeshDrawSettingsFlag)

// The draw's mesh settings (the drawer's +0x20)
struct FoliageMeshDrawSettings {
    u8 reserved00[8] = {};
    FoliageMeshDrawSettingsFlag flags = FoliageMeshDrawSettingsFlag::None;  // +0x08
    u8 reserved09[0x50 - 9] = {};
    const JobShapeResource* pShape = nullptr;    // +0x50: the shape the drawer draws
};
static_assert(NN_OFFSETOF(FoliageMeshDrawSettings, flags) == 0x08);
static_assert(NN_OFFSETOF(FoliageMeshDrawSettings, pShape) == 0x50);

// The tiled cache's settings (the engine's singleton)
namespace FoliageMeshDrawerFlag {
constexpr u8 Ready = 3;                          // bits 0, 1: both set when the drawer can draw
constexpr u8 ShadowPasses = 1u << 2;
}  // namespace FoliageMeshDrawerFlag

}  // namespace gsys
