#include "gsys/gsys_Foliage.h"

#include <cstring>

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

s32 FoliageParamIdMap::Find(u32 key) const {
    if (key == 0 || !pSlots || capacity == 0) return -1;
    const u32 start = key % capacity;
    u32 i = start;
    do {
        const u32 k = pSlots[i].key;
        if (k == key) return static_cast<s32>(pSlots[i].value);
        if (k == 0) return -1;
        i = NextProbeSlot(i, capacity);
    } while (i != start);
    return -1;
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

bool IsSpecialMode(u32 specialMode) {
    return specialMode != FoliageSpecialModeOff;
}

// The view's environment block: written by its first bind in the frame, then bound as Env
void BindEnv(agl::JobHolder& holder, const agl::ShaderProgram& program, const FoliageRenderPipeline& pipeline) {
    EnvUniformBlock& env = *pipeline.pEnvBlocks;
    const u32 claimed = __atomic_fetch_or(&env.writeClaimed, 1u, __ATOMIC_RELAXED);
    if (claimed == 0) WriteEnvUniformBlock(pipeline, 0);
    BindUniformBlockByName(holder, program, "Env", 0, env.block, 0);
}

// The leaf meshes' textures: the fluid velocity, the height map, the two projection shadows
void BindLeafTextures(agl::JobHolder& holder, const agl::ShaderProgram& program, const agl::TextureSampler& fluid,
                      const agl::TextureSampler& heightMap, const SceneDepthResources& depth) {
    program.BindTextureSampler(holder, 0, fluid);
    program.BindTextureSampler(holder, 3, heightMap);
    program.BindTextureSampler(holder, 1, depth.GetProjectionShadowTexture0());
    program.BindTextureSampler(holder, 2, depth.GetProjectionShadowTexture1());
}

// A unit kind's placement headers: the placement files' and the dynamic units', when filled
void BindUnitPlacements(agl::JobHolder& holder, const agl::ShaderProgram& program, const FoliageScene& scene, u32 kind) {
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
void DispatchIndirect(agl::JobHolder& holder, const StorageBlockList& list, u64 recordOffset) {
    const u64 address = list.GetCurrentBlock().GetCurrentGpuAddress();
    holder.commandBuffer.DispatchIndirect(address + recordOffset);
}

// The list's current block flushed for the dispatch that reads it, then the dispatch
void FlushAndDispatchIndirect(agl::JobHolder& holder, const StorageBlockList& list) {
    list.GetCurrentBlock().FlushForRead(holder, 0);
    DispatchIndirect(holder, list, 0);
}

const agl::TextureSampler& GetFluidTexture(bool valid) {
    if (valid) return GetFoliageFluidTexture().pOwner->velocity;
    return *GetFoliageDefaultTextures().pTexture;
}

}  // namespace

void FoliageCullContext::DispatchUnifiedDrawList(agl::JobHolder& holder, bool includeGrids) {
    const FoliageSystem& system = GetFoliageSystem();
    if (system.flags141 & 1u) return;
    if (system.flags & FoliageSystemFlag::DrawListsOff) return;
    VegetationManager& manager = *system.pManager;
    const FoliageScene& scene = *pScene;
    if (!(__atomic_load_n(&scene.state, __ATOMIC_ACQUIRE) & FoliageSceneState::Ready)) return;

    FoliageGatherQuery* pQuery = gatherQueries.Pop();
    if (pQuery != nullptr) gatherQueriesTaken.PushBack(pQuery);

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
    program.Activate(holder);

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
    const SceneDepthResources& depth = GetSceneDepthResources();
    if (vfcBits == FoliageCullFlag::DrawListVfcOn) {
        BindStorageBlockByName(holder, program, "AglOcclusionDepthData", depth.GetOcclusionDepthData(), "BancDrawList");
    }
    if (projShadowCulling & 1u) {
        program.BindTextureSampler(holder, 0, depth.GetProjectionShadowTexture0());
        program.BindTextureSampler(holder, 1, depth.GetProjectionShadowTexture1());
    }
    if (pQuery != nullptr) {
        StorageBlockList queryList;
        queryList.unk08 = pQuery->unk18;
        queryList.bufferCount = pQuery->bufferCount;
        queryList.currentIndex = pQuery->currentIndex;
        queryList.blockCount = pQuery->blockCount;
        queryList.pBlocks = pQuery->pBlocks;
        BindStorageBlockListByName(holder, program, "SsboGatherQuery", queryList, 0);
    }
    holder.commandBuffer.Dispatch(static_cast<s32>(((subgroupCount - 1u) >> 2) + 1u), 1, 1);
}

void FoliageCullContext::DispatchImpostorMeshes(agl::JobHolder& holder, const FoliageRenderPipeline& pipeline,
                                                u32 isDepthShadow) const {
    const agl::TextureSampler& fluid = GetFluidTexture((GetFoliageFluidTexture().flags & 1u) != 0);
    const u32 shadow = isDepthShadow & 1u;
    const agl::TextureSampler& heightMap = *pipeline.pHeightMap;
    const FoliageSystem& system = GetFoliageSystem();
    VegetationManager& manager = *system.pManager;
    const FoliageMeshObjects& objects = *pMeshObjects;
    const FoliageMeshPlacementSet& placements = objects.placements[shadow];

    for (u32 kind = 0; kind < 2; kind++) {
        if (kind == 0 && (system.flags & FoliageSystemFlag::LowTreeImpostorOff)) continue;
        if (kind == 1 && (system.flags & FoliageSystemFlag::OrnamentOff)) continue;
        const FoliageScene& scene = *pScene;
        const StorageBlockList& drawList = kind == 0 ? scene.drawListLowTree : scene.drawListOrnament;
        drawList.GetCurrentBlock().FlushForRead(holder, 0);
        if (!scene.HasUnits(kind)) continue;

        const agl::ShaderProgramVariations& variations =
            *system.pShaderTable->GetProgram(FoliageProgram::MeshImpostor).pVariations;
        if (kind == 1) {
            // Ornament: FOLIAGE_TYPE 0, VFC_TYPE 0
            u32 index = shadow ? variations.GetOptionStride(2) : 0u;                   // IS_DEPTH_SHADOW
            index += IsSpecialMode(specialMode) ? variations.GetOptionStride(4) : 0u;  // SPECIAL
            const agl::ShaderProgram& program = *variations.GetVariation(index);
            program.Activate(holder);
            program.BindTextureSampler(holder, 0, fluid);
            program.BindTextureSampler(holder, 1, heightMap);
            BindEnv(holder, program, pipeline);
            BindUniformBlockByName(holder, program, "UboCtx", 1, *pViews->pCtxBlocks, 0);
            BindUniformBlockByName(holder, program, "UboShootLeafParam", 2, manager.shootLeafParam, 0);
            BindStorageBlockByName(holder, program, "SsboNodeTree", manager.nodeTree, nullptr);
            BindStorageBlockListByName(holder, program, "SsboUnitPlacement_DrawList", scene.drawListOrnament, 0);
            BindUnitPlacements(holder, program, scene, 1);
            BindStorageBlockListByName(holder, program, "SsboImpostorTransState_ShootLeaf",
                                       shadow ? scene.transStateShootLeafOrnamentShadow : scene.transStateShootLeafOrnament,
                                       0);
            BindStorageBlockByName(holder, program, "SsboMeshPlacement_ShootLeaf", placements.shootLeafOrnament, nullptr);
        } else {
            // LowTree: VFC_TYPE when the stage does not disable it, the impostor culling is on, this is not the depth
            // shadow and the occlusion is not off
            u32 vfoc = 1;
            if (pStage != nullptr && pStage->pParam != nullptr) {
                vfoc = agl::utl::GetInheritedValue(pStage->pParam, &FoliageStageParam::disableVfocImpostor,
                                                   &FoliageStageParam::ownDisableVfocImpostor, FoliageStageParamTypeId) ^
                       1u;
            }
            if ((FoliageCullFlag::ImpostorVfc & ~flags) != 0) vfoc = 0;
            else vfoc &= isDepthShadow ^ 1u;
            const u32 occlusion = static_cast<u32>((flags & FoliageCullFlag::OcclusionOff) == 0) & vfoc;
            u32 index = variations.GetOptionStride(0);                                 // FOLIAGE_TYPE 1
            index += occlusion != 0 ? variations.GetOptionStride(1) : 0u;              // VFC_TYPE
            index += shadow ? variations.GetOptionStride(2) : 0u;                      // IS_DEPTH_SHADOW
            index += IsSpecialMode(specialMode) ? variations.GetOptionStride(4) : 0u;  // SPECIAL
            const agl::ShaderProgram& program = *variations.GetVariation(index);
            program.Activate(holder);
            program.BindTextureSampler(holder, 0, fluid);
            program.BindTextureSampler(holder, 1, heightMap);
            BindUniformBlockByName(holder, program, "UboCtx", 1, *pViews->pCtxBlocks, 0);
            BindUniformBlockByName(holder, program, "UboShootLeafParam", 2, manager.shootLeafParam, 0);
            BindUniformBlockByName(holder, program, "UboShootBranchParam", 3, manager.shootBranchParam, 0);
            BindStorageBlockByName(holder, program, "SsboNodeTree", manager.nodeTree, nullptr);
            if (!shadow) {
                BindStorageBlockListByName(holder, program, "SsboMeshPlacement_Stalk", objects.stalk, 0);
                BindStorageBlockByName(holder, program, "SsboVegeBehaviour", manager.behaviourLowTree, nullptr);
            }
            BindStorageBlockListByName(holder, program, "SsboUnitPlacement_DrawList", scene.drawListLowTree, 0);
            BindUnitPlacements(holder, program, scene, 0);
            if (occlusion != 0) {
                BindStorageBlockByName(holder, program, "AglOcclusionDepthData",
                                       GetSceneDepthResources().GetOcclusionDepthData(), "ImpostorMesh");
            }
            BindStorageBlockListByName(holder, program, "SsboImpostorTransState_ShootLeaf",
                                       shadow ? scene.transStateShootLeafLowTreeShadow : scene.transStateShootLeafLowTree,
                                       0);
            BindStorageBlockListByName(holder, program, "SsboImpostorTransState_ShootBranch",
                                       shadow ? scene.transStateShootBranchLowTreeShadow
                                              : scene.transStateShootBranchLowTree,
                                       0);
            BindStorageBlockByName(holder, program, "SsboMeshPlacement_ShootLeaf", placements.shootLeafLowTree, nullptr);
            BindStorageBlockByName(holder, program, "SsboMeshPlacement_ShootBranch", placements.shootBranchLowTree,
                                   nullptr);
        }

        // The indirect arguments: the draw list's record (the depth shadow's second)
        const FoliageScene& sceneAfter = *pScene;
        const StorageBlockList& arguments = kind == 0 ? sceneAfter.drawListLowTree : sceneAfter.drawListOrnament;
        DispatchIndirect(holder, arguments, shadow ? 0x20u : 0u);
    }
}

void FoliageCullContext::DispatchMeshPlacement(agl::JobHolder& holder, const FoliageRenderPipeline& pipeline) const {
    const FoliageSystem& system = GetFoliageSystem();
    if (system.flags141 & 1u) return;
    if (system.flags & FoliageSystemFlag::DrawListsOff) return;
    if (!(__atomic_load_n(&pScene->state, __ATOMIC_ACQUIRE) & FoliageSceneState::Ready)) return;

    const bool special = IsSpecialMode(specialMode);
    FoliageMeshObjects& objects = *pMeshObjects;
    const agl::TextureSampler& fluid = GetFluidTexture(GetFoliageFluidTexture().flags == 1);
    VegetationManager& manager = *system.pManager;
    const SceneDepthResources& depth = GetSceneDepthResources();
    const agl::TextureSampler& heightMap = *pipeline.pHeightMap;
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
            program.Activate(holder);
            BindUniformBlockByName(holder, program, "UboCtx", 1, ctxBlock, 0);
            BindStorageBlockByName(holder, program, "SsboUnitPlacement", turf.unitPlacement, nullptr);
            BindStorageBlockListByName(holder, program, "SsboMeshTemp", objects.turfTemp, 0);
            if (step != 0) {
                BindEnv(holder, program, pipeline);
                BindUniformBlockByName(holder, program, "UboShootLeafParam", 2, manager.turfParam, 0);
                BindStorageBlockListByName(holder, program, "SsboMeshPlacement1", objects.meshPlacement1, 0);
                BindStorageBlockListByName(holder, program, "SsboMeshPlacement4", objects.meshPlacement4, 0);
                program.BindTextureSampler(holder, 0, fluid);
                program.BindTextureSampler(holder, 1, heightMap);
                FlushAndDispatchIndirect(holder, objects.turfTemp);
            } else {
                if (vfocBits == FoliageCullFlag::TurfVfocOn) {
                    BindStorageBlockByName(holder, program, "AglOcclusionDepthData", depth.GetOcclusionDepthData(),
                                           "TurfTemp");
                }
                turf.drawList.GetCurrentBlock().FlushForRead(holder, 0);
                BindStorageBlockListByName(holder, program, "SsboUnitPlacement_DrawList", turf.drawList, 0);
                DispatchIndirect(holder, turf.drawList, 0);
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
            program.Activate(holder);

            if (group == 0 || group == 1) {
                const FoliageGridRecord& grid = scene.grids[group];
                const StorageBlockList& meshTemp = group == 0 ? objects.meshTempUndergrowth4 : objects.meshTempUndergrowth8;
                BindUniformBlockByName(holder, program, "UboCtx", 1, ctxBlock, 0);
                BindStorageBlockByName(holder, program, "SsboUnitPlacement", grid.unitPlacement, nullptr);
                BindLeafTextures(holder, program, fluid, heightMap, depth);
                BindStorageBlockListByName(holder, program, "SsboMeshTemp", meshTemp, 0);
                if (step != 0) {
                    BindEnv(holder, program, pipeline);
                    BindStorageBlockByName(holder, program, "SsboNodeTree", manager.nodeTree, nullptr);
                    BindUniformBlockByName(holder, program, "UboShootLeafParam", 2, manager.shootLeafParam, 0);
                    BindStorageBlockListByName(holder, program, "SsboMeshPlacement_Leaf", objects.leaf, 0);
                    BindStorageBlockListByName(holder, program, "SsboMeshPlacement_Stalk", objects.stalk, 0);
                    BindStorageBlockListByName(holder, program, "FoliageSsboFlower", objects.flower, 0);
                    BindStorageBlockListByName(holder, program, "FoliageSsboGather", scene.gridGather.blocks, 0);
                    FlushAndDispatchIndirect(holder, meshTemp);
                } else {
                    BindStorageBlockListByName(holder, program, "SsboUnitPlacement_DrawList", grid.drawList, 0);
                    if (vfoc) {
                        BindStorageBlockByName(holder, program, "AglOcclusionDepthData", depth.GetOcclusionDepthData(),
                                               "GridLeafMesh");
                    }
                    FlushAndDispatchIndirect(holder, grid.drawList);
                }
            } else if (group == 3) {
                BindUniformBlockByName(holder, program, "UboCtx", 1, ctxBlock, 0);
                BindUniformBlockByName(holder, program, "UboShootLeafParam", 2, manager.shootLeafParam, 0);
                BindStorageBlockByName(holder, program, "SsboNodeTree", manager.nodeTree, nullptr);
                BindUnitPlacements(holder, program, scene, 0);
                BindLeafTextures(holder, program, fluid, heightMap, depth);
                BindStorageBlockListByName(holder, program, "SsboMeshTemp", objects.meshTempLowTree, 0);
                if (step != 0) {
                    BindEnv(holder, program, pipeline);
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
                    scene.drawListLowTree.GetCurrentBlock().FlushForRead(holder, 0);
                    BindStorageBlockListByName(holder, program, "SsboUnitPlacement_DrawList", scene.drawListLowTree, 0);
                    DispatchIndirect(holder, scene.drawListLowTree, 0x10);
                }
            } else {
                // Ornament (the second step only)
                BindEnv(holder, program, pipeline);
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
                BindStorageBlockListByName(holder, program, "SsboUnitPlacement_DrawList", scene.drawListOrnament, 0);
                BindStorageBlockByName(holder, program, "SsboVegeBehaviour", manager.behaviourOrnament, nullptr);
                scene.drawListOrnament.GetCurrentBlock().FlushForRead(holder, 0);
                DispatchIndirect(holder, scene.drawListOrnament, 0x10);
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
    if (!anyPass && !(flags & FoliageGatherDrawerFlag::ShadowPasses)) return;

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
__attribute__((weak)) const TiledCacheSettings& GetTiledCacheSettings() {
    static const TiledCacheSettings s_Settings{};
    return s_Settings;
}
__attribute__((weak)) void BindUniformBlockByName(agl::JobHolder&, const agl::ShaderProgram&, const char*, s32,
                                                  const agl::UniformBlock&, s32) {}
__attribute__((weak)) void BindStorageBlockByName(agl::JobHolder&, const agl::ShaderProgram&, const char*,
                                                  const agl::ShaderStorageBlock&, const char*) {}
__attribute__((weak)) void BindStorageBlockListByName(agl::JobHolder&, const agl::ShaderProgram&, const char*,
                                                      const StorageBlockList&, s32) {}
__attribute__((weak)) void WriteEnvUniformBlock(const FoliageRenderPipeline&, s32) {}
__attribute__((weak)) FoliageGatherQuery* FoliageGatherQueryQueue::Pop() {
    return nullptr;
}
__attribute__((weak)) void FoliageGatherQueryList::PushBack(FoliageGatherQuery*) {}
__attribute__((weak)) void BindMeshDrawRecord(agl::JobHolder&, const MeshDrawRecord&) {}
__attribute__((weak)) void BindMeshDrawSettings(agl::JobHolder&, const MeshDrawRecord&, const FoliageMeshDrawSettings*) {}
__attribute__((weak)) void BindMeshUniformBlock(agl::JobHolder&, const MeshDrawRecord&, s32, const agl::UniformBlock&,
                                                s32) {}
__attribute__((weak)) void BindMeshStorageBlockList(agl::JobHolder&, const MeshDrawRecord&, s32,
                                                    const StorageBlockList&, s32) {}
__attribute__((weak)) void BindMeshStorageBlock(agl::JobHolder&, const MeshDrawRecord&, s32,
                                                const agl::ShaderStorageBlock&, s32) {}

FoliageTaskBlockLayout CalcFoliageTaskBlockLayout(u32 n, s32 sWords, s32 bBytes, bool strideCol3) {
    FoliageTaskBlockLayout out{};
    u32 idx = 0u;
    auto add = [&](u32 count, u32 words, u8 type, u32 align) {
        out.size = (out.size + align - 1u) & (0u - align);
        out.members[idx++] = {out.size, type};
        out.size += words * count * 4u;
        if (idx == FoliageTaskBlockMemberCount) out.size = (out.size + 0x3fu) & ~0x3fu;
    };
    auto round4 = [](u32 x) -> u32 { return ((x - 1u) & ~3u) + 4u; };

    const u32 w = strideCol3 ? 1u : 4u;
    add(1u, 1u, 2u, 4u);
    add(1u, 1u, 2u, 4u);
    add(1u, 1u, 2u, 4u);
    add(1u, 1u, 2u, 4u);
    add(4u, w, 2u, w * 4u);
    add(0x200u, w, 2u, w * 4u);
    add(n, 0x10u, 0x14u, 4u);
    add(round4(n), w, 2u, w * 4u);
    add(round4(static_cast<u32>(sWords)), w, 2u, w * 4u);
    add(round4((static_cast<u32>(bBytes) + 3u) >> 2), w, 2u, w * 4u);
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

void FillFoliageTaskBlock(const u8* pFile,
                          const FoliagePlacementHeader& header,
                          const FoliageTaskBlockLayout& layout,
                          bool strideCol3,
                          const FoliageParamIdMap& paramMap,
                          u8* pOutData) {
    if (!pFile || !pOutData) return;

    static constexpr u8 kElementStrides[0x50] = {
        0x01, 0x01, 0x04, 0x01, 0x01, 0x01, 0x04, 0x01, 0x01, 0x01, 0x04, 0x01, 0x01, 0x01, 0x04, 0x01,
        0x02, 0x02, 0x04, 0x02, 0x02, 0x02, 0x04, 0x02, 0x02, 0x02, 0x04, 0x02, 0x03, 0x04, 0x04, 0x04,
        0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x08, 0x08, 0x08, 0x04,
        0x08, 0x08, 0x08, 0x08, 0x08, 0x08, 0x08, 0x08, 0x0c, 0x0c, 0x0c, 0x0c, 0x0c, 0x0c, 0x0c, 0x0c,
        0x0c, 0x0c, 0x0c, 0x0c, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10,
    };

    auto memberStride = [&](u32 m) -> u32 {
        const u8 type = layout.members[m].type;
        return kElementStrides[static_cast<usize>(type) * 4u + (strideCol3 ? 3u : 2u)];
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

}  // namespace gsys
