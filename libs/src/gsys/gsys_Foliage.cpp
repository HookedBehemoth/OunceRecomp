#include "gsys/gsys_Foliage.h"

#include <cmath>
#include <cstdio>
#include <cstring>

#include "agl/agl_BlockBind.h"
#include "agl/agl_DrawRecord.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_ModelViews.h"

#include "nvn/nvn_Procs.h"

#include "nn/util/util_BytePtr.h"
#include "nn/util/util_Hash.h"
#include "nn/util/util_Memory.h"

namespace gsys {

namespace {

u32 NextProbeSlot(u32 i, u32 cap) {
    return static_cast<s32>(i + 1u) >= static_cast<s32>(cap) ? 0u : i + 1u;
}

}  // namespace

usize ExtractFoliageParamPathStem(const char* pPath, char* pOut, usize outCapacity) {
    if (!pOut || outCapacity == 0) return 0;
    pOut[0] = '\0';
    if (!pPath) return 0;

    char scratch[0x100];
    usize len = std::strlen(pPath);
    if (len >= sizeof(scratch)) len = sizeof(scratch) - 1;
    nn::util::CopyMemory(scratch, pPath, len);
    scratch[len] = '\0';

    u32 dots = 0;
    const char* pStart = scratch;
    for (usize n = len; n >= 1; --n) {
        const usize at = n - 1;
        const char c = scratch[at];
        if (c == '.') {
            ++dots;
            if (dots <= 2u) scratch[at] = '\0';
        } else if (c == '/') {
            pStart = scratch + at + 1;
            break;
        }
    }

    usize stemLen = std::strlen(pStart);
    if (stemLen >= outCapacity) stemLen = outCapacity - 1;
    nn::util::CopyMemory(pOut, pStart, stemLen);
    pOut[stemLen] = '\0';
    return stemLen;
}

void FoliageParamIdMap::Clear() {
    if (pSlots && capacity > 0) {
        for (u32 i = 0; i < capacity; ++i) {
            pSlots[i] = {0u, 0u};
        }
    }
    used = 0;
}

void FoliageParamIdMap::Insert(u32 key) {
    if (key == 0 || !pSlots || capacity == 0) return;
    const u32 start = key % capacity;
    u32 i = start;
    do {
        const u32 k = pSlots[i].key;
        if (k == 0) {
            pSlots[i] = {key, 0u};
            ++used;
            return;
        }
        if (k == key) return;
        i = NextProbeSlot(i, capacity);
    } while (i != start);
}

void FoliageParamIdMap::Set(u32 key, u32 value) {
    if (key == 0 || !pSlots || capacity == 0) return;
    const u32 start = key % capacity;
    u32 i = start;
    do {
        const u32 k = pSlots[i].key;
        if (k == key) {
            pSlots[i].value = value;
            return;
        }
        if (k == 0) return;
        i = NextProbeSlot(i, capacity);
    } while (i != start);
}

const FoliageParamIdSlot* FoliageParamIdMap::FindSlot(u32 key) const {
    if (key == 0 || !pSlots || capacity == 0) return nullptr;
    const u32 start = key % capacity;
    u32 i = start;
    do {
        const u32 k = pSlots[i].key;
        if (k == key) return &pSlots[i];
        if (k == 0) return nullptr;
        i = NextProbeSlot(i, capacity);
    } while (i != start);
    return nullptr;
}

s32 FoliageParamIdMap::Find(u32 key) const {
    const FoliageParamIdSlot* pSlot = FindSlot(key);
    return pSlot != nullptr ? static_cast<s32>(pSlot->value) : -1;
}

s32 FoliageParamIdMap::LookupByPath(const char* pPath) const {
    if (!pPath || pPath[0] == '\0') return -1;
    char stem[0x100];
    ExtractFoliageParamPathStem(pPath, stem, sizeof(stem));
    return Find(nn::util::CalculateMurmur3Hash32(stem, 0u));
}

// ---- The gather lists ----

namespace {

// A counter member's first word cleared in the block's current copy
void ClearCounter(const agl::ShaderStorageBlock& block, u32 member) {
    const agl::UniformBlockMember& layoutMember = block.GetLayout()->pMembers[member];
    u32* pCounter = nn::util::BytePtr(block.GetCpuAddress(), layoutMember.offset).Get<u32>();
    *pCounter = 0u;
}

}  // namespace

u32 FoliageGatherList::SwapBuffer() {
    if (blocks.bufferCount >= 2) blocks.currentIndex = 1u - blocks.currentIndex;
    return blocks.currentIndex < blocks.blockCount ? blocks.currentIndex : 0u;
}

void FoliageGatherList::ClearCounters() {
    const agl::ShaderStorageBlock& block = blocks.GetCurrentBlock();
    ClearCounter(block, 0);
    ClearCounter(block, 2);
    ClearCounter(block, 3);
    ClearCounter(block, 6);
    ClearCounter(block, 7);
    ClearCounter(block, 8);
    ClearCounter(block, 9);
    ClearCounter(block, 10);
    ClearCounter(block, 11);
    if (kind == 1) {
        ClearCounter(block, 1);
        ClearCounter(block, 4);
    }
}

// ---- The compute dispatches ----

const agl::utl::ParameterTypeId FoliageStageParamTypeId{&FoliageStageParamTypeId};

namespace {

constexpr s32 HeightMapTexture = 26;   // in the view's texture table: the impostor texture 1

bool IsSpecialMode(u32 specialMode) {
    return specialMode != FoliageCtxArgUnset;
}

/// The game's object that a pointer variable of it points to
template <typename T>
T& GetObject(const void* pVariable) {
    return **static_cast<T* const*>(pVariable);
}

const FoliageSystem& GetSystem() {
    return GetObject<FoliageSystem>(engine::GetAddresses().pFoliageSystem);
}

struct World {
    u8 reserved000[0x1e8] = {};
    const RmScene* pScene = nullptr;   // +0x1e8
};
static_assert(NN_OFFSETOF(World, pScene) == 0x1e8);

const FoliageFluidTexture& GetFluid() {
    return reinterpret_cast<const FoliageFluidTexture&>(*GetObject<World>(engine::GetAddresses().pWorld).pScene->pFluid);
}

const FoliageDefaultTextures& GetDefaultTextures() {
    return GetObject<FoliageDefaultTextures>(engine::GetAddresses().pSystemTextures);
}

const SceneDepthResources& GetDepthResources() {
    struct PipelineList {
        u8 reserved00[0x58] = {};
        const SceneDepthResources* const* ppPipelines = nullptr;   // +0x58
    };
    static_assert(NN_OFFSETOF(PipelineList, ppPipelines) == 0x58);
    return *GetObject<PipelineList>(engine::GetAddresses().pPipelineList).ppPipelines[0];
}

/// The first of a stage's parameters and their parents that has its own value, else the last
const FoliageStageParam& FindParameterOwner(const FoliageStageParam& param) {
    constexpr usize kVirtualTableHeader = 0x10;
    constexpr usize kVirtual_Cast = 0;
    const engine::Addresses& addresses = engine::GetAddresses();
    const FoliageStageParam* pParam = &param;
    while ((pParam->ownDisableVfocImpostor & agl::utl::kOwnParameterValue) == 0) {
        const agl::utl::ParameterNodeLink* pLink = pParam->hasParent != 0 ? pParam->pParentLink : nullptr;
        if (pLink == nullptr || pLink->generation != pParam->linkGeneration || pLink->pObject == nullptr) break;
        // (the class's type object is made at its first use; it is only its table of virtual functions)
        *static_cast<void**>(addresses.pFoliageStageType) = static_cast<u8*>(addresses.pSettingsTypeVtable) + kVirtualTableHeader;
        void* pObject = const_cast<void*>(static_cast<const void*>(pLink->pObject));
        const void* pParent =
            engine::GetCalls().settings_cast(engine::GetVirtual(pObject, kVirtual_Cast), pObject, addresses.pFoliageStageType);
        if (pParent == nullptr) break;
        pParam = static_cast<const FoliageStageParam*>(pParent);
    }
    return *pParam;
}

void BindTexture(agl::DrawHolder& holder, const agl::ShaderProgram& program, u32 slot, const agl::TextureSampler& texture) {
    agl::record::BindTexture(holder, program, slot, const_cast<agl::TextureSampler&>(texture));
}

// The view's environment block: written by its first bind in the frame, then bound as Env
void BindEnv(agl::DrawHolder& holder, const agl::ShaderProgram& program, RmViewRecord& view) {
    EnvUniformBlock& env = view.envBlocks.mBuffer[0];
    const u32 claimed = __atomic_fetch_or(&env.writeClaimed, 1u, __ATOMIC_RELAXED);
    if (claimed == 0) view.WriteEnvBlock(0);
    BindUniformBlockByName(holder, program, "Env", 0, env.block, 0);
}

// The leaf meshes' textures: the fluid velocity, the height map, the two projection shadows
void BindLeafTextures(agl::DrawHolder& holder, const agl::ShaderProgram& program, const agl::TextureSampler& fluid,
                      const agl::TextureSampler& heightMap, const SceneDepthResources& depth) {
    BindTexture(holder, program, 0, fluid);
    BindTexture(holder, program, 3, heightMap);
    BindTexture(holder, program, 1, depth.GetProjectionShadowTexture0());
    BindTexture(holder, program, 2, depth.GetProjectionShadowTexture1());
}

// A unit kind's placement headers: the placement files' and the dynamic units', when filled
void BindUnitPlacements(agl::DrawHolder& holder, const agl::ShaderProgram& program, const FoliageScene& scene, u32 kind) {
    const FoliageUnitRecord& fileUnits = scene.GetFileUnits(kind);
    if (fileUnits.IsFilled()) {
        BindStorageBlockByName(holder, program, "SsboUnitPlacement", fileUnits.GetCurrentHeader(), nullptr);
    }
    const FoliageUnitRecord& dynamicUnits = scene.GetDynamicUnits(kind);
    if (dynamicUnits.IsFilled()) {
        BindStorageBlockByName(holder, program, "SsboUnitPlacementDynamic", dynamicUnits.GetCurrentHeader(), nullptr);
    }
}

// The indirect dispatch from the list's current block (its current copy, at the record's offset)
void DispatchIndirect(agl::DrawHolder& holder, const StorageBlockList& list, u64 recordOffset) {
    const u64 address = agl::GetBlockAddress(list.GetCurrentBlock(), 0);
    nvn::GetProcs().CommandBufferDispatchComputeIndirect(holder.pCommands, address + recordOffset);
}

// The list's current block flushed for the dispatch that reads it, then the dispatch
void FlushAndDispatchIndirect(agl::DrawHolder& holder, const StorageBlockList& list) {
    agl::record::FlushForRead(holder, list.GetCurrentBlock());
    DispatchIndirect(holder, list, 0);
}

StorageBlockList MakeQueryList(const FoliageGatherQuery& query) {
    StorageBlockList list;
    list.unk08 = query.unk18;
    list.bufferCount = query.bufferCount;
    list.currentIndex = query.currentIndex;
    list.blockCount = query.blockCount;
    list.pBlocks = query.pBlocks;
    return list;
}

const agl::TextureSampler& GetFluidTexture(bool valid) {
    if (valid) return GetFluid().pOwner->velocity;
    return *GetDefaultTextures().pTexture;
}

}  // namespace

void FoliageCullContext::DispatchUnifiedDrawList(agl::DrawHolder& holder, bool includeGrids) {
    const FoliageSystem& system = GetSystem();
    if (system.ctxArg.dispatchOff & 1u) return;
    if (system.flags & FoliageSystemFlag::DrawListsOff) return;
    VegetationManager& manager = *system.pManager;
    const FoliageScene& scene = *pScene;
    if (!(__atomic_load_n(&scene.state, __ATOMIC_ACQUIRE) & FoliageSceneState::Ready)) return;

    FoliageGatherQuery* pQuery = reinterpret_cast<FoliageGatherQuery*>(engine::GetCalls().cull_gather_queue_pop(&gatherQueries));
    if (pQuery != nullptr) engine::GetCalls().cull_gather_done_push(&gatherQueriesTaken, pQuery);

    const FoliageShaderTable& table = *system.pShaderTable;
    const agl::ShaderProgramVariations& variations = *table.GetProgram(FoliageProgram::DrawListUnified).pVariations;
    const u32 vfcBits = flags & FoliageCullFlag::DrawListVfcMask;
    const u32 projShadowCulling =
        pViews->projShadowCulling | static_cast<u32>((system.flags & FoliageSystemFlag::ProjShadowCulling) >> 3);
    u32 index = vfcBits == FoliageCullFlag::DrawListVfcOn ? variations.GetOptionStride(0) : 0u;   // VFC_TYPE
    index += scene.grassCutOff == 0 ? variations.GetOptionStride(1) : 0u;                        // ENABLE_GRASS_CUT
    index += (projShadowCulling & 1u) ? variations.GetOptionStride(2) : 0u;   // UPDATE_PROJ_SHADOW_CULLING
    index += pQuery != nullptr ? variations.GetOptionStride(3) : 0u;          // IS_OUTPUT_GATHER_QUERY
    const agl::ShaderProgram& program = *variations.GetVariation(index);
    agl::record::BindProgram(holder, program);

    // The units' subgroups of 32, each filled kind's parameters bound
    u32 subgroupCount = 0;
    for (u32 set = 0; set < 2; set++) {
        for (u32 kind = 0; kind < 2; kind++) {
            if (!scene.units[set][kind].HasUnits()) continue;
            if (kind == 0) {
                BindUniformBlockByName(holder, program, "UboShootBranchParam", 3, manager.shootBranchParam, 0);
                BindStorageBlockByName(holder, program, "SsboVegeBehaviour_LowTree", manager.behaviourLowTree, nullptr);
            } else {
                BindUniformBlockByName(holder, program, "UboShootLeafParam", 2, manager.shootLeafParam, 0);
                BindStorageBlockByName(holder, program, "SsboVegeBehaviour_Ornament", manager.behaviourOrnament, nullptr);
            }
            subgroupCount += ((scene.units[set][kind].unitCount - 1u) >> 5) + 1u;
        }
    }
    if (includeGrids) {
        for (u32 grid = 0; grid < 6; grid++) {
            const FoliageGridRecord& record = scene.grids[grid];
            const bool loaded = grid == 0 ? (record.loaded & 1u) != 0 : record.loaded == 1;
            if (loaded) subgroupCount += ((record.cellCount - 1u) >> 5) + 1u;
        }
    }
    if (subgroupCount == 0) return;

    BindUniformBlockByName(holder, program, "UboCtx", 0, *pViews->pCtxBlocks, 0);
    BindUniformBlockByName(holder, program, "UboBindless", 1, bindlessBlock, 0);
    BindStorageBlockListByName(holder, program, "SsboGather", scene.gather.blocks, 0);
    BindStorageBlockListByName(holder, program, "SsboGrassCut", scene.grassCut, 0);
    const SceneDepthResources& depth = GetDepthResources();
    if (vfcBits == FoliageCullFlag::DrawListVfcOn) {
        BindStorageBlockByName(holder, program, "AglOcclusionDepthData", depth.GetOcclusionDepthData(), "BancDrawList");
    }
    if (projShadowCulling & 1u) {
        BindTexture(holder, program, 0, depth.GetProjectionShadowTexture0());
        BindTexture(holder, program, 1, depth.GetProjectionShadowTexture1());
    }
    if (pQuery != nullptr) {
        const StorageBlockList queryList = MakeQueryList(*pQuery);
        BindStorageBlockListByName(holder, program, "SsboGatherQuery", queryList, 0);
    }
    nvn::GetProcs().CommandBufferDispatchCompute(holder.pCommands, static_cast<s32>(((subgroupCount - 1u) >> 2) + 1u), 1, 1);
}

void FoliageCullContext::DispatchDrawLists(agl::DrawHolder& holder) {
    const FoliageSystem& system = GetSystem();
    if (system.ctxArg.dispatchOff & 1u) return;
    if (system.flags & FoliageSystemFlag::DrawListsOff) return;
    VegetationManager& manager = *system.pManager;
    const FoliageScene& scene = *pScene;
    if (!(__atomic_load_n(&scene.state, __ATOMIC_ACQUIRE) & FoliageSceneState::Ready)) return;

    FoliageGatherQuery* pQuery = reinterpret_cast<FoliageGatherQuery*>(engine::GetCalls().cull_gather_queue_pop(&gatherQueries));
    if (pQuery != nullptr) engine::GetCalls().cull_gather_done_push(&gatherQueriesTaken, pQuery);

    const SceneDepthResources& depth = GetDepthResources();
    const agl::ShaderProgram* pProgram =
        (system.flags30 & 1u) ? nullptr : &system.pShaderTable->GetProgram(FoliageProgram::DrawList);

    for (u32 set = 0; set < 2; set++) {
        const bool isDynamic = set == 0;
        for (u32 kind = 0; kind < 2; kind++) {
            const FoliageUnitRecord& record = scene.units[set][kind];
            if (!record.HasUnits()) continue;

            const bool vfc = (flags & FoliageCullFlag::DrawListVfcMask) == FoliageCullFlag::DrawListVfcOn;
            const u32 projShadowCulling =
                pViews->projShadowCulling | static_cast<u32>((system.flags & FoliageSystemFlag::ProjShadowCulling) >> 3);
            const bool grassCut = scene.grassCutOff == 0;
            const agl::ShaderProgramVariations& variations = *pProgram->pVariations;
            u32 index = kind == 0 ? variations.GetOptionStride(0) : 0u;                // FOLIAGE_TYPE
            index += vfc ? variations.GetOptionStride(1) : 0u;                         // VFC_TYPE
            index += grassCut ? variations.GetOptionStride(2) : 0u;                    // ENABLE_GRASS_CUT
            index += (projShadowCulling & 1u) ? variations.GetOptionStride(3) : 0u;    // UPDATE_PROJ_SHADOW_CULLING
            index += isDynamic ? variations.GetOptionStride(4) : 0u;                   // IS_DYNAMIC
            index += pQuery != nullptr ? variations.GetOptionStride(5) : 0u;           // IS_OUTPUT_GATHER_QUERY
            pProgram = variations.GetVariation(index);
            const agl::ShaderProgram& program = *pProgram;

            agl::record::BindProgram(holder, program);
            BindUniformBlockByName(holder, program, "UboCtx", 0, *pViews->pCtxBlocks, 0);
            if (kind == 0) {
                BindUniformBlockByName(holder, program, "UboShootBranchParam", 2, manager.shootBranchParam, 0);
            } else {
                BindUniformBlockByName(holder, program, "UboShootLeafParam", 1, manager.shootLeafParam, 0);
            }
            BindStorageBlockByName(holder, program, "SsboUnitPlacement", record.GetCurrentHeader(), nullptr);
            BindStorageBlockListByName(holder, program, "SsboUnitPlacement_DrawList",
                                       kind == 0 ? scene.drawListLowTree.blocks : scene.drawListOrnament.blocks, 0);
            BindStorageBlockListByName(holder, program, "SsboGather", scene.gather.blocks, 0);
            BindStorageBlockByName(holder, program, "SsboVegeBehaviour",
                                   kind == 0 ? manager.behaviourLowTree : manager.behaviourOrnament, nullptr);
            if (grassCut || isDynamic) BindStorageBlockListByName(holder, program, "SsboGrassCut", scene.grassCut, 0);
            BindStorageBlockListByName(holder, program, "SsboUnitPlacementForWrite", record.GetCurrentList(), 0);
            if (vfc) {
                BindStorageBlockByName(holder, program, "AglOcclusionDepthData", depth.GetOcclusionDepthData(),
                                       "BancDrawList");
            }
            if (projShadowCulling & 1u) {
                BindTexture(holder, program, 0, depth.GetProjectionShadowTexture0());
                BindTexture(holder, program, 1, depth.GetProjectionShadowTexture1());
            }
            if (pQuery != nullptr) {
                BindStorageBlockListByName(holder, program, "SsboGatherQuery", MakeQueryList(*pQuery), 0);
            }
            nvn::GetProcs().CommandBufferDispatchCompute(holder.pCommands, static_cast<s32>(((record.unitCount - 1u) >> 7) + 1u), 1, 1);
        }
    }
}

void FoliageCullContext::DispatchGridDrawLists(agl::DrawHolder& holder) const {
    static constexpr u32 FoliageTypes[6] = {2, 2, 3, 4, 5, 6};   // the placement types 4..9's FOLIAGE_TYPE
    const FoliageSystem& system = GetSystem();
    if (system.ctxArg.dispatchOff & 1u) return;
    if (system.flags & FoliageSystemFlag::DrawListsOff) return;
    const FoliageScene& scene = *pScene;
    if (!(__atomic_load_n(&scene.state, __ATOMIC_ACQUIRE) & FoliageSceneState::Ready)) return;

    const SceneDepthResources& depth = GetDepthResources();
    const agl::ShaderProgram* pProgram =
        (system.flags30 & 1u) ? nullptr : &system.pShaderTable->GetProgram(FoliageProgram::DrawList);

    for (u32 grid = 0; grid < 6; grid++) {
        const FoliageGridRecord& record = scene.grids[grid];
        if (record.loaded != 1) continue;

        const bool vfc = (flags & FoliageCullFlag::DrawListVfcMask) == FoliageCullFlag::DrawListVfcOn;
        const agl::ShaderProgramVariations& variations = *pProgram->pVariations;
        u32 index = FoliageTypes[grid] * variations.GetOptionStride(0);   // FOLIAGE_TYPE
        index += vfc ? variations.GetOptionStride(1) : 0u;                // VFC_TYPE
        pProgram = variations.GetVariation(index);
        const agl::ShaderProgram& program = *pProgram;

        agl::record::BindProgram(holder, program);
        agl::ShaderStorageBlock::BarrierOption option;
        option.flags = agl::ShaderStorageBlock::BarrierFlag_Shader;
        agl::record::Barrier(holder, record.unitPlacement, option);
        BindUniformBlockByName(holder, program, "UboCtx", 0, *pViews->pCtxBlocks, 0);
        BindStorageBlockByName(holder, program, "SsboUnitPlacement", record.unitPlacement, nullptr);
        BindStorageBlockListByName(holder, program, "SsboUnitPlacement_DrawList", record.drawList.blocks, 0);
        if (vfc) {
            BindStorageBlockByName(holder, program, "AglOcclusionDepthData", depth.GetOcclusionDepthData(),
                                   "GridDrawList");
        }
        if (record.cellCount == 0) continue;
        nvn::GetProcs().CommandBufferDispatchCompute(holder.pCommands, static_cast<s32>(((record.cellCount - 1u) >> 7) + 1u), 1, 1);
    }
}

void FoliageCullContext::DispatchImpostorMeshes(agl::DrawHolder& holder, RmViewRecord& view,
                                                u32 isDepthShadow) const {
    const agl::TextureSampler& fluid = GetFluidTexture((GetFluid().flags & 1u) != 0);
    const u32 shadow = isDepthShadow & 1u;
    const agl::TextureSampler& heightMap = *static_cast<const agl::TextureSampler*>(view.pTextures[HeightMapTexture]);
    const FoliageSystem& system = GetSystem();
    VegetationManager& manager = *system.pManager;
    const FoliageMeshObjects& objects = *pMeshObjects;
    const FoliageMeshPlacementSet& placements = objects.placements[shadow];

    for (u32 kind = 0; kind < 2; kind++) {
        if (kind == 0 && (system.flags & FoliageSystemFlag::LowTreeImpostorOff)) continue;
        if (kind == 1 && (system.flags & FoliageSystemFlag::OrnamentOff)) continue;
        const FoliageScene& scene = *pScene;
        const StorageBlockList& drawList = kind == 0 ? scene.drawListLowTree.blocks : scene.drawListOrnament.blocks;
        agl::record::FlushForRead(holder, drawList.GetCurrentBlock());
        if (!scene.HasUnits(kind)) continue;

        const agl::ShaderProgramVariations& variations =
            *system.pShaderTable->GetProgram(FoliageProgram::MeshImpostor).pVariations;
        if (kind == 1) {
            // Ornament: FOLIAGE_TYPE 0, VFC_TYPE 0
            u32 index = shadow ? variations.GetOptionStride(2) : 0u;                   // IS_DEPTH_SHADOW
            index += IsSpecialMode(ctxArg.specialMode) ? variations.GetOptionStride(4) : 0u;  // SPECIAL
            const agl::ShaderProgram& program = *variations.GetVariation(index);
            agl::record::BindProgram(holder, program);
            BindTexture(holder, program, 0, fluid);
            BindTexture(holder, program, 1, heightMap);
            BindEnv(holder, program, view);
            BindUniformBlockByName(holder, program, "UboCtx", 1, *pViews->pCtxBlocks, 0);
            BindUniformBlockByName(holder, program, "UboShootLeafParam", 2, manager.shootLeafParam, 0);
            BindStorageBlockByName(holder, program, "SsboNodeTree", manager.nodeTree, nullptr);
            BindStorageBlockListByName(holder, program, "SsboUnitPlacement_DrawList", scene.drawListOrnament.blocks, 0);
            BindUnitPlacements(holder, program, scene, 1);
            BindStorageBlockListByName(holder, program, "SsboImpostorTransState_ShootLeaf",
                                       shadow ? scene.transStateShootLeafOrnamentShadow : scene.transStateShootLeafOrnament,
                                       0);
            BindStorageBlockByName(holder, program, "SsboMeshPlacement_ShootLeaf", placements.shootLeafOrnament.block, nullptr);
        } else {
            // LowTree: VFC_TYPE when the stage does not disable it, the impostor culling is on, this is not the depth
            // shadow and the occlusion is not off
            u32 vfoc = 1;
            if (pStage != nullptr && pStage->pParam != nullptr) {
                vfoc = FindParameterOwner(*pStage->pParam).disableVfocImpostor ^ 1u;
            }
            if ((FoliageCullFlag::ImpostorVfc & ~flags) != 0) vfoc = 0;
            else vfoc &= isDepthShadow ^ 1u;
            const u32 occlusion = static_cast<u32>((flags & FoliageCullFlag::OcclusionOff) == 0) & vfoc;
            u32 index = variations.GetOptionStride(0);                                 // FOLIAGE_TYPE 1
            index += occlusion != 0 ? variations.GetOptionStride(1) : 0u;              // VFC_TYPE
            index += shadow ? variations.GetOptionStride(2) : 0u;                      // IS_DEPTH_SHADOW
            index += IsSpecialMode(ctxArg.specialMode) ? variations.GetOptionStride(4) : 0u;  // SPECIAL
            const agl::ShaderProgram& program = *variations.GetVariation(index);
            agl::record::BindProgram(holder, program);
            BindTexture(holder, program, 0, fluid);
            BindTexture(holder, program, 1, heightMap);
            BindUniformBlockByName(holder, program, "UboCtx", 1, *pViews->pCtxBlocks, 0);
            BindUniformBlockByName(holder, program, "UboShootLeafParam", 2, manager.shootLeafParam, 0);
            BindUniformBlockByName(holder, program, "UboShootBranchParam", 3, manager.shootBranchParam, 0);
            BindStorageBlockByName(holder, program, "SsboNodeTree", manager.nodeTree, nullptr);
            if (!shadow) {
                BindStorageBlockListByName(holder, program, "SsboMeshPlacement_Stalk", objects.stalk, 0);
                BindStorageBlockByName(holder, program, "SsboVegeBehaviour", manager.behaviourLowTree, nullptr);
            }
            BindStorageBlockListByName(holder, program, "SsboUnitPlacement_DrawList", scene.drawListLowTree.blocks, 0);
            BindUnitPlacements(holder, program, scene, 0);
            if (occlusion != 0) {
                BindStorageBlockByName(holder, program, "AglOcclusionDepthData",
                                       GetDepthResources().GetOcclusionDepthData(), "ImpostorMesh");
            }
            BindStorageBlockListByName(holder, program, "SsboImpostorTransState_ShootLeaf",
                                       shadow ? scene.transStateShootLeafLowTreeShadow : scene.transStateShootLeafLowTree,
                                       0);
            BindStorageBlockListByName(holder, program, "SsboImpostorTransState_ShootBranch",
                                       shadow ? scene.transStateShootBranchLowTreeShadow
                                              : scene.transStateShootBranchLowTree,
                                       0);
            BindStorageBlockByName(holder, program, "SsboMeshPlacement_ShootLeaf", placements.shootLeafLowTree.block, nullptr);
            BindStorageBlockByName(holder, program, "SsboMeshPlacement_ShootBranch", placements.shootBranchLowTree.block,
                                   nullptr);
        }

        // The indirect arguments: the draw list's record (the depth shadow's second)
        const FoliageScene& sceneAfter = *pScene;
        const StorageBlockList& arguments = kind == 0 ? sceneAfter.drawListLowTree.blocks : sceneAfter.drawListOrnament.blocks;
        DispatchIndirect(holder, arguments, shadow ? 0x20u : 0u);
    }
}

void FoliageCullContext::DispatchMeshPlacement(agl::DrawHolder& holder, RmViewRecord& view) const {
    const FoliageSystem& system = GetSystem();
    if (system.ctxArg.dispatchOff & 1u) return;
    if (system.flags & FoliageSystemFlag::DrawListsOff) return;
    if (!(__atomic_load_n(&pScene->state, __ATOMIC_ACQUIRE) & FoliageSceneState::Ready)) return;

    const bool special = IsSpecialMode(ctxArg.specialMode);
    FoliageMeshObjects& objects = *pMeshObjects;
    const agl::TextureSampler& fluid = GetFluidTexture(GetFluid().flags == 1);
    VegetationManager& manager = *system.pManager;
    const SceneDepthResources& depth = GetDepthResources();
    const agl::TextureSampler& heightMap = *static_cast<const agl::TextureSampler*>(view.pTextures[HeightMapTexture]);
    const agl::UniformBlock& ctxBlock = *pViews->pCtxBlocks;

    for (u32 step = 0; step < 2; step++) {
        // The turf (grid record 3)
        if (!(system.flags & FoliageSystemFlag::TurfOff) && pScene->grids[3].loaded == 1) {
            const agl::ShaderProgramVariations& variations =
                *system.pShaderTable->GetProgram(FoliageProgram::MeshTurf).pVariations;
            const u32 vfocBits = flags & FoliageCullFlag::TurfVfocMask;
            u32 index = step * variations.GetOptionStride(0);                                       // STEP
            index += vfocBits == FoliageCullFlag::TurfVfocOn ? variations.GetOptionStride(2) : 0u;  // ENABLE_VFOC
            index += special ? variations.GetOptionStride(3) : 0u;                                  // SPECIAL_MODE
            const agl::ShaderProgram& program = *variations.GetVariation(index);
            const FoliageScene& scene = *pScene;
            const FoliageGridRecord& turf = scene.grids[3];
            agl::record::BindProgram(holder, program);
            BindUniformBlockByName(holder, program, "UboCtx", 1, ctxBlock, 0);
            BindStorageBlockByName(holder, program, "SsboUnitPlacement", turf.unitPlacement, nullptr);
            BindStorageBlockListByName(holder, program, "SsboMeshTemp", objects.turfTemp, 0);
            if (step != 0) {
                BindEnv(holder, program, view);
                BindUniformBlockByName(holder, program, "UboShootLeafParam", 2, manager.turfParam, 0);
                BindStorageBlockListByName(holder, program, "SsboMeshPlacement1", objects.meshPlacement1, 0);
                BindStorageBlockListByName(holder, program, "SsboMeshPlacement4", objects.meshPlacement4, 0);
                BindTexture(holder, program, 0, fluid);
                BindTexture(holder, program, 1, heightMap);
                FlushAndDispatchIndirect(holder, objects.turfTemp);
            } else {
                if (vfocBits == FoliageCullFlag::TurfVfocOn) {
                    BindStorageBlockByName(holder, program, "AglOcclusionDepthData", depth.GetOcclusionDepthData(),
                                           "TurfTemp");
                }
                agl::record::FlushForRead(holder, turf.drawList.blocks.GetCurrentBlock());
                BindStorageBlockListByName(holder, program, "SsboUnitPlacement_DrawList", turf.drawList.blocks, 0);
                DispatchIndirect(holder, turf.drawList.blocks, 0);
            }
        }

        // The leaf meshes: Undergrowth4 and 8 (grid records 0 and 1), Ornament (the second step only), LowTree
        for (u32 group = 0; group < 4; group++) {
            const u64 systemFlags = system.flags;
            const FoliageScene& scene = *pScene;
            if (group == 0 || group == 1) {
                const u64 leafOff =
                    group == 0 ? FoliageSystemFlag::Undergrowth4LeafOff : FoliageSystemFlag::Undergrowth8LeafOff;
                if (systemFlags & leafOff) continue;
                if (systemFlags & FoliageSystemFlag::GridLeafOff) continue;
                if (scene.grids[group].loaded != 1) continue;
            } else if (group == 2) {
                if (systemFlags & FoliageSystemFlag::OrnamentOff) continue;
                if (step == 0 || (systemFlags & FoliageSystemFlag::OrnamentLeafOff)) continue;
                if (!scene.HasUnits(1)) continue;
            } else {
                if (systemFlags & FoliageSystemFlag::LowTreeLeafOff) continue;
                if (!scene.HasUnits(0)) continue;
            }
            const u32 foliageType = group;
            const agl::ShaderProgramVariations& variations =
                *system.pShaderTable->GetProgram(FoliageProgram::MeshLeaf).pVariations;
            const u32 vfocBits = flags & FoliageCullFlag::LeafVfocMask;
            const bool vfoc = vfocBits == FoliageCullFlag::LeafVfocOn;
            u32 index = step * variations.GetOptionStride(0) + foliageType * variations.GetOptionStride(1);   // STEP, FOLIAGE_TYPE
            index += vfoc ? variations.GetOptionStride(2) : 0u;      // ENABLE_VFOC
            index += special ? variations.GetOptionStride(4) : 0u;   // SPECIAL
            const agl::ShaderProgram& program = *variations.GetVariation(index);
            agl::record::BindProgram(holder, program);

            if (group == 0 || group == 1) {
                const FoliageGridRecord& grid = scene.grids[group];
                const StorageBlockList& meshTemp = group == 0 ? objects.meshTempUndergrowth4 : objects.meshTempUndergrowth8;
                BindUniformBlockByName(holder, program, "UboCtx", 1, ctxBlock, 0);
                BindStorageBlockByName(holder, program, "SsboUnitPlacement", grid.unitPlacement, nullptr);
                BindLeafTextures(holder, program, fluid, heightMap, depth);
                BindStorageBlockListByName(holder, program, "SsboMeshTemp", meshTemp, 0);
                if (step != 0) {
                    BindEnv(holder, program, view);
                    BindStorageBlockByName(holder, program, "SsboNodeTree", manager.nodeTree, nullptr);
                    BindUniformBlockByName(holder, program, "UboShootLeafParam", 2, manager.shootLeafParam, 0);
                    BindStorageBlockListByName(holder, program, "SsboMeshPlacement_Leaf", objects.leaf, 0);
                    BindStorageBlockListByName(holder, program, "SsboMeshPlacement_Stalk", objects.stalk, 0);
                    BindStorageBlockListByName(holder, program, "FoliageSsboFlower", objects.flower, 0);
                    BindStorageBlockListByName(holder, program, "FoliageSsboGather", scene.gridGather.blocks, 0);
                    FlushAndDispatchIndirect(holder, meshTemp);
                } else {
                    BindStorageBlockListByName(holder, program, "SsboUnitPlacement_DrawList", grid.drawList.blocks, 0);
                    if (vfoc) {
                        BindStorageBlockByName(holder, program, "AglOcclusionDepthData", depth.GetOcclusionDepthData(),
                                               "GridLeafMesh");
                    }
                    FlushAndDispatchIndirect(holder, grid.drawList.blocks);
                }
            } else if (group == 3) {
                BindUniformBlockByName(holder, program, "UboCtx", 1, ctxBlock, 0);
                BindUniformBlockByName(holder, program, "UboShootLeafParam", 2, manager.shootLeafParam, 0);
                BindStorageBlockByName(holder, program, "SsboNodeTree", manager.nodeTree, nullptr);
                BindUnitPlacements(holder, program, scene, 0);
                BindLeafTextures(holder, program, fluid, heightMap, depth);
                BindStorageBlockListByName(holder, program, "SsboMeshTemp", objects.meshTempLowTree, 0);
                if (step != 0) {
                    BindEnv(holder, program, view);
                    BindStorageBlockListByName(holder, program, "SsboMeshPlacement_Leaf", objects.leaf, 0);
                    BindStorageBlockListByName(holder, program, "SsboMeshPlacement_Blade", objects.blade, 0);
                    BindStorageBlockListByName(holder, program, "SsboMeshPlacement_Stalk", objects.stalk, 0);
                    BindStorageBlockListByName(holder, program, "SsboLieState", scene.lieStateLowTree, 0);
                    BindStorageBlockListByName(holder, program, "FoliageSsboFlower", objects.flower, 0);
                    BindStorageBlockListByName(holder, program, "FoliageSsboGather", scene.gather.blocks, 0);
                    FlushAndDispatchIndirect(holder, objects.meshTempLowTree);
                } else {
                    if (vfoc) {
                        BindStorageBlockByName(holder, program, "AglOcclusionDepthData", depth.GetOcclusionDepthData(),
                                               "BancLeafMesh(LowTree)");
                    }
                    BindUniformBlockByName(holder, program, "UboShootBranchParam", 3, manager.shootBranchParam, 0);
                    BindStorageBlockByName(holder, program, "SsboVegeBehaviour", manager.behaviourLowTree, nullptr);
                    BindStorageBlockListByName(holder, program, "SsboMeshPlacement_Stalk", objects.stalk, 0);
                    agl::record::FlushForRead(holder, scene.drawListLowTree.blocks.GetCurrentBlock());
                    BindStorageBlockListByName(holder, program, "SsboUnitPlacement_DrawList", scene.drawListLowTree.blocks, 0);
                    DispatchIndirect(holder, scene.drawListLowTree.blocks, 0x10);
                }
            } else {
                // Ornament (the second step only)
                BindEnv(holder, program, view);
                BindUniformBlockByName(holder, program, "UboCtx", 1, ctxBlock, 0);
                BindUniformBlockByName(holder, program, "UboShootLeafParam", 2, manager.shootLeafParam, 0);
                BindStorageBlockByName(holder, program, "SsboNodeTree", manager.nodeTree, nullptr);
                BindUnitPlacements(holder, program, scene, 1);
                BindLeafTextures(holder, program, fluid, heightMap, depth);
                BindStorageBlockListByName(holder, program, "SsboMeshPlacement_Leaf", objects.leaf, 0);
                BindStorageBlockListByName(holder, program, "SsboMeshPlacement_Blade", objects.blade, 0);
                BindStorageBlockListByName(holder, program, "SsboMeshPlacement_Stalk", objects.stalk, 0);
                BindStorageBlockListByName(holder, program, "SsboLieState", scene.lieStateOrnament, 0);
                BindStorageBlockListByName(holder, program, "FoliageSsboFlower", objects.flower, 0);
                BindStorageBlockListByName(holder, program, "FoliageSsboGather", scene.gather.blocks, 0);
                if (vfoc) {
                    BindStorageBlockByName(holder, program, "AglOcclusionDepthData", depth.GetOcclusionDepthData(),
                                           "BancLeafMesh(Ornament)");
                }
                BindStorageBlockListByName(holder, program, "SsboUnitPlacement_DrawList", scene.drawListOrnament.blocks, 0);
                BindStorageBlockByName(holder, program, "SsboVegeBehaviour", manager.behaviourOrnament, nullptr);
                agl::record::FlushForRead(holder, scene.drawListOrnament.blocks.GetCurrentBlock());
                DispatchIndirect(holder, scene.drawListOrnament.blocks, 0x10);
            }
        }
    }
}

// ---- The gather draws ----

bool FoliageGatherDrawer::IsDrawable() const {
    const FoliageSystem& system = GetFoliageSystem();
    if (!(system.flags31 & FoliageSystemFlag31::GatherDraw)) return false;
    if (system.flags & FoliageSystemFlag::TurfOff) return false;
    return (pCullContext->pScene->grids[3].loaded & 1u) != 0;
}

void FoliageGatherDrawer::Draw(const MeshDrawRecord& record, u32 viewIndex) const {
    const FoliageSystem& system = GetFoliageSystem();
    if (!(system.flags31 & FoliageSystemFlag31::GatherDraw)) return;
    const FoliageCullContext& context = *pCullContext;
    agl::DrawContext& drawContext = *record.pContext;
    const u8 pass = drawContext.passByte;
    const FoliageScene& scene = *context.pScene;
    const u32 view = viewIndex < context.viewCount ? viewIndex : 0u;

    // The UboCtx slot: a shadow pass's cascade 0..2 its slot 1..3, any other pass slot 0
    bool anyPass = true;
    u32 ctxSlot = 0;
    if (pass == 8 || pass == 1) {
        if (drawContext.cascadeIndex == 0) {
            anyPass = false;
            ctxSlot = 1;
        } else if (drawContext.cascadeIndex == 1) {
            anyPass = false;
            ctxSlot = 2;
        } else if (drawContext.cascadeIndex == 2) {
            anyPass = false;
            ctxSlot = 3;
        }
    }
    if (scene.grids[3].loaded != 1) return;
    const FoliageCullView& cullView = context.pViews[static_cast<s32>(view)];
    const FoliageMeshObjects& objects = *context.pMeshObjects;
    if (!anyPass && !(flags & FoliageMeshDrawerFlag::ShadowPasses)) return;

    agl::JobHolder& holder = *drawContext.pJob;
    const u32 tiled = static_cast<u32>(pass == 0) & tiledCache;
    if (tiled == 1) {
        const TiledCacheSettings& settings = GetTiledCacheSettings();
        if ((settings.flags & 3u) == 0) {
            const bool ownTileSize = (settings.flags & 4u) == 0;
            const u32 width = ownTileSize ? tileWidth : settings.tileWidth;
            const u32 height = ownTileSize ? tileHeight : settings.tileHeight;
            holder.commandBuffer.SetTiledCacheAction(1);
            holder.commandBuffer.SetTiledCacheTileSize(width, height);
        }
    }

    BindMeshDrawRecord(holder, record);
    BindMeshDrawSettings(holder, record, pSettings);
    const u32 ctxBlock = ctxSlot < static_cast<u32>(cullView.ctxBlockCount) ? ctxSlot : 0u;
    BindMeshUniformBlock(holder, record, 9, cullView.pCtxBlocks[ctxBlock], 0);
    if (pass == 0xa || pass == 0) {
        BindMeshStorageBlockList(holder, record, 4, scene.drawGather.blocks, 0);
        BindMeshStorageBlock(holder, record, 5, scene.grids[3].unitPlacement, 0);
        BindMeshUniformBlock(holder, record, 0xb, system.pManager->turfParam, 0);
    }

    // The flush of the indirect arguments: in every pass, or by the drawer's kind and the pass
    const u64 systemFlags = system.flags;
    bool flushByKind = false;
    if (systemFlags & FoliageSystemFlag::GatherDrawFlushByKind) {
        if (kind > 0xf) {
            flushByKind = true;
        } else {
            const u32 kindBit = 1u << kind;
            if (kindBit & 0x3f8fu) flushByKind = pass == 2;
            else if (!(kindBit & 0x70u)) flushByKind = false;
            else if (static_cast<u32>(pass) - 1u < 2u) flushByKind = true;
            else if (pass != 8) flushByKind = false;
            else flushByKind = drawContext.cascadeIndex == 0;
        }
    }
    if (!(systemFlags & FoliageSystemFlag::GatherDrawAnyPass) &&
        ((systemFlags & FoliageSystemFlag::GatherDrawFlush) || flushByKind)) {
        objects.meshPlacement1.GetCurrentBlock().FlushForRead(holder, 0);
    }

    BindMeshStorageBlockList(holder, record, 7, objects.meshPlacement1, 0);
    if (pSettings->flags & 1u) {
        const agl::ShaderStorageBlock& arguments = objects.meshPlacement1.GetCurrentBlock();
        holder.commandBuffer.DrawMeshTasksIndirect(arguments.GetCurrentGpuAddress());
    }
    drawContext.triangleCount =
        static_cast<s32>(static_cast<u32>(drawContext.triangleCount) + objects.gatherTriangleCount);
    if (tiled == 0) return;
    if (GetTiledCacheSettings().flags & 3u) return;
    holder.commandBuffer.SetTiledCacheAction(2);
}

// ---- The UboCtx update ----

const agl::utl::ParameterTypeId FoliageLodSettingTypeId{&FoliageLodSettingTypeId};

namespace {

constexpr f32 FloatMax = 3.4028235e+38f;
constexpr f32 FovyScaleMin = 0.24542241f;
constexpr u32 FlagClearHash = 0xcea220d3u;      // the game data flag that clears the flags word's bit 17
constexpr u32 FlagClearGameDataHash = 0x81F4C6B5u;
constexpr u32 GlobalParam14Hash = 0xebaec07fu;

}  // namespace

u32 GetMemberStride(const agl::UniformBlock& block, s32 member) {
    return block.GetMemberStride(member);
}

u8* GetMemberData(const agl::UniformBlock& block, s32 member) {
    return block.GetMemberData(member);
}

namespace {

void WriteMemberWord(const agl::UniformBlock& block, s32 member, u32 value) {
    nn::util::CopyMemory(GetMemberData(block, member), &value, 4u);
}

void WriteMemberFloat(const agl::UniformBlock& block, s32 member, f32 value) {
    nn::util::CopyMemory(GetMemberData(block, member), &value, 4u);
}

// The member's array of vec4s
void WriteMemberVectors(const agl::UniformBlock& block, s32 member, const nn::util::Float4* pValues, s32 count) {
    block.WriteMemberVectors(member, pValues, count);
}

// The element size of a block's copies: its size aligned up to its alignment
u32 GetAlignedSize(const agl::UniformBlock& block) {
    const u32 alignment = block.AskAlignment();
    return (block.GetSize() + alignment - 1u) & (0u - alignment);
}

// The double buffer's swap: the other copy current, its CPU address recomputed from the block's memory (none: null)
void SwapCurrentCopy(agl::UniformBlock& block) {
    const u32 copy = 1u - static_cast<u32>(block.GetCopies() >> agl::UniformBlock::kCurrentCopyShift);
    block.SetCopies(static_cast<u8>((block.GetCopies() & 0xfu) | (copy << agl::UniformBlock::kCurrentCopyShift)));
    const u32 alignedSize = GetAlignedSize(block);
    u8* pMemory = nullptr;
    if (block.GetMemBlock() != nullptr && block.GetMemBlock()->GetMemoryPool() != nullptr) {
        pMemory = static_cast<u8*>(block.GetMemBlock()->GetMemoryPool()->GetCpuAddress());
    }
    if (pMemory == nullptr) {
        block.SetCpuAddress(nullptr);
        return;
    }
    const u32 element = (copy & 0xfu) * static_cast<u32>(block.GetElementCount());
    block.SetCpuAddress(pMemory + block.GetMemoryPoolOffset() + static_cast<u64>(alignedSize) * element);
}

}  // namespace

void FlushCurrentCopy(const agl::UniformBlock& block) {
    const u32 alignedSize = GetAlignedSize(block);
    const agl::detail::MemoryPool* pPool = block.GetMemoryPool();
    if (pPool == nullptr || !IsCpuCached(*pPool)) return;
    const u32 element = static_cast<u32>(block.GetElementCount()) *
                        static_cast<u32>(block.GetCopies() >> agl::UniformBlock::kCurrentCopyShift);
    const u64 start = block.GetMemoryPoolOffset() + static_cast<u64>(alignedSize) * element;
    const u64 alignedStart = start & ~0x3full;
    FlushMappedRange(*pPool, alignedStart, ((block.GetSize() + start + 0x3fu) & ~0x3full) - alignedStart);
}

namespace {

// The named flag tables' entries of a hash: the slots probed from hash % count to the key, an empty slot or the start
u32 NextFlagSlot(u32 slot, u32 count) {
    return slot + 1u < count ? slot + 1u : 0u;
}

const NamedFlagValue* FindNamedFlagValue(const NamedFlagTable& table, u32 hash) {
    if (table.pSlots == nullptr || table.slotCount == 0) return nullptr;
    const u32 start = hash % table.slotCount;
    u32 slot = start;
    do {
        const NamedFlagSlot& entry = table.pSlots[static_cast<s32>(slot)];
        if (entry.key == hash) return &table.pValues[entry.index < table.valueCount ? entry.index : 0u];
        if (entry.key == 0) return nullptr;
        slot = NextFlagSlot(slot, table.slotCount);
    } while (slot != start);
    return nullptr;
}

const NamedFlagObject* FindNamedFlagObject(const NamedFlagTable& table, u32 hash) {
    if (table.pObjectSlots == nullptr || table.objectSlotCount == 0) return nullptr;
    const u32 start = hash % table.objectSlotCount;
    u32 slot = start;
    do {
        const NamedFlagSlot& entry = table.pObjectSlots[static_cast<s32>(slot)];
        if (entry.key == hash) return &table.pObjects[entry.index < table.objectCount ? entry.index : 0u];
        if (entry.key == 0) return nullptr;
        slot = NextFlagSlot(slot, table.objectSlotCount);
    } while (slot != start);
    return nullptr;
}

// An object's flag: ready and its value's bit 0
bool IsNamedFlagObjectSet(const NamedFlagObject& object) {
    return object.GetReadyCount() >= 1 && (*object.pValue & 1u) != 0;
}

// The environment value the global parameters carry (1 when there is none)
f32 GetFoliageEnvValue() {
    const FoliageEnvValues* pValues = GetFoliageEnvValues();
    if (pValues == nullptr) return 1.0f;
    const void* pValue = nullptr;
    if (pValues->pOwner != nullptr && pValues->pOwner->pValue != nullptr && pValues->entryCount != 0) {
        s32 high = pValues->entryCount - 1;
        u32 low = 0;
        const FoliageEnvValueEntry* pEntry = nullptr;
        if (high > 0) {
            do {
                const u32 middle = static_cast<u32>(high + static_cast<s32>(low)) >> 1;
                const FoliageEnvValueEntry* pMiddle = pValues->ppEntries[middle];
                if (pMiddle->key == FoliageEnvValueKey) {
                    pEntry = pMiddle;
                    break;
                }
                if (pMiddle->key < FoliageEnvValueKey) {
                    low = middle + 1u;
                } else {
                    high = static_cast<s32>(middle) - 1;
                }
            } while (static_cast<s32>(low) < high);
        }
        if (pEntry == nullptr && pValues->ppEntries[low]->key == FoliageEnvValueKey) pEntry = pValues->ppEntries[low];
        if (pEntry != nullptr && pEntry->pObject != nullptr) pValue = pEntry->pObject->pValue;
    }
    if (pValue == nullptr) {
        const u64 key = GetCurrentEnvValueKey();
        pValue = FindEnvValue(&key);
        if (pValue == nullptr) return 1.0f;
    }
    return *GetEnvValue(pValue);
}

// The float's integer part as the conversion saturates it (NaN: 0)
s32 TruncateToS32(f32 value) {
    if (!(value == value)) return 0;
    if (value >= 2147483648.0f) return 0x7fffffff;
    if (value <= -2147483648.0f) return static_cast<s32>(0x80000000u);
    return static_cast<s32>(value);
}

// The band rule of the global parameters' end scales: 1 / (fovyScale * 2.144507 / end), FLT_MAX for no end, 0 for none
f32 CalcBandEndScale(f32 end, f32 fovyScale) {
    const f32 tangent = end <= 0.0f ? FloatMax : 2.144507f / end;
    if (tangent <= 0.0f) return FloatMax;
    if (tangent == FloatMax) return 0.0f;
    const f32 scale = fovyScale < FovyScaleMin ? FovyScaleMin : fovyScale;
    return 1.0f / (scale * tangent);
}

// What the game's fused instructions do: each product is added unrounded
f32 MultiplyAdd3(f32 sum, f32 a0, f32 b0, f32 a1, f32 b1, f32 a2, f32 b2) {
    return std::fma(a2, b2, std::fma(a1, b1, std::fma(a0, b0, sum)));
}

f32 DotFused(f32 x, f32 y, f32 z, const nn::util::Float3& v) {
    return std::fma(z, v.z, std::fma(y, v.y, x * v.x));
}

f32 LengthSqFused(f32 x, f32 y, f32 z) {
    return std::fma(z, z, std::fma(y, y, x * x));
}

// The light test: the centre in the view's space within the depth range and inside the four planes by the radius
bool IsLightVisible(const FoliageCullView& view, const nn::util::Float3& centre, f32 radius) {
    const nn::util::MatrixColumnMajor4x3f& m = view.viewMatrix;
    nn::util::Float3 v;
    v.x = MultiplyAdd3(m.c[3].x, m.c[0].x, centre.x, m.c[1].x, centre.y, m.c[2].x, centre.z);
    v.y = MultiplyAdd3(m.c[3].y, m.c[0].y, centre.x, m.c[1].y, centre.y, m.c[2].y, centre.z);
    v.z = MultiplyAdd3(m.c[3].z, m.c[0].z, centre.x, m.c[1].z, centre.y, m.c[2].z, centre.z);
    const f32 depth = -v.z;
    if (view.nearDistance - radius > depth) return false;
    if (view.farDistance < depth - radius) return false;
    for (s32 i = 0; i < 4; ++i) {
        const nn::util::Float4& plane = view.lightPlanes[i];
        const f32 distance = MultiplyAdd3(-plane.w, plane.y, v.y, plane.x, v.x, plane.z, v.z);
        if (!(distance < radius)) return false;
    }
    return true;
}

FoliagePointLight* GetPointLight(sead::ListNode* pNode) {
    return reinterpret_cast<FoliagePointLight*>(reinterpret_cast<u8*>(pNode) - NN_OFFSETOF(FoliagePointLight, node));
}

FoliageLineLight* GetLineLight(sead::ListNode* pNode) {
    return reinterpret_cast<FoliageLineLight*>(reinterpret_cast<u8*>(pNode) - NN_OFFSETOF(FoliageLineLight, node));
}

// The node moved behind the first earlier node not farther than it (the list's insertion sort, inlined)
void MoveNodeAfter(sead::ListNode* pNode, sead::ListNode* pAfter) {
    sead::ListNode* pPrev = pNode->prev;
    sead::ListNode* pNext = pNode->next;
    if (pPrev != nullptr) pPrev->next = pNext;
    if (pNext != nullptr) pNext->prev = pNode->prev;
    pNode->prev = nullptr;
    pNode->next = nullptr;
    sead::ListNode* pAfterNext = pAfter->next;
    pAfter->next = pNode;
    pNode->prev = pAfter;
    pNode->next = pAfterNext;
    if (pAfterNext != nullptr) pAfterNext->prev = pNode;
}

// The list's second node (the sort's start)
sead::ListNode* GetSecondNode(sead::ListNode* pHead, u32 count) {
    if (count < 4) {
        sead::ListNode* pNode = pHead;
        for (u32 i = count - 1u; i != 0; --i) pNode = pNode->prev;
        return pNode;
    }
    return pHead->next->next;
}

void SortPointLights(FoliagePointLightList& list) {
    sead::ListNode* pHead = &list.head;
    if (list.count < 2) return;
    sead::ListNode* pNode = GetSecondNode(pHead, list.count);
    while (pNode != pHead) {
        sead::ListNode* pNext = pNode->next;
        const f32 distanceSq = GetPointLight(pNode)->distanceSq;
        if (GetPointLight(pNode->prev)->distanceSq > distanceSq) {
            sead::ListNode* pAfter = pNode->prev;
            do {
                pAfter = pAfter->prev;
                if (pAfter == pHead) break;
            } while (distanceSq < GetPointLight(pAfter)->distanceSq);
            MoveNodeAfter(pNode, pAfter);
        }
        pNode = pNext;
    }
}

void SortLineLights(FoliageLineLightList& list) {
    sead::ListNode* pHead = &list.head;
    if (list.count < 2) return;
    sead::ListNode* pNode = GetSecondNode(pHead, list.count);
    while (pNode != pHead) {
        sead::ListNode* pNext = pNode->next;
        const f32 distanceSq = GetLineLight(pNode)->distanceSq;
        if (GetLineLight(pNode->prev)->distanceSq > distanceSq) {
            sead::ListNode* pAfter = pNode->prev;
            do {
                pAfter = pAfter->prev;
                if (pAfter == pHead) break;
            } while (distanceSq < GetLineLight(pAfter)->distanceSq);
            MoveNodeAfter(pNode, pAfter);
        }
        pNode = pNext;
    }
}

}  // namespace

nn::util::Float2 FoliageLodBand::CalcFade(const FoliageCullView& view) const {
    if (enabled != 1) return {0.0f, -1.0f};
    f32 clampedStart = end + -0.01f;
    if (!(start > clampedStart)) clampedStart = start;
    const f32 startSq = clampedStart * clampedStart;
    const f32 scaled = end * 0.46630767f / view.fovyScale;
    const f32 ratio = startSq / std::fma(end, end, -startSq);
    return {scaled * scaled * ratio, ratio};
}

nn::util::Float2 FoliageNearBand::CalcFade(const FoliageCullView& view) const {
    if (enabled != 1) return {0.0f, -1.0f};
    const f32 scaledStart = start * 0.0018518518f;
    const f32 scaledEnd = end * 0.0018518518f;
    const f32 outer = scaledStart < scaledEnd ? scaledEnd : scaledStart;
    const f32 range = (outer + scaledEnd) * (outer - scaledEnd);
    if (range < 1.1920929e-7f) return {0.0f, 0.0f};
    return {1.0f / (view.fovyScale * view.fovyScale * range), scaledEnd * scaledEnd / range};
}

nn::util::Float4 FoliageTurfState::CalcUnk160() const {
    const f32 value = unk3c * GetFoliageGameScene().pRenderScene->unkEf4;
    const f32 fraction = value - std::trunc(value);
    s32 rounded = TruncateToS32(value);
    if (fraction >= 0.5f) {
        rounded = value >= 2147483648.0f ? 0x7fffffff : rounded + 1;
    } else if (fraction <= -0.5f) {
        rounded = value <= -2147483648.0f ? static_cast<s32>(0x80000000u) : rounded - 1;
    }
    return {static_cast<f32>(rounded), unk40, 0.0f, unk34};
}

void FoliageCullContext::UpdateCtxBlocks(FoliageCullView& view, FoliageCtxArg& arg) {
    // the copies' and UboBindless's double buffers swap
    for (s32 i = 0; i < view.ctxBlockCount; ++i) SwapCurrentCopy(view.pCtxBlocks[i]);
    SwapCurrentCopy(bindlessBlock);

    // the update list's objects (both flag bits) that are ready
    for (u32 i = 0; i < objectCount; ++i) {
        FoliageCtxObject* pObject = ppObjects[i];
        if ((~pObject->flags & 3u) != 0) continue;
        if (!pObject->IsReady()) continue;
        pObject->Update(view.index);
    }

    // the stage's parameters and LOD setting (the default one without a stage)
    const FoliageSystem& system = GetFoliageSystem();
    const bool useLodSetting =
        (system.flags & FoliageSystemFlag_LodSetting) != 0 || GetFoliageLodSwitch().useLodSetting != 0;
    FoliageLodSetting defaultLodSetting;
    const FoliageStageParam* pParam = pStage != nullptr ? pStage->pParam : nullptr;
    const FoliageLodSetting* pLod = &defaultLodSetting;
    u8 mossBoost = 0;
    u32 undergrowth8DistCoef = 0;
    if (pParam != nullptr) {
        if (useLodSetting) {
            pLod = agl::utl::GetInheritedValue(pParam, &FoliageStageParam::pLodSetting, &FoliageStageParam::ownLodSetting,
                                               FoliageStageParamTypeId);
        } else {
            pLod = agl::utl::GetInheritedValue(pParam, &FoliageStageParam::pLodSettingHandheld,
                                               &FoliageStageParam::ownLodSettingHandheld, FoliageStageParamTypeId);
        }
        mossBoost = agl::utl::GetInheritedValue(pParam, &FoliageStageParam::mossBoost, &FoliageStageParam::ownMossBoost,
                                                FoliageStageParamTypeId);
        const f32& coef = agl::utl::GetInheritedValue(pParam, &FoliageStageParam::undergrowth8DistCoef,
                                                      &FoliageStageParam::ownUndergrowth8DistCoef, FoliageStageParamTypeId);
        nn::util::CopyMemory(&undergrowth8DistCoef, &coef, 4u);
    }

    // the flags word
    u32 debugValue = arg.specialMode;
    u32 flags = ctxFlags & ~1u;
    if (debugValue != FoliageCtxArgUnset) flags += 1u;
    if (debugValue == FoliageCtxArgUnset) debugValue = 0;
    if (arg.clearFlags != 0) flags &= 0xfffffff5u;
    flags |= static_cast<u32>(arg.flags31) << 5;
    if ((this->flags & FoliageCullFlag::OcclusionOff) != 0) flags = (flags & 0xffffefffu) | 0x10000u;
    if (!useLodSetting) flags |= 0x100u;
    const NamedFlagTable& flagTable = GetNamedFlagTable();
    bool clearFlag17 = false;
    if (const NamedFlagValue* pValue = FindNamedFlagValue(flagTable, FlagClearHash)) {
        clearFlag17 = (pValue->value & 1u) != 0;
    } else if (const NamedFlagObject* pObject = FindNamedFlagObject(flagTable, FlagClearHash)) {
        clearFlag17 = IsNamedFlagObjectSet(*pObject);
    }
    if (!clearFlag17) {
        bool gameDataFlag = false;
        GetGameDataBool(flagTable, &gameDataFlag, FlagClearGameDataHash);
        clearFlag17 = gameDataFlag;
    }
    if (clearFlag17) {
        flags &= 0xfffdffffu;
    } else {
        flags |= 0x20000u;
    }

    // TurfShadowAlpha to the local shadow's caster when it changed
    if (pParam != nullptr) {
        const f32 turfShadowAlpha = agl::utl::GetInheritedValue(pParam, &FoliageStageParam::turfShadowAlpha,
                                                                &FoliageStageParam::ownTurfShadowAlpha, FoliageStageParamTypeId);
        if (turfState.turfShadowAlpha != turfShadowAlpha) {
            turfState.turfShadowAlpha = turfShadowAlpha;
            const FoliageRenderScene* pScene = GetFoliageGameScene().pRenderScene;
            if (pScene != nullptr && pScene->pLocalShadow != nullptr && turfState.localShadowIndex != -1) {
                const FoliageLocalShadow& localShadow = *pScene->pLocalShadow;
                const u32 index = static_cast<u32>(turfState.localShadowIndex);
                FoliageShadowCaster* pCaster = localShadow.pEntries[static_cast<s32>(index < localShadow.entryCount ? index : 0u)].pCaster;
                if (pCaster != nullptr) pCaster->turfShadowAlpha = turfShadowAlpha;
            }
        }
    }

    // the turf band, the near band, the environment value and the leaf parameters
    const u8 flags1c = arg.flags1c;
    FoliageLodBand turfBand;
    turfBand.start = 8.0f;
    turfBand.end = 65.0f;
    if (arg.turfStart == FoliageCtxArgUnset) {
        if (pParam != nullptr) {
            turfBand.start = agl::utl::GetInheritedValue(pParam, &FoliageStageParam::turfStart, &FoliageStageParam::ownTurfStart,
                                                         FoliageStageParamTypeId);
            turfBand.end = 65.0f;
        }
    } else {
        if (arg.turfEnd == FoliageCtxArgUnset) arg.turfEnd = 0;
        nn::util::CopyMemory(&turfBand.start, &arg.turfStart, 4u);
        nn::util::CopyMemory(&turfBand.end, &arg.turfEnd, 4u);
    }
    turfBand.enabled = 1;
    u32 turf1PolyLen = arg.turf1PolyLen;
    if (turf1PolyLen == FoliageCtxArgUnset) {
        const f32& lodTurf1PolyLen = agl::utl::GetInheritedValue(pLod, &FoliageLodSetting::turf1PolyLen,
                                                                 &FoliageLodSetting::ownTurf1PolyLen, FoliageLodSettingTypeId);
        nn::util::CopyMemory(&turf1PolyLen, &lodTurf1PolyLen, 4u);
    }
    FoliageNearBand nearBand;
    nearBand.enabled = 1;
    nearBand.start = 12.0f;
    nearBand.end = 4.0f;
    if (pParam != nullptr && agl::utl::GetInheritedValue(pParam, &FoliageStageParam::stoneBoost, &FoliageStageParam::ownStoneBoost,
                                                         FoliageStageParamTypeId) == 1) {
        nearBand.start = 6.0f;
        nearBand.end = 2.0f;
        nearBand.enabled = 1;
    }
    const f32 envValue = GetFoliageEnvValue();
    u32 leafShadowMargin = 0;
    u32 leafShadowMarginEx = 0;
    u32 impostorTransRate = 0x3f000000u;
    f32 impostorTransRateNoShdw = 0.1f;
    if (pParam != nullptr) {
        const f32& margin = agl::utl::GetInheritedValue(pParam, &FoliageStageParam::leafShadowMargin,
                                                        &FoliageStageParam::ownLeafShadowMargin, FoliageStageParamTypeId);
        nn::util::CopyMemory(&leafShadowMargin, &margin, 4u);
        const f32& marginEx = agl::utl::GetInheritedValue(pParam, &FoliageStageParam::leafShadowMarginEx,
                                                          &FoliageStageParam::ownLeafShadowMarginEx, FoliageStageParamTypeId);
        nn::util::CopyMemory(&leafShadowMarginEx, &marginEx, 4u);
        const f32& transRate = agl::utl::GetInheritedValue(pParam, &FoliageStageParam::impostorTransRate,
                                                           &FoliageStageParam::ownImpostorTransRate, FoliageStageParamTypeId);
        nn::util::CopyMemory(&impostorTransRate, &transRate, 4u);
        impostorTransRateNoShdw = agl::utl::GetInheritedValue(pParam, &FoliageStageParam::impostorTransRateNoShdw,
                                                              &FoliageStageParam::ownImpostorTransRateNoShdw,
                                                              FoliageStageParamTypeId);
    }
    const f32 globalParam9c = mossBoost != 0 ? 30.0f : 22.0f;
    const f32 directionScale2c = mossBoost != 0 ? 0.0023148148f : 0.0034814815f;
    const f32 directionScale28 = mossBoost != 0 ? 0.0046296297f : 0.006361111f;

    // the copies (five, past the count the first)
    nn::util::Float4 wind0 = {0.0f, 0.0f, 0.0f, 0.0f};
    nn::util::Float4 wind1 = {0.0f, 0.0f, 0.0f, 0.0f};
    for (u32 copy = 0; copy < 5; ++copy) {
        agl::UniformBlock& block = view.pCtxBlocks[copy < static_cast<u32>(view.ctxBlockCount) ? copy : 0u];
        const f32 unk034 = view.unk034;

        // the view-projection matrix: the projection's rows times the view matrix
        const nn::util::MatrixRowMajor4x3f& viewMatrix = *view.pViewMatrix;
        const nn::util::MatrixRowMajor4x4f& projection = *view.pProjectionMatrix;
        nn::util::Float4 viewProjection[4];
        for (s32 row = 0; row < 4; ++row) {
            const f32* p = projection.m[row];
            viewProjection[row].x = MultiplyAdd3(0.0f, viewMatrix.m[0][0], p[0], viewMatrix.m[1][0], p[1], viewMatrix.m[2][0], p[2]);
            viewProjection[row].y = MultiplyAdd3(0.0f, viewMatrix.m[0][1], p[0], viewMatrix.m[1][1], p[1], viewMatrix.m[2][1], p[2]);
            viewProjection[row].z = MultiplyAdd3(0.0f, viewMatrix.m[0][2], p[0], viewMatrix.m[1][2], p[1], viewMatrix.m[2][2], p[2]);
            viewProjection[row].w = MultiplyAdd3(p[3], viewMatrix.m[0][3], p[0], viewMatrix.m[1][3], p[1], viewMatrix.m[2][3], p[2]);
        }
        WriteMemberVectors(block, FoliageCtxMember::ViewProjection, viewProjection, 4);
        WriteMemberVectors(block, FoliageCtxMember::Planes, view.planes, 6);
        WriteMemberVectors(block, FoliageCtxMember::CascadePlanes, view.cascadePlanes, 18);
        WriteMemberWord(block, FoliageCtxMember::CopyIndex, 0);

        // the sun's dots with the near, left, bottom and top planes (not negative)
        const nn::util::Float3& sun = view.sunDirection;
        const f32 dot0 = DotFused(view.planes[0].x, view.planes[0].y, view.planes[0].z, sun);
        const f32 dot1 = DotFused(view.planes[1].x, view.planes[1].y, view.planes[1].z, sun);
        const f32 dot4 = DotFused(view.planes[4].x, view.planes[4].y, view.planes[4].z, sun);
        const f32 dot5 = DotFused(view.planes[5].x, view.planes[5].y, view.planes[5].z, sun);
        nn::util::Float4 sunDots;
        sunDots.x = dot0 < 0.0f ? 0.0f : dot0;
        sunDots.y = dot1 < 0.0f ? 0.0f : dot1;
        sunDots.z = dot4 < 0.0f ? 0.0f : dot4;
        sunDots.w = dot5 < 0.0f ? 0.0f : dot5;
        nn::util::CopyMemory(GetMemberData(block, FoliageCtxMember::SunPlaneDots), &sunDots, sizeof(sunDots));
        nn::util::CopyMemory(GetMemberData(block, FoliageCtxMember::Eye), &view.eye, sizeof(view.eye));
        nn::util::CopyMemory(GetMemberData(block, FoliageCtxMember::Unk2), &view.unk01c, sizeof(view.unk01c));
        const nn::util::Float4 one = {1.0f, 1.0f, 1.0f, 1.0f};
        nn::util::CopyMemory(GetMemberData(block, FoliageCtxMember::One), &one, sizeof(one));
        WriteMemberWord(block, FoliageCtxMember::Flags, flags | static_cast<u32>(flags1c) << 18);

        // the wind (the last frame's words without a source)
        const FoliageWindManager* pWind = GetFoliageWindManager();
        if (pWind != nullptr && pWind->pSource != nullptr) {
            wind0 = pWind->pSource->GetWind(0);
            wind1 = pWind->pSource->GetWind(1);
        }
        const nn::util::Float4 wind[2] = {wind0, wind1};
        WriteMemberVectors(block, FoliageCtxMember::Wind, wind, 2);

        // the global parameters
        FoliageGlobalParam param;
        u32 globalParam14 = arg.globalParam14;
        if (globalParam14 == FoliageCtxArgUnset) {
            f32 value = 0.0f;
            if (const NamedFlagValue* pValue = FindNamedFlagValue(flagTable, GlobalParam14Hash)) {
                if (pValue->value == 1) value = 1.0f;
            } else if (const NamedFlagObject* pObject = FindNamedFlagObject(flagTable, GlobalParam14Hash)) {
                if (IsNamedFlagObjectSet(*pObject)) value = 1.0f;
            }
            nn::util::CopyMemory(&globalParam14, &value, 4u);
        }
        f32 gridSize = 4.0f;
        if (pParam != nullptr) {
            gridSize = agl::utl::GetInheritedValue(pParam, &FoliageStageParam::gridSize, &FoliageStageParam::ownGridSize,
                                                   FoliageStageParamTypeId);
        }
        FoliageLodBand undergrowthBand;
        undergrowthBand.start = agl::utl::GetInheritedValue(pLod, &FoliageLodSetting::distUndergrowth0,
                                                            &FoliageLodSetting::ownDistUndergrowth0, FoliageLodSettingTypeId);
        undergrowthBand.end = agl::utl::GetInheritedValue(pLod, &FoliageLodSetting::distUndergrowth1,
                                                          &FoliageLodSetting::ownDistUndergrowth1, FoliageLodSettingTypeId);
        undergrowthBand.enabled = 1;
        f32 frostEmissionRate = 0.333f;
        if (pParam != nullptr) {
            frostEmissionRate = agl::utl::GetInheritedValue(pParam, &FoliageStageParam::frostEmissionRate,
                                                            &FoliageStageParam::ownFrostEmissionRate, FoliageStageParamTypeId);
        }
        const f32 stepPow0 = std::pow(0.866f, stepRate);
        const f32 stepPow1 = std::pow(0.99f, stepRate);
        const f32 globalParam7c = (arg.overrideDistances & 1u) != 0 ? arg.globalParam7c : 100.0f;
        const FoliageLodBands& lodBands = GetFoliageLodBands();
        const f32 fovyScale = view.fovyScale < FovyScaleMin ? FovyScaleMin : view.fovyScale;

        param.turfEndScale = CalcBandEndScale(turfBand.end, view.fovyScale);
        param.band1EndScale = CalcBandEndScale(lodBands.band1.end, view.fovyScale);
        param.gridSize = gridSize;
        param.frostEmissionRate = frostEmissionRate;
        param.envValue = envValue;
        param.unk014 = globalParam14;
        param.stepFade = 1.0f - stepPow0;
        param.stepFade2 = stepPow1;
        param.unk020 = unk034;
        param.unk028 = unk034 * directionScale28;
        param.unk02c = unk034 * directionScale2c;
        param.unk030 = unk0348;
        param.unk040.x = (unk036c.x + unk0354.x) * 0.5f;
        param.unk040.y = (unk036c.y + unk0354.y) * 0.5f;
        param.unk040.z = (unk036c.z + unk0354.z) * 0.5f;
        param.unk050.x = (unk0378.x + unk0360.x) * 0.5f;
        param.unk050.y = (unk0378.y + unk0360.y) * 0.5f;
        param.unk050.z = (unk0378.z + unk0360.z) * 0.5f;
        param.unk060 = unk0354;
        param.unk06c = fovyScale * (0.0018518518f * unk011c);
        param.unk070 = unk0360;
        param.unk07c = globalParam7c;
        param.unk080 = unk036c;
        param.unk08c = CalcBandEndScale(undergrowthBand.end, view.fovyScale);
        param.unk090 = unk0378;
        param.unk09c = globalParam9c;

        // the placement types' band values (defaults for zeros)
        const FoliageGridRecord& grid3 = pScene->grids[3];
        f32 unk0a8 = grid3.unk18;
        f32 unk0ac = grid3.unk1c;
        if (unk0a8 == 0.0f && grid3.unk1c == 0.0f) {
            unk0a8 = 0.28f;
            unk0ac = 0.28f;
        }
        f32 unk0b0 = grid3.unk20;
        f32 unk0b4 = grid3.unk24;
        f32 unk0b8 = grid3.unk28;
        f32 unk0bc = grid3.unk2c;
        const bool unk0b8Unset = grid3.unk2c == 0.0f && unk0b8 == 0.0f;
        if (unk0b0 == 0.0f && unk0b4 == 0.0f) {
            unk0b0 = 0.5f;
            unk0b4 = 0.2f;
        }
        if (unk0b8Unset) {
            unk0b8 = 0.2f;
            unk0bc = 0.2f;
        }
        f32 turfDensity = 50.0f;
        f32 turfMinBlades = 0.0f;
        if (pParam != nullptr) {
            turfDensity = agl::utl::GetInheritedValue(pParam, &FoliageStageParam::turfDensity, &FoliageStageParam::ownTurfDensity,
                                                      FoliageStageParamTypeId);
            const s32 minBlades = agl::utl::GetInheritedValue(pParam, &FoliageStageParam::turfMinBlades,
                                                              &FoliageStageParam::ownTurfMinBlades, FoliageStageParamTypeId);
            turfMinBlades = (static_cast<f32>(minBlades) + 0.0001f) / turfDensity;
        }
        param.turfDensity = turfDensity;
        param.unk0a8 = unk0a8;
        param.unk0ac = unk0ac;
        param.unk0b0 = unk0b0;
        param.unk0b4 = unk0b4;
        param.unk0b8 = unk0b8;
        param.unk0bc = unk0bc;
        param.turfDensityInverse = 200.0f / turfDensity;
        param.turfMinBlades = turfMinBlades;
        param.turf1PolyLen = turf1PolyLen;
        param.unk0cc = fovyScale * 0.0037037036f;
        param.direction = view.direction;
        param.leafShadowMargin = leafShadowMargin;
        u32 turfFarPow = arg.turfFarPow;
        if (turfFarPow == FoliageCtxArgUnset) {
            turfFarPow = 0x3f800000u;
            if (pParam != nullptr) {
                const f32& farPow = agl::utl::GetInheritedValue(pParam, &FoliageStageParam::turfFarPow,
                                                                &FoliageStageParam::ownTurfFarPow, FoliageStageParamTypeId);
                nn::util::CopyMemory(&turfFarPow, &farPow, 4u);
            }
        }
        param.turfFarPow = turfFarPow;
        if (pParam != nullptr) {
            const f32& roughness = agl::utl::GetInheritedValue(pParam, &FoliageStageParam::turfRoughness,
                                                               &FoliageStageParam::ownTurfRoughness, FoliageStageParamTypeId);
            nn::util::CopyMemory(&param.turfRoughness, &roughness, 4u);
        }
        param.nearBand = nearBand.CalcFade(view);
        param.turfBand = turfBand.CalcFade(view);
        param.lodBand2 = lodBands.band2.CalcFade(view);
        param.undergrowthBand = undergrowthBand.CalcFade(view);
        param.lodBand0 = lodBands.band0.CalcFade(view);
        param.unk110 = unk0384;
        param.unk11c = unk039c * unk039c;
        param.unk120 = unk0390;
        param.unk130 = fovyScale * 0.014814815f;
        param.unk134 = fovyScale * 0.005555555f;
        param.undergrowth8DistCoef = undergrowth8DistCoef;
        param.leafShadowMarginEx = leafShadowMarginEx;
        const FoliageGridRecord& grid4 = pScene->grids[4];
        f32 unk140 = grid4.unk18;
        f32 unk144 = grid4.unk1c;
        if (unk144 == 0.0f && unk140 == 0.0f) {
            unk140 = 0.02f;
            unk144 = 0.1f;
        }
        param.unk140 = unk140;
        param.unk144 = unk144;
        param.lodBand1 = lodBands.band1.CalcFade(view);
        param.sunDirection = view.sunDirection;
        param.debugValue = debugValue;
        param.unk160 = turfState.CalcUnk160();

        // the LowTree / Ornament distances: the LOD setting's, the argument's, then the system's LOD flags
        f32 distOrnament = agl::utl::GetInheritedValue(pLod, &FoliageLodSetting::distOrnament, &FoliageLodSetting::ownDistOrnament,
                                                       FoliageLodSettingTypeId);
        f32 distShootLeaf = agl::utl::GetInheritedValue(pLod, &FoliageLodSetting::distLowTreeShootLeaf,
                                                        &FoliageLodSetting::ownDistLowTreeShootLeaf, FoliageLodSettingTypeId);
        f32 distLowTree = agl::utl::GetInheritedValue(pLod, &FoliageLodSetting::distLowTree, &FoliageLodSetting::ownDistLowTree,
                                                      FoliageLodSettingTypeId);
        f32 distShadow = agl::utl::GetInheritedValue(pLod, &FoliageLodSetting::distLowTreeShadow,
                                                     &FoliageLodSetting::ownDistLowTreeShadow, FoliageLodSettingTypeId);
        const f32 range01 = agl::utl::GetInheritedValue(pLod, &FoliageLodSetting::rangeLowTree01,
                                                        &FoliageLodSetting::ownRangeLowTree01, FoliageLodSettingTypeId);
        const f32 range12 = agl::utl::GetInheritedValue(pLod, &FoliageLodSetting::rangeLowTree12,
                                                        &FoliageLodSetting::ownRangeLowTree12, FoliageLodSettingTypeId);
        if ((arg.overrideDistances & 1u) != 0) {
            distOrnament = arg.distOrnament;
            distShootLeaf = arg.distLowTreeShootLeaf;
            distLowTree = arg.distLowTree;
        }
        const u64 lodFlags = system.lodFlags;
        const bool ornamentOn = (lodFlags & FoliageSystemLodFlag::OrnamentOn) != 0 || arg.forceFarBands != 0;
        if (ornamentOn) {
            if ((lodFlags & FoliageSystemLodFlag::OrnamentFar) == 0) distOrnament = 10000.0f;
        } else if ((lodFlags & FoliageSystemLodFlag::OrnamentFar) != 0) {
            distOrnament = 0.0f;
        }
        const bool lowTreeOn = (lodFlags & FoliageSystemLodFlag::LowTreeOn) != 0 || arg.forceFarBands != 0;
        if (lowTreeOn) {
            if ((lodFlags & (FoliageSystemLodFlag::LowTreeNear | FoliageSystemLodFlag::LowTreeFar)) == 0) {
                distShootLeaf = 10000.0f;
            } else if ((lodFlags & FoliageSystemLodFlag::LowTreeNear) == 0) {
                distShootLeaf = distLowTree;
            } else {
                distShadow = 10000.0f;
                distLowTree = 10000.0f;
            }
        } else if ((lodFlags & FoliageSystemLodFlag::LowTreeNear) != 0) {
            distShootLeaf = 0.0f;
            if ((lodFlags & FoliageSystemLodFlag::LowTreeFar) == 0) {
                distShadow = 10000.0f;
                distLowTree = 10000.0f;
            }
        } else if ((lodFlags & FoliageSystemLodFlag::LowTreeFar) != 0) {
            distShadow = 0.0f;
            distLowTree = 0.0f;
            distShootLeaf = 0.0f;
        }
        const f32 minFar = distShootLeaf + 0.01f;
        if (!(distLowTree > minFar)) distLowTree = minFar;
        param.distOrnament = distOrnament;
        param.distLowTreeShootLeaf = distShootLeaf;
        param.distLowTree = distLowTree;
        param.distLowTreeShadow = distShadow > minFar ? distShadow : minFar;
        param.rangeLowTree01 = range01;
        param.rangeLowTree12 = range12;
        param.impostorTransRate = impostorTransRate;
        param.impostorTransRateNoShdw = impostorTransRateNoShdw;
        WriteMemberWord(block, FoliageCtxMember::FrameCount, frameCount);
        WriteMemberFloat(block, FoliageCtxMember::StepRate, stepRate);

        const FoliageGridRecord& grid5 = pScene->grids[5];
        param.unk190[0] = grid5.unk20;
        param.unk190[1] = grid5.unk24;
        param.unk190[2] = grid5.unk28;
        param.unk190[3] = grid5.unk2c;
        param.unk1a0[0] = view.unk3ec[0];
        param.unk1a0[1] = view.unk3ec[1];
        param.unk1a0[2] = view.unk3ec[2];
        param.unk1a0[3] = {view.unk44c.x, view.unk44c.y, view.unk44c.z, view.unk464};
        param.unk1a0[4] = view.unk3ec[3];
        param.unk1a0[5] = view.unk3ec[4];
        param.unk1a0[6] = view.unk3ec[5];
        param.unk1a0[7] = {view.unk458.x, view.unk458.y, view.unk458.z, view.unk468};

        // the nearest visible point lights (the list sorted by distance in place)
        nn::os::LockMutex(&pointLightMutex);
        FoliagePointLightList& pointList = pointLights[pointLightListIndex < 2 ? pointLightListIndex : 0u];
        for (sead::ListNode* pNode = pointList.head.next; pNode != &pointList.head; pNode = pNode->next) {
            FoliagePointLight& light = *GetPointLight(pNode);
            const f32 dx = light.position.x - view.eye.x;
            const f32 dy = light.position.y - view.eye.y;
            const f32 dz = light.position.z - view.eye.z;
            light.distanceSq = LengthSqFused(dx, dy, dz);
        }
        SortPointLights(pointList);
        u32 pointLightCount = 0;
        for (sead::ListNode* pNode = pointList.head.next; pNode != &pointList.head; pNode = pNode->next) {
            if (pointLightCount >= FoliagePointLightMax) break;
            const FoliagePointLight& light = *GetPointLight(pNode);
            if (!IsLightVisible(view, light.position, light.radius)) continue;
            const f32 radiusScale = light.radius * 0.1f;
            const f32 clamped = radiusScale > 1.0f ? 1.0f : radiusScale;
            const f32 quantized = 0.0f <= radiusScale ? clamped * 65535.0f : 0.0f;
            FoliagePointLightEntry& entry = param.pointLights[pointLightCount];
            entry.position = light.position;
            entry.flags = static_cast<u32>(light.flag0) | static_cast<u32>(light.flag1) << 1 |
                          static_cast<u32>(light.flag2) << 2 | static_cast<u32>(static_cast<s32>(quantized)) << 16;
            ++pointLightCount;
        }
        nn::os::UnlockMutex(&pointLightMutex);

        // the nearest visible line lights
        nn::os::LockMutex(&lineLightMutex);
        FoliageLineLightList& lineList = lineLights[lineLightListIndex < 2 ? lineLightListIndex : 0u];
        for (sead::ListNode* pNode = lineList.head.next; pNode != &lineList.head; pNode = pNode->next) {
            FoliageLineLight& light = *GetLineLight(pNode);
            const f32 dx = light.start.x - view.eye.x;
            const f32 dy = light.start.y - view.eye.y;
            const f32 dz = light.start.z - view.eye.z;
            light.distanceSq = LengthSqFused(dx, dy, dz);
        }
        SortLineLights(lineList);
        u32 lineLightCount = 0;
        u32 lineLightMask = 0;
        for (sead::ListNode* pNode = lineList.head.next; pNode != &lineList.head; pNode = pNode->next) {
            if (lineLightCount >= FoliageLineLightMax) break;
            const FoliageLineLight& light = *GetLineLight(pNode);
            nn::util::Float3 centre;
            centre.x = (light.end.x + light.start.x) * 0.5f;
            centre.y = (light.end.y + light.start.y) * 0.5f;
            centre.z = (light.end.z + light.start.z) * 0.5f;
            const f32 lx = light.start.x - light.end.x;
            const f32 ly = light.start.y - light.end.y;
            const f32 lz = light.start.z - light.end.z;
            const f32 length = std::sqrt(LengthSqFused(lx, ly, lz));
            if (!IsLightVisible(view, centre, std::fma(length, 0.5f, light.radius))) continue;
            FoliageLineLightEntry& entry = param.lineLights[lineLightCount];
            entry.start = light.start;
            entry.radius = light.radius;
            entry.end = light.end;
            entry.length = (light.negateLength & 1u) != 0 ? -length : length;
            if ((light.maskBit & 1u) != 0) lineLightMask |= 1u << lineLightCount;
            ++lineLightCount;
        }
        param.pointLightCount = pointLightCount;
        param.lineLightCount = lineLightCount;
        param.lineLightMask = lineLightMask;
        nn::os::UnlockMutex(&lineLightMutex);

        WriteMemberVectors(block, FoliageCtxMember::GlobalParam, reinterpret_cast<const nn::util::Float4*>(&param),
                           sizeof(param) / sizeof(nn::util::Float4));
        WriteMemberWord(block, FoliageCtxMember::CopyIndex, copy);

        // the prefix sums of the units' and cells' 32-wide subgroups per placement type
        const FoliageUnitRecord& dynamicLowTree = pScene->units[0][0];
        const FoliageUnitRecord& dynamicOrnament = pScene->units[0][1];
        const FoliageUnitRecord& fileLowTree = pScene->units[1][0];
        const FoliageUnitRecord& fileOrnament = pScene->units[1][1];
        u32 subgroups[10];
        subgroups[0] = dynamicLowTree.IsFilled() ? (dynamicLowTree.unitCount + 0x1fu) >> 5 : 0u;
        subgroups[1] = dynamicOrnament.IsFilled() ? (dynamicOrnament.unitCount + 0x1fu) >> 5 : 0u;
        subgroups[2] = fileLowTree.IsFilled() ? (fileLowTree.unitCount + 0x1fu) >> 5 : 0u;
        subgroups[3] = fileOrnament.IsFilled() ? (fileOrnament.unitCount + 0x1fu) >> 5 : 0u;
        subgroups[4] = (pScene->grids[0].loaded & 1u) != 0 ? (pScene->grids[0].cellCount + 0x1fu) >> 5 : 0u;
        for (s32 grid = 1; grid < 6; ++grid) {
            subgroups[4 + grid] = pScene->grids[grid].loaded == 1 ? (pScene->grids[grid].cellCount + 0x1fu) >> 5 : 0u;
        }
        u8* pSums = GetMemberData(block, FoliageCtxMember::SubgroupsPerType);
        const usize sumStride = static_cast<usize>(GetMemberStride(block, FoliageCtxMember::SubgroupsPerType)) * 4u;
        u32 sum = 0;
        for (s32 i = 0; i < 10; ++i) {
            sum += subgroups[i];
            nn::util::CopyMemory(pSums + sumStride * static_cast<usize>(i), &sum, 4u);
        }
        FlushCurrentCopy(block);
    }

    // UboBindless: the GPU addresses of the scene's placement blocks
    FoliageBindlessData& bindless = *reinterpret_cast<FoliageBindlessData*>(bindlessBlock.GetCpuAddress());
    for (s32 set = 0; set < 2; ++set) {
        for (s32 kind = 0; kind < 2; ++kind) {
            const FoliageUnitRecord& record = pScene->units[set][kind];
            if (!record.IsFilled()) continue;
            bindless.unitHeaders[set][kind].address = record.GetCurrentHeader().GetCurrentGpuAddress();
            const StorageBlockList& lists = record.pLists[static_cast<s32>(record.currentIndex < record.listCount ? record.currentIndex : 0u)];
            bindless.unitLists[set][kind].address = lists.GetCurrentBlock().GetCurrentGpuAddress();
            const StorageBlockList& drawList = kind == 0 ? pScene->drawListLowTree.blocks : pScene->drawListOrnament.blocks;
            bindless.drawLists[set][kind].address = drawList.GetCurrentBlock().GetCurrentGpuAddress();
        }
    }
    for (s32 grid = 0; grid < 6; ++grid) {
        const FoliageGridRecord& record = pScene->grids[grid];
        if (record.loaded != 1) continue;
        bindless.gridHeaders[grid].address = record.unitPlacement.GetCurrentGpuAddress();
        bindless.gridDrawLists[grid].address = record.drawList.blocks.GetCurrentBlock().GetCurrentGpuAddress();
    }
    FlushCurrentCopy(bindlessBlock);
}

// ---- The engine's (weak defaults: the integration defines them) ----

__attribute__((weak)) const FoliageSystem& GetFoliageSystem() {
    static const FoliageSystem s_System{};
    return s_System;
}
__attribute__((weak)) const FoliageFluidTexture& GetFoliageFluidTexture() {
    static const FoliageFluidTexture s_Texture{};
    return s_Texture;
}
__attribute__((weak)) const FoliageDefaultTextures& GetFoliageDefaultTextures() {
    static const FoliageDefaultTextures s_Textures{};
    return s_Textures;
}
__attribute__((weak)) const SceneDepthResources& GetSceneDepthResources() {
    static const SceneDepthResources s_Resources{};
    return s_Resources;
}
__attribute__((weak)) const NamedFlagTable& GetNamedFlagTable() {
    static const NamedFlagTable table;
    return table;
}
__attribute__((weak)) const FoliageLodSwitch& GetFoliageLodSwitch() {
    static const FoliageLodSwitch lodSwitch;
    return lodSwitch;
}
__attribute__((weak)) const FoliageLodBands& GetFoliageLodBands() {
    static const FoliageLodBands bands;
    return bands;
}
__attribute__((weak)) const FoliageGameScene& GetFoliageGameScene() {
    static FoliageRenderScene renderScene;
    static FoliageGameScene scene{{}, &renderScene};
    return scene;
}
__attribute__((weak)) const FoliageWindManager* GetFoliageWindManager() {
    return nullptr;
}
__attribute__((weak)) const FoliageEnvValues* GetFoliageEnvValues() {
    return nullptr;
}
__attribute__((weak)) const f32* GetEnvValue(const void* pValue) {
    return static_cast<const f32*>(pValue);
}
__attribute__((weak)) u64 GetCurrentEnvValueKey() {
    return 0;
}
__attribute__((weak)) const void* FindEnvValue(const u64*) {
    return nullptr;
}
__attribute__((weak)) bool GetGameDataBool(const NamedFlagTable&, bool* pOut, u32) {
    *pOut = false;
    return false;
}
__attribute__((weak)) bool FoliageCtxObject::IsReady() const {
    return true;
}
__attribute__((weak)) void FoliageCtxObject::Update(u32) {}
__attribute__((weak)) const nn::util::Float4& FoliageWindSource::GetWind(s32 index) const {
    return GetOwnWind(index);
}
__attribute__((weak)) const TiledCacheSettings& GetTiledCacheSettings() {
    static const TiledCacheSettings s_Settings{};
    return s_Settings;
}
__attribute__((weak)) void BindMeshDrawRecord(agl::JobHolder&, const MeshDrawRecord&) {}
__attribute__((weak)) void BindMeshDrawSettings(agl::JobHolder&, const MeshDrawRecord&, const FoliageMeshDrawSettings*) {}

FoliageTaskBlockLayout CalcFoliageTaskBlockLayout(u32 n, s32 sWords, s32 bBytes, bool strideCol3) {
    FoliageTaskBlockLayout out{};
    u32 idx = 0u;
    ForEachFoliageTaskBlockMember(n, sWords, bBytes, strideCol3, [&](u32 count, u32 words, u8 type, u32 align) {
        out.size = (out.size + align - 1u) & (0u - align);
        out.members[idx++] = {out.size, type};
        out.size += words * count * 4u;
        if (idx == FoliageTaskBlockMemberCount) out.size = (out.size + 0x3fu) & ~0x3fu;
    });
    return out;
}

bool ParseFoliagePlacementHeader(const u8* pFile, usize fileSize, FoliagePlacementHeader& out) {
    out = {};
    if (!pFile || fileSize < 0x10u) return false;
    nn::util::CopyMemory(&out.kindCount, pFile + 0u, 4u);
    nn::util::CopyMemory(&out.instanceCount, pFile + 4u, 4u);
    nn::util::CopyMemory(&out.version, pFile + 8u, 4u);
    if (out.version >= 2u) {
        if (fileSize < 0x20u) return false;
        nn::util::CopyMemory(&out.bBytes, pFile + 0x10u, 4u);
        nn::util::CopyMemory(&out.sWords, pFile + 0x14u, 4u);
        out.payloadOffset = 0x20u;
    } else {
        out.bBytes = 1u;
        out.sWords = 1u;
        out.payloadOffset = 0x10u;
    }
    return true;
}

void InitFoliageTaskBlock(const FoliageTaskBlockLayout& layout, bool strideCol3, u32 n, s32 sWords, s32 bBytes,
                          bool isDynamic, u8* pOutData) {
    const auto write = [&](u32 member, u32 index, u32 value) {
        const u32 stride = agl::GetMemberTypeStride(layout.members[member].type, strideCol3);
        nn::util::CopyMemory(pOutData + layout.members[member].offset + static_cast<usize>(index * stride) * 4u, &value, 4u);
    };
    write(0, 0, 0u);
    write(1, 0, 0u);
    write(2, 0, 0x200u);
    write(3, 0, n);
    write(4, 0, static_cast<u32>(sWords));
    write(4, 1, static_cast<u32>(bBytes));
    if (!isDynamic) return;
    for (u32 i = 0; i < 0x200u; i++) write(5, i, i);
}

void FillFoliageTaskBlock(const u8* pFile,
                          const FoliagePlacementHeader& header,
                          const FoliageTaskBlockLayout& layout,
                          bool strideCol3,
                          const FoliageParamIdMap& paramMap,
                          u8* pOutData) {
    if (!pFile || !pOutData) return;

    auto memberStride = [&](u32 m) -> u32 {
        const u8 type = layout.members[m].type;
        return agl::GetMemberTypeStride(type, strideCol3);
    };
    auto writeU32 = [](u8* pDst, u32 v) { nn::util::CopyMemory(pDst, &v, 4u); };
    auto writeWordsStrided = [&](u32 member, const u8* pSrc, u32 wordCount) {
        u8* pDst = pOutData + layout.members[member].offset;
        const u32 stride = memberStride(member);
        if (wordCount == 1u || stride == 1u) {
            nn::util::CopyMemory(pDst, pSrc, static_cast<usize>(wordCount) * 4u);
        } else {
            for (u32 i = 0; i < wordCount; ++i) {
                nn::util::CopyMemory(pDst, pSrc + static_cast<usize>(i) * 4u, 4u);
                pDst += static_cast<usize>(stride) * 4u;
            }
        }
    };

    const bool v2 = header.version >= 2u;
    writeU32(pOutData + layout.members[1].offset, v2 ? 1u : 0u);
    writeU32(pOutData + layout.members[0].offset, header.instanceCount);

    const u8* pSrc = pFile + header.payloadOffset;
    if (header.kindCount != 0u) {
        const u32 names = (header.kindCount - 1u < 0x1ffu ? header.kindCount - 1u : 0x1ffu) + 1u;
        const u32 s5 = memberStride(5u);
        for (u32 i = 0; i < names; ++i) {
            const char* pName = reinterpret_cast<const char*>(pSrc + 1);
            const s32 id = paramMap.LookupByPath(pName);
            pSrc += 0x100u;
            const u32 value = id < 0 ? 0u : static_cast<u32>(id);
            writeU32(pOutData + layout.members[5].offset + static_cast<usize>(i * s5) * 4u, value);
        }
    }

    const usize recordBytes = static_cast<usize>(header.instanceCount) << 6;
    nn::util::CopyMemory(pOutData + layout.members[6].offset, pSrc, recordBytes);
    if (v2) {
        pSrc += recordBytes;
        if (header.instanceCount != 0u) {
            writeWordsStrided(7u, pSrc, header.instanceCount);
        }
        pSrc += static_cast<usize>(header.instanceCount) << 2;
        if (header.sWords != 0u) {
            writeWordsStrided(8u, pSrc, header.sWords);
            pSrc += static_cast<usize>(header.sWords) << 2;
        }
        if (header.bBytes != 0u) {
            const u32 words = ((header.bBytes - 1u) >> 2) + 1u;
            writeWordsStrided(9u, pSrc, words);
        }
    }
}

const char* GetFoliagePlacementKindName(u32 kind) {
    if (kind == 0u) return "LowTree";
    if (kind == 1u) return "Ornament";
    return "";
}

usize FormatFoliageUnitPlacementPath(u32 kind, const char* pFolder, const char* pBanc, char* pOut, usize outCapacity) {
    if (!pOut || outCapacity == 0u) return 0u;
    const usize limit = outCapacity - 1u < 0xffu ? outCapacity - 1u : 0xffu;
    usize pos = 0u;
    auto append = [&](const char* pStr) {
        if (!pStr) return;
        for (; *pStr != '\0' && pos < limit; ++pStr) pOut[pos++] = *pStr;
    };
    append("Foliage/Placement/");
    append(pFolder);
    append("/");
    append(pBanc);
    append(".");
    append(GetFoliagePlacementKindName(kind));
    append(".flnt");
    pOut[pos] = '\0';
    return pos;
}

__attribute__((weak)) void RequestResourceLoad(ResourceLoadHandle&, const char*, const char*) {}

void LoadFoliageUnitPlacementFile(FoliageUnitRecord& record, ResourceLoadHandle& handle, const char* pFolder,
                                  const char* pBanc) {
    if (record.enabled == 0) return;
    record.flags &= static_cast<u8>(~1u);
    char path[0x100];
    FormatFoliageUnitPlacementPath(record.kind, pFolder, pBanc, path, sizeof(path));
    char label[0x100];
    std::snprintf(label, sizeof(label), "Foliage:%s(%s)", GetFoliagePlacementKindName(record.kind), pBanc);

    if ((handle.state & ResourceLoadHandle::State_Pending) != 0) {
        handle.status = ResourceLoadHandle::Status_Busy;
        return;
    }
    handle.status = 0;
    handle.state = static_cast<u8>((handle.state & ~ResourceLoadHandle::StateMask) | ResourceLoadHandle::State_Pending);
    handle.isRequested = 1;
    RequestResourceLoad(handle, path, label);
}

}  // namespace gsys
