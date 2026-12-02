#pragma once

#include "agl/agl_Draw.h"
#include "agl/agl_DrawContext.h"
#include "agl/agl_OcclusionDepth.h"
#include "agl/agl_Parameter.h"
#include "agl/agl_RenderTarget.h"
#include "nn/types.h"

namespace gsys {

// ---- Foliage parameter ID map & Murmur3-32 (foliage/param_id_lookup) --------

struct FoliageParamIdSlot {
    u32 key = 0;
    u32 value = 0;
};

struct FoliageParamIdMap {
    FoliageParamIdSlot* pSlots = nullptr;
    u32 capacity = 0;
    u32 used = 0;

    void Clear();
    void Insert(u32 key);
    void Set(u32 key, u32 value);
    s32 Find(u32 key) const;
    s32 LookupByPath(const char* pPath) const;
};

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

    u32 unk08 = 0;
    u32 bufferCount = 0;                         // +0x0c: the double buffering swaps the index when 2 or more
    u32 currentIndex = 0;                        // +0x10
    u32 unk14 = 0;
    u32 blockCount = 0;                          // +0x18
    u32 unk1c = 0;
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
    u8 unk00[0x10] = {};
    u32 programCount = 0;                                   // +0x10
    u32 unk14 = 0;
    const agl::ShaderProgram* const* ppPrograms = nullptr;  // +0x18: FoliageProgram order

    // The program (the first when the table is shorter)
    const agl::ShaderProgram& GetProgram(FoliageProgram program) const {
        const u32 index = static_cast<u32>(program);
        return *ppPrograms[programCount > index ? index : 0u];
    }
};
static_assert(NN_OFFSETOF(FoliageShaderTable, programCount) == 0x10);
static_assert(NN_OFFSETOF(FoliageShaderTable, ppPrograms) == 0x18);

// The vegetation manager's parameter blocks
struct VegetationManager {
    u8 unk000[0x18] = {};
    agl::ShaderStorageBlock nodeTree;            // +0x018: SsboNodeTree
    agl::UniformBlock shootBranchParam;          // +0x0a8: UboShootBranchParam
    agl::UniformBlock shootLeafParam;            // +0x130: UboShootLeafParam
    u8 unk1b8[0x470 - 0x1b8] = {};
    agl::UniformBlock turfParam;                 // +0x470: cTurfParam (the turf binds it as UboShootLeafParam)
    u8 unk4f8[0x580 - 0x4f8] = {};
    agl::ShaderStorageBlock behaviourOrnament;   // +0x580: SsboVegeBehaviour(_Ornament)
    agl::ShaderStorageBlock behaviourLowTree;    // +0x610: SsboVegeBehaviour(_LowTree)
};
static_assert(NN_OFFSETOF(VegetationManager, nodeTree) == 0x18);
static_assert(NN_OFFSETOF(VegetationManager, shootBranchParam) == 0xa8);
static_assert(NN_OFFSETOF(VegetationManager, shootLeafParam) == 0x130);
static_assert(NN_OFFSETOF(VegetationManager, turfParam) == 0x470);
static_assert(NN_OFFSETOF(VegetationManager, behaviourOrnament) == 0x580);
static_assert(NN_OFFSETOF(VegetationManager, behaviourLowTree) == 0x610);

// FoliageSystem::flags (read as a byte, a halfword or a doubleword; only these bits are tested)
namespace FoliageSystemFlag {
constexpr u64 DrawListsOff = 1u << 2;            // the dispatches return at once
constexpr u64 ProjShadowCulling = 1u << 3;       // ORed into UPDATE_PROJ_SHADOW_CULLING
constexpr u64 LowTreeImpostorOff = 1u << 4;
constexpr u64 OrnamentOff = 1u << 5;             // no Ornament impostor, no Ornament leaf mesh
constexpr u64 Undergrowth4LeafOff = 1u << 6;
constexpr u64 Undergrowth8LeafOff = 1u << 7;
constexpr u64 TurfOff = 1u << 8;                 // also no gather draws
constexpr u64 GridLeafOff = 1u << 12;
constexpr u64 OrnamentLeafOff = 1u << 13;
constexpr u64 LowTreeLeafOff = (1u << 4) | (1u << 13);
constexpr u64 GatherDrawAnyPass = 1u << 14;      // the gather draw's flush-for-read skipped
constexpr u64 GatherDrawFlush = 1u << 15;        // the gather draw flushes its list in every pass
constexpr u64 GatherDrawFlushByKind = 1u << 16;  // the gather draw flushes by its kind and the pass
}  // namespace FoliageSystemFlag

namespace FoliageSystemFlag31 {
constexpr u8 GatherDraw = 1u << 1;
}  // namespace FoliageSystemFlag31

// The foliage system (the engine's singleton)
struct FoliageSystem {
    u8 unk000[0x31] = {};
    u8 flags31 = 0;                              // +0x031: FoliageSystemFlag31
    u8 unk032[0xf8 - 0x32] = {};
    const FoliageShaderTable* pShaderTable = nullptr;   // +0x0f8
    u8 unk100[0x120 - 0x100] = {};
    VegetationManager* pManager = nullptr;       // +0x120
    u8 unk128[0x141 - 0x128] = {};
    u8 flags141 = 0;                             // +0x141: bit 0 the dispatches return at once
    u8 unk142[0x2b0 - 0x142] = {};
    u64 flags = 0;                               // +0x2b0: FoliageSystemFlag
};
static_assert(NN_OFFSETOF(FoliageSystem, flags31) == 0x31);
static_assert(NN_OFFSETOF(FoliageSystem, pShaderTable) == 0xf8);
static_assert(NN_OFFSETOF(FoliageSystem, pManager) == 0x120);
static_assert(NN_OFFSETOF(FoliageSystem, flags141) == 0x141);
static_assert(NN_OFFSETOF(FoliageSystem, flags) == 0x2b0);

// A unit placement record (0x48 bytes): the units of one kind (0 LowTree, 1 Ornament) of a set (0 the dynamic units,
// 1 the placement files)
struct FoliageUnitRecord {
    u8 unk00[8] = {};
    u8 flags = 0;                                // +0x08: bit 0 filled
    u8 unk09[3] = {};
    u32 kind = 0;                                // +0x0c
    u32 enabled = 0;                             // +0x10
    u8 unk14[8] = {};
    u32 currentIndex = 0;                        // +0x1c: the headers' and lists' index
    u32 unitCount = 0;                           // +0x20
    u32 unk24 = 0;
    u32 headerCount = 0;                         // +0x28
    u32 unk2c = 0;
    agl::ShaderStorageBlock* pHeaders = nullptr; // +0x30: SsboUnitPlacement
    u32 listCount = 0;                           // +0x38
    u32 unk3c = 0;
    StorageBlockList* pLists = nullptr;          // +0x40: SsboUnitPlacementForWrite

    bool IsFilled() const { return (flags & 1u) != 0; }
    bool HasUnits() const { return IsFilled() && unitCount != 0; }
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

// A grid placement record (0x130 bytes): placement types 4..9
struct FoliageGridRecord {
    u8 unk00[8] = {};
    u8 loaded = 0;                               // +0x08: 1 when the file is loaded
    u8 unk09[0x14 - 0x09] = {};
    u32 cellCount = 0;                           // +0x14
    u8 unk18[0x38 - 0x18] = {};
    agl::ShaderStorageBlock unitPlacement;       // +0x38: SsboUnitPlacement
    u8 unkc8[0x108 - 0xc8] = {};
    StorageBlockList drawList;                   // +0x108: SsboUnitPlacement_DrawList (the indirect arguments)
};
static_assert(NN_OFFSETOF(FoliageGridRecord, loaded) == 0x08);
static_assert(NN_OFFSETOF(FoliageGridRecord, cellCount) == 0x14);
static_assert(NN_OFFSETOF(FoliageGridRecord, unitPlacement) == 0x38);
static_assert(NN_OFFSETOF(FoliageGridRecord, drawList) == 0x108);
static_assert(sizeof(FoliageGridRecord) == 0x130);

// A gather list (0x128 bytes): the GPU's gather counters and records, double buffered
struct FoliageGatherList {
    u8 kind = 0;                                 // +0x00: 1 counts members 1 and 4 too
    u8 unk01[7] = {};
    StorageBlockList blocks;                     // +0x08: FoliageSsboGather
    u8 unk30[0x128 - 0x30] = {};

    // The buffer swap at the frame's start: the other block when double buffered; returns the current block's index
    u32 SwapBuffer();
    // The current block's counters cleared (its records are the GPU's)
    void ClearCounters();
};
static_assert(NN_OFFSETOF(FoliageGatherList, blocks) == 0x08);
static_assert(sizeof(FoliageGatherList) == 0x128);

namespace FoliageSceneState {
constexpr u32 Ready = 1u << 1;
}  // namespace FoliageSceneState

// The scene culling object: the unit and grid placements, the draw lists, the gather lists
struct FoliageScene {
    u8 unk000[8] = {};
    u32 state = 0;                               // +0x008: FoliageSceneState (read with acquire)
    u32 unk00c = 0;
    u32 grassCutOff = 0;                         // +0x010: ENABLE_GRASS_CUT when 0
    u8 unk014[0x58 - 0x14] = {};
    StorageBlockList grassCut;                   // +0x058: SsboGrassCut
    FoliageGatherList gather;                    // +0x080: SsboGather
    FoliageGatherList gridGather;                // +0x1a8: the grid leaf meshes' FoliageSsboGather
    FoliageGatherList drawGather;                // +0x2d0: the gather draws' list
    u8 unk3f8[0x598 - 0x3f8] = {};
    FoliageUnitRecord units[2][2];               // +0x598: [set][kind]
    u8 unk6b8[0x6d0 - 0x6b8] = {};
    StorageBlockList drawListLowTree;            // +0x6d0: SsboUnitPlacement_DrawList of LowTree
    u8 unk6f8[0x710 - 0x6f8] = {};
    StorageBlockList drawListOrnament;           // +0x710: of Ornament
    StorageBlockList lieStateOrnament;           // +0x738: SsboLieState of the Ornament leaf mesh
    StorageBlockList lieStateLowTree;            // +0x760: of the LowTree leaf mesh
    StorageBlockList transStateShootLeafOrnament;        // +0x788: SsboImpostorTransState_ShootLeaf
    StorageBlockList transStateShootLeafLowTree;         // +0x7b0
    StorageBlockList transStateShootBranchLowTree;       // +0x7d8: SsboImpostorTransState_ShootBranch
    StorageBlockList transStateShootLeafOrnamentShadow;  // +0x800: the depth shadow's
    StorageBlockList transStateShootLeafLowTreeShadow;   // +0x828
    StorageBlockList transStateShootBranchLowTreeShadow; // +0x850
    FoliageGridRecord grids[6];                  // +0x878: placement types 4..9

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
static_assert(NN_OFFSETOF(FoliageScene, drawListLowTree) == 0x6d0);
static_assert(NN_OFFSETOF(FoliageScene, drawListOrnament) == 0x710);
static_assert(NN_OFFSETOF(FoliageScene, lieStateOrnament) == 0x738);
static_assert(NN_OFFSETOF(FoliageScene, lieStateLowTree) == 0x760);
static_assert(NN_OFFSETOF(FoliageScene, transStateShootLeafOrnament) == 0x788);
static_assert(NN_OFFSETOF(FoliageScene, transStateShootBranchLowTreeShadow) == 0x850);
static_assert(NN_OFFSETOF(FoliageScene, grids) == 0x878);
static_assert(sizeof(FoliageScene) == 0xf98);

// The mesh placement results of one depth pass (0x210 bytes; the main pass, then the depth shadow's)
struct FoliageMeshPlacementSet {
    u8 unk000[8] = {};
    agl::ShaderStorageBlock shootLeafOrnament;   // +0x008: SsboMeshPlacement_ShootLeaf (Ornament)
    u8 unk098[0xb8 - 0x98] = {};
    agl::ShaderStorageBlock shootLeafLowTree;    // +0x0b8: SsboMeshPlacement_ShootLeaf (LowTree)
    u8 unk148[0x168 - 0x148] = {};
    agl::ShaderStorageBlock shootBranchLowTree;  // +0x168: SsboMeshPlacement_ShootBranch
    u8 unk1f8[0x210 - 0x1f8] = {};
};
static_assert(NN_OFFSETOF(FoliageMeshPlacementSet, shootLeafOrnament) == 0x08);
static_assert(NN_OFFSETOF(FoliageMeshPlacementSet, shootLeafLowTree) == 0xb8);
static_assert(NN_OFFSETOF(FoliageMeshPlacementSet, shootBranchLowTree) == 0x168);
static_assert(sizeof(FoliageMeshPlacementSet) == 0x210);

// The mesh objects (the culling context's mesh placement lists)
struct FoliageMeshObjects {
    u8 unk000[8] = {};
    StorageBlockList flower;                     // +0x008: FoliageSsboFlower
    u8 unk030[0x38 - 0x30] = {};
    StorageBlockList leaf;                       // +0x038: SsboMeshPlacement_Leaf
    u8 unk060[0x70 - 0x60] = {};
    StorageBlockList meshTempUndergrowth4;       // +0x070: SsboMeshTemp of the leaf groups
    StorageBlockList meshTempUndergrowth8;       // +0x098
    StorageBlockList meshTempOrnament;           // +0x0c0 (not bound)
    StorageBlockList meshTempLowTree;            // +0x0e8
    StorageBlockList blade;                      // +0x110: SsboMeshPlacement_Blade
    u8 unk138[0x148 - 0x138] = {};
    StorageBlockList stalk;                      // +0x148: SsboMeshPlacement_Stalk
    u8 unk170[0x188 - 0x170] = {};
    StorageBlockList meshPlacement1;             // +0x188: SsboMeshPlacement1 (the gather draws' indirect arguments)
    u32 gatherTriangleCount = 0;                 // +0x1b0: the triangles a gather draw adds
    u8 unk1b4[0x1c0 - 0x1b4] = {};
    StorageBlockList meshPlacement4;             // +0x1c0: SsboMeshPlacement4
    u8 unk1e8[0x1f0 - 0x1e8] = {};
    FoliageMeshPlacementSet placements[2];       // +0x1f0: the main pass's, the depth shadow's
    StorageBlockList turfTemp;                   // +0x610: SsboMeshTemp of the turf
};
static_assert(NN_OFFSETOF(FoliageMeshObjects, flower) == 0x08);
static_assert(NN_OFFSETOF(FoliageMeshObjects, leaf) == 0x38);
static_assert(NN_OFFSETOF(FoliageMeshObjects, meshTempUndergrowth4) == 0x70);
static_assert(NN_OFFSETOF(FoliageMeshObjects, meshTempLowTree) == 0xe8);
static_assert(NN_OFFSETOF(FoliageMeshObjects, blade) == 0x110);
static_assert(NN_OFFSETOF(FoliageMeshObjects, stalk) == 0x148);
static_assert(NN_OFFSETOF(FoliageMeshObjects, meshPlacement1) == 0x188);
static_assert(NN_OFFSETOF(FoliageMeshObjects, gatherTriangleCount) == 0x1b0);
static_assert(NN_OFFSETOF(FoliageMeshObjects, meshPlacement4) == 0x1c0);
static_assert(NN_OFFSETOF(FoliageMeshObjects, placements) == 0x1f0);
static_assert(NN_OFFSETOF(FoliageMeshObjects, turfTemp) == 0x610);

// A culling view (0x498 bytes): its UboCtx copies
struct FoliageCullView {
    u8 unk000[0x3e9] = {};
    u8 projShadowCulling = 0;                    // +0x3e9: ORed into UPDATE_PROJ_SHADOW_CULLING
    u8 unk3ea[0x480 - 0x3ea] = {};
    s32 ctxBlockCount = 0;                       // +0x480
    u32 unk484 = 0;
    agl::UniformBlock* pCtxBlocks = nullptr;     // +0x488: UboCtx, one per cascade slot
    u8 unk490[0x498 - 0x490] = {};
};
static_assert(NN_OFFSETOF(FoliageCullView, projShadowCulling) == 0x3e9);
static_assert(NN_OFFSETOF(FoliageCullView, ctxBlockCount) == 0x480);
static_assert(NN_OFFSETOF(FoliageCullView, pCtxBlocks) == 0x488);
static_assert(sizeof(FoliageCullView) == 0x498);

extern const agl::utl::ParameterTypeId FoliageStageParamTypeId;

// The stage's foliage parameters (a parameter object)
struct FoliageStageParam : agl::utl::ParameterObjHeader {
    u8 unk28[0x87 - 0x28] = {};
    u8 disableVfocImpostor = 0;                  // +0x87: DisableVfocImpostor
    u8 unk88[0xaa - 0x88] = {};
    u8 ownDisableVfocImpostor = 0;               // +0xaa
};
static_assert(NN_OFFSETOF(FoliageStageParam, disableVfocImpostor) == 0x87);
static_assert(NN_OFFSETOF(FoliageStageParam, ownDisableVfocImpostor) == 0xaa);

// The stage object the culling context holds while a stage is loaded
struct FoliageStage {
    u8 unk000[0x150] = {};
    const FoliageStageParam* pParam = nullptr;   // +0x150
};
static_assert(NN_OFFSETOF(FoliageStage, pParam) == 0x150);

// A gather query (the queue hands them out; the unified draw list fills its blocks): a storage block list's fields
struct FoliageGatherQuery {
    u8 unk00[0x18] = {};
    u32 unk18 = 0;                               // +0x18
    u32 bufferCount = 0;                         // +0x1c
    u32 currentIndex = 0;                        // +0x20
    u32 unk24 = 0;
    u32 blockCount = 0;                          // +0x28
    u32 unk2c = 0;
    agl::ShaderStorageBlock* pBlocks = nullptr;  // +0x30
};
static_assert(NN_OFFSETOF(FoliageGatherQuery, unk18) == 0x18);
static_assert(NN_OFFSETOF(FoliageGatherQuery, currentIndex) == 0x20);
static_assert(NN_OFFSETOF(FoliageGatherQuery, blockCount) == 0x28);
static_assert(NN_OFFSETOF(FoliageGatherQuery, pBlocks) == 0x30);

// The gather queries waiting for the unified draw list, and those it took (the engine's, not ported)
struct FoliageGatherQueryQueue {
    u8 unk00[0x28] = {};

    FoliageGatherQuery* Pop();
};
struct FoliageGatherQueryList {
    u8 unk00[0x28] = {};

    void PushBack(FoliageGatherQuery* pQuery);
};

// An environment block (0xc8 bytes): the first bind in a frame claims it and writes it
struct EnvUniformBlock {
    agl::UniformBlock block;                     // +0x00: Env
    u8 unk88[0xc0 - 0x88] = {};
    u32 writeClaimed = 0;                        // +0xc0: set by the first bind of the frame
    u32 unkc4 = 0;
};
static_assert(NN_OFFSETOF(EnvUniformBlock, writeClaimed) == 0xc0);
static_assert(sizeof(EnvUniformBlock) == 0xc8);

// The render pipeline the compute passes run in (the parts the foliage dispatches read)
struct FoliageRenderPipeline {
    u8 unk000[0xf0] = {};
    const agl::TextureSampler* pHeightMap = nullptr;   // +0x0f0: the impostor texture 1
    u8 unk0f8[0x598 - 0xf8] = {};
    EnvUniformBlock* pEnvBlocks = nullptr;       // +0x598: Env, one per view
};
static_assert(NN_OFFSETOF(FoliageRenderPipeline, pHeightMap) == 0xf0);
static_assert(NN_OFFSETOF(FoliageRenderPipeline, pEnvBlocks) == 0x598);

// The fluid simulation's velocity texture (the impostors' texture 0)
struct FoliageFluidTextureOwner {
    u8 unk000[0xe70] = {};
    agl::TextureSampler velocity;                // +0xe70
};
static_assert(NN_OFFSETOF(FoliageFluidTextureOwner, velocity) == 0xe70);

struct FoliageFluidTexture {
    u8 unk00[0x30] = {};
    u8 flags = 0;                                // +0x30: bit 0 (or 1 itself, as the mesh placement tests it) valid
    u8 unk31[0x80 - 0x31] = {};
    const FoliageFluidTextureOwner* pOwner = nullptr;   // +0x80
};
static_assert(NN_OFFSETOF(FoliageFluidTexture, flags) == 0x30);
static_assert(NN_OFFSETOF(FoliageFluidTexture, pOwner) == 0x80);

// The texture the impostors bind when the fluid texture is not valid
struct FoliageDefaultTextures {
    u8 unk00[0x18] = {};
    const agl::TextureSampler* pTexture = nullptr;   // +0x18
};
static_assert(NN_OFFSETOF(FoliageDefaultTextures, pTexture) == 0x18);

// A projection shadow's texture (0x5d8 bytes)
struct ProjectionShadowTexture {
    u8 unk000[0x1c0] = {};
    agl::TextureSampler sampler;                 // +0x1c0
    u8 unk240[0x5d8 - 0x240] = {};
};
static_assert(NN_OFFSETOF(ProjectionShadowTexture, sampler) == 0x1c0);
static_assert(sizeof(ProjectionShadowTexture) == 0x5d8);

// The occlusion depth's owner: its DepthBufferEx (whose current slot's occlusion data the culling reads)
struct OcclusionDepthOwner {
    u8 unk000[0x1c0] = {};
    agl::DepthBufferEx depthBuffer;              // +0x1c0
};
static_assert(NN_OFFSETOF(OcclusionDepthOwner, depthBuffer) == 0x1c0);

struct OcclusionDepthHolder {
    u8 unk00[0x10] = {};
    OcclusionDepthOwner* pOwner = nullptr;       // +0x10
};
static_assert(NN_OFFSETOF(OcclusionDepthHolder, pOwner) == 0x10);

// The scene's depth resources: the projection shadows' textures and the occlusion depth
struct SceneDepthResources {
    u8 unk0000[0x19b8] = {};
    u32 projectionShadowCount = 0;               // +0x19b8
    u32 unk19bc = 0;
    const ProjectionShadowTexture* pProjectionShadows = nullptr;   // +0x19c0
    u8 unk19c8[0x1b70 - 0x19c8] = {};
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
const FoliageSystem& GetFoliageSystem();
const FoliageFluidTexture& GetFoliageFluidTexture();
const FoliageDefaultTextures& GetFoliageDefaultTextures();
const SceneDepthResources& GetSceneDepthResources();

// The engine's (not ported): the compute binds by the program's block name (cull_ubo_bind_named,
// cull_header_bind_named with its debug label, cull_list_bind_named: the list's current block), and the
// environment block's write (ubo_env_block_write)
void BindUniformBlockByName(agl::JobHolder& holder, const agl::ShaderProgram& program, const char* pName, s32 slotHint,
                            const agl::UniformBlock& block, s32 element);
void BindStorageBlockByName(agl::JobHolder& holder, const agl::ShaderProgram& program, const char* pName,
                            const agl::ShaderStorageBlock& block, const char* pLabel);
void BindStorageBlockListByName(agl::JobHolder& holder, const agl::ShaderProgram& program, const char* pName,
                                const StorageBlockList& list, s32 element);
void WriteEnvUniformBlock(const FoliageRenderPipeline& pipeline, s32 index);

namespace FoliageCullFlag {
constexpr u32 Occlusion = 1u << 2;
constexpr u32 UnifiedDrawList = 1u << 8;
constexpr u32 OcclusionOff = (1u << 11) | (1u << 12);
constexpr u32 GridInVegetationPass = 1u << 13;
constexpr u32 DrawListVfcMask = 0x180cu, DrawListVfcOn = 0xcu;
constexpr u32 LeafVfocMask = 0x1814u, LeafVfocOn = 0x14u;
constexpr u32 TurfVfocMask = 0x1844u, TurfVfocOn = 0x44u;
constexpr u32 ImpostorVfc = (1u << 2) | (1u << 5);
}  // namespace FoliageCullFlag

// SPECIAL_MODE is set when the context's word is not the NaN its constructor stores
constexpr u32 FoliageSpecialModeOff = 0x7fc00000u;

// The foliage culling context C
struct FoliageCullContext {
    u8 unk0000[0x138] = {};
    u32 flags = 0;                               // +0x0138: FoliageCullFlag
    u8 unk013c[0x298 - 0x13c] = {};
    u32 viewCount = 0;                           // +0x0298
    u32 unk029c = 0;
    FoliageCullView* pViews = nullptr;           // +0x02a0
    agl::UniformBlock bindlessBlock;             // +0x02a8: UboBindless
    u8 unk0330[0x338 - 0x330] = {};
    FoliageScene* pScene = nullptr;              // +0x0338
    FoliageMeshObjects* pMeshObjects = nullptr;  // +0x0340
    u8 unk0348[0x2a90 - 0x348] = {};
    const FoliageStage* pStage = nullptr;        // +0x2a90
    u8 unk2a98[0x2aa0 - 0x2a98] = {};
    u32 specialMode = FoliageSpecialModeOff;     // +0x2aa0
    u8 unk2aa4[0x2ad0 - 0x2aa4] = {};
    FoliageGatherQueryQueue gatherQueries;       // +0x2ad0
    FoliageGatherQueryList gatherQueriesTaken;   // +0x2af8

    // cull_grass_cut_dispatch: the unified draw list's dispatch (foliage_draw_list_unified): every unit set and kind,
    // and with includeGrids the grid records, in one dispatch of a group per 128 units
    void DispatchUnifiedDrawList(agl::JobHolder& holder, bool includeGrids);
    // cull_dispatch_lists: the impostor mesh dispatches (foliage_mesh_impostor), LowTree then Ornament, indirect from
    // their draw lists (the depth shadow's record with isDepthShadow)
    void DispatchImpostorMeshes(agl::JobHolder& holder, const FoliageRenderPipeline& pipeline, u32 isDepthShadow) const;
    // vegetation_mesh_placement: the mesh placement dispatches (foliage_mesh_turf, foliage_mesh_leaf) of both steps
    void DispatchMeshPlacement(agl::JobHolder& holder, const FoliageRenderPipeline& pipeline) const;
};
static_assert(NN_OFFSETOF(FoliageCullContext, flags) == 0x138);
static_assert(NN_OFFSETOF(FoliageCullContext, viewCount) == 0x298);
static_assert(NN_OFFSETOF(FoliageCullContext, pViews) == 0x2a0);
static_assert(NN_OFFSETOF(FoliageCullContext, bindlessBlock) == 0x2a8);
static_assert(NN_OFFSETOF(FoliageCullContext, pScene) == 0x338);
static_assert(NN_OFFSETOF(FoliageCullContext, pMeshObjects) == 0x340);
static_assert(NN_OFFSETOF(FoliageCullContext, pStage) == 0x2a90);
static_assert(NN_OFFSETOF(FoliageCullContext, specialMode) == 0x2aa0);
static_assert(NN_OFFSETOF(FoliageCullContext, gatherQueries) == 0x2ad0);
static_assert(NN_OFFSETOF(FoliageCullContext, gatherQueriesTaken) == 0x2af8);

// ---- The gather draws (the foliage gather drawer class) ------------------------------------------------------------

// A mesh draw's record: the draw context first
struct MeshDrawRecord {
    agl::DrawContext* pContext = nullptr;        // +0x00
    u8 unk08[0x18] = {};
};

// The draw's mesh settings (the drawer's +0x20)
struct FoliageMeshDrawSettings {
    u8 unk00[8] = {};
    u8 flags = 0;                                // +0x08: bit 0 the indirect mesh tasks
};
static_assert(NN_OFFSETOF(FoliageMeshDrawSettings, flags) == 0x08);

// The tiled cache's settings (the engine's singleton)
struct TiledCacheSettings {
    u8 unk00[8] = {};
    u32 flags = 0;                               // +0x08: bits 0..1 the tiled cache off, bit 2 the global tile size
    u8 unk0c[0x14 - 0x0c] = {};
    u16 tileWidth = 0;                           // +0x14
    u16 tileHeight = 0;                          // +0x16
};
static_assert(NN_OFFSETOF(TiledCacheSettings, flags) == 0x08);
static_assert(NN_OFFSETOF(TiledCacheSettings, tileWidth) == 0x14);
static_assert(NN_OFFSETOF(TiledCacheSettings, tileHeight) == 0x16);

const TiledCacheSettings& GetTiledCacheSettings();

// The engine's (not ported): the mesh draw's binds (the record's state, its mesh settings, a uniform block, a storage
// block list and a storage block by the program's name index)
void BindMeshDrawRecord(agl::JobHolder& holder, const MeshDrawRecord& record);
void BindMeshDrawSettings(agl::JobHolder& holder, const MeshDrawRecord& record, const FoliageMeshDrawSettings* pSettings);
void BindMeshUniformBlock(agl::JobHolder& holder, const MeshDrawRecord& record, s32 name, const agl::UniformBlock& block,
                          s32 element);
void BindMeshStorageBlockList(agl::JobHolder& holder, const MeshDrawRecord& record, s32 name,
                              const StorageBlockList& list, s32 element);
void BindMeshStorageBlock(agl::JobHolder& holder, const MeshDrawRecord& record, s32 name,
                          const agl::ShaderStorageBlock& block, s32 element);

namespace FoliageGatherDrawerFlag {
constexpr u8 ShadowPasses = 1u << 2;
}  // namespace FoliageGatherDrawerFlag

// The foliage gather drawer: the gather meshes' indirect mesh-task draws
class FoliageGatherDrawer {
public:
    virtual ~FoliageGatherDrawer() = default;

    // The draw gate (the drawer's virtual +0x20): the gather draws on and the turf on, and the scene's draw gather
    // list loaded
    bool IsDrawable() const;
    // The draw (the drawer's virtual +0x58): the record's binds and the indirect mesh tasks of the gather mesh
    void Draw(const MeshDrawRecord& record, u32 viewIndex) const;

    u32 kind = 0;                                // +0x08
    u8 flags = 0;                                // +0x0c: FoliageGatherDrawerFlag
    u8 unk0d[0x18 - 0x0d] = {};
    FoliageCullContext* pCullContext = nullptr;  // +0x18
    const FoliageMeshDrawSettings* pSettings = nullptr;   // +0x20
    u8 unk28[0xa0 - 0x28] = {};
    u32 tiledCache = 0;                          // +0xa0: the main pass draws with the tiled cache
    u32 unka4 = 0;
    u32 tileWidth = 0;                           // +0xa8
    u32 tileHeight = 0;                          // +0xac
};
static_assert(NN_OFFSETOF(FoliageGatherDrawer, kind) == 0x08);
static_assert(NN_OFFSETOF(FoliageGatherDrawer, flags) == 0x0c);
static_assert(NN_OFFSETOF(FoliageGatherDrawer, pCullContext) == 0x18);
static_assert(NN_OFFSETOF(FoliageGatherDrawer, pSettings) == 0x20);
static_assert(NN_OFFSETOF(FoliageGatherDrawer, tiledCache) == 0xa0);
static_assert(NN_OFFSETOF(FoliageGatherDrawer, tileWidth) == 0xa8);
static_assert(NN_OFFSETOF(FoliageGatherDrawer, tileHeight) == 0xac);

// ---- Task block layout & placement file path (task_block_create, unit_placement_file) ----

constexpr u32 FoliageTaskBlockMemberCount = 10u;

struct FoliageTaskBlockMember {
    u32 offset = 0u;
    u8 type = 0u;
};

struct FoliageTaskBlockLayout {
    FoliageTaskBlockMember members[FoliageTaskBlockMemberCount] = {};
    u32 size = 0u;
};

struct FoliagePlacementHeader {
    u32 kindCount = 0u;
    u32 instanceCount = 0u;
    u32 version = 0u;
    u32 bBytes = 1u;
    u32 sWords = 1u;
    u32 payloadOffset = 0x10u;
};

FoliageTaskBlockLayout CalcFoliageTaskBlockLayout(u32 n, s32 sWords, s32 bBytes, bool strideCol3);
bool ParseFoliagePlacementHeader(const u8* pFile, usize fileSize, FoliagePlacementHeader& out);
void FillFoliageTaskBlock(const u8* pFile,
                          const FoliagePlacementHeader& header,
                          const FoliageTaskBlockLayout& layout,
                          bool strideCol3,
                          const FoliageParamIdMap& paramMap,
                          u8* pOutData);

const char* GetFoliagePlacementKindName(u32 kind);
usize FormatFoliageUnitPlacementPath(u32 kind, const char* pFolder, const char* pBanc, char* pOut, usize outCapacity);

}  // namespace gsys
