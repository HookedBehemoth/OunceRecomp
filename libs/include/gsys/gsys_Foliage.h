#pragma once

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

u32 CalcMurmur3_32(const char* pStr, u32 seed = 0u);
usize ExtractFoliageParamPathStem(const char* pPath, char* pOut, usize outCapacity);

// ---- Gather list ring flip & count reset (foliage/gather_list_reset) --------

struct GatherBlockMember {
    u32 offset = 0;
};

struct GatherBlock {
    u8* pData = nullptr;
    const GatherBlockMember* pMembers = nullptr;
    u32 memberCount = 0;
};

struct FoliageGatherList {
    GatherBlock* pRing = nullptr;
    u32 ringCount = 0;
    u32 current = 0;
    u8 flag = 0;  // 1 => also reset members 1 and 4
};

u32 FlipFoliageGatherList(FoliageGatherList& list);
void ResetFoliageGatherListCounts(FoliageGatherList& list);

// ---- Program variation selection & mesh placement choices (foliage/mesh_placement_variation) ----

struct FoliageProgramOption {
    u16 stride = 0;
};

struct FoliageShaderProgram;

struct FoliageProgramVariationSet {
    const FoliageShaderProgram* pDefaultProgram = nullptr;
    u32 variationCount = 0;
    const FoliageShaderProgram* pVariations = nullptr;
    u32 optionCount = 0;
    const FoliageProgramOption* pOptions = nullptr;
};

struct FoliageShaderProgram {
    u64 id = 0;
    const FoliageProgramVariationSet* pSet = nullptr;
};

inline u32 GetFoliageOptionStride(const FoliageProgramVariationSet& set, u32 optionIndex) {
    if (!set.pOptions || set.optionCount == 0) return 0u;
    return optionIndex < set.optionCount ? set.pOptions[optionIndex].stride : set.pOptions[0].stride;
}

inline const FoliageShaderProgram* SelectFoliageVariation(const FoliageProgramVariationSet& set, u32 idx) {
    if (idx == 0) return set.pDefaultProgram;
    const u32 k = idx - 1u;
    if (k >= set.variationCount) return set.pVariations;
    return set.pVariations + k;
}

struct FoliageProgramTable {
    u32 count = 0;
    const FoliageShaderProgram* const* ppPrograms = nullptr;
};

namespace FoliageSystemFlag {
constexpr u16 kDrawListsOff = 1u << 2;
constexpr u16 kProjShadowCulling = 1u << 3;
constexpr u16 kLowTreeImpostorOff = 1u << 4;
constexpr u16 kOrnamentOff = 1u << 5;
constexpr u16 kUndergrowth4LeafOff = 1u << 6;
constexpr u16 kUndergrowth8LeafOff = 1u << 7;
constexpr u16 kTurfOff = 1u << 8;
constexpr u16 kGridLeafOff = 1u << 12;
constexpr u16 kOrnamentLeafOff = 1u << 13;
constexpr u16 kLowTreeLeafOffMask = 0x2010u;
}  // namespace FoliageSystemFlag

namespace FoliageSceneState {
constexpr u32 kReady = 1u << 1;
}  // namespace FoliageSceneState

namespace FoliageCullFlag {
constexpr u32 kTurfVfocMask = 0x1844u;
constexpr u32 kTurfVfocOn = 0x44u;
constexpr u32 kLeafVfocMask = 0x1814u;
constexpr u32 kLeafVfocOn = 0x14u;
}  // namespace FoliageCullFlag

constexpr u32 FoliageSpecialModeOff = 0x7fc00000u;

struct FoliageUnitRecord {
    u8 flags = 0;
    u32 count = 0;
};

struct FoliageGridRecord {
    u8 loaded = 0;
    u32 cellCount = 0;
};

struct FoliageScene {
    u32 state = 0;
    u32 grassCutOff = 0;
    FoliageUnitRecord units[2][2] = {};  // [set: 0=dynamic, 1=file][kind: 0=LowTree, 1=Ornament]
    FoliageGridRecord grids[6] = {};
};

struct FoliageSystem {
    const FoliageProgramTable* pPrograms = nullptr;
    bool placementDisabled = false;
    u16 flags = 0;
};

struct FoliageCullContext {
    u32 flags = 0x17cu;
    const FoliageScene* pScene = nullptr;
    u32 specialMode = FoliageSpecialModeOff;
};

enum class MeshPlacementGroup : u8 {
    Turf,
    Undergrowth4,
    Undergrowth8,
    Ornament,
    LowTree,
};

struct MeshPlacementChoice {
    MeshPlacementGroup group = MeshPlacementGroup::Turf;
    u32 step = 0;
    const FoliageShaderProgram* pProgram = nullptr;
    u32 variationIndex = 0;
    bool bindOcclusion = false;
    const char* pOcclusionLabel = nullptr;
};

constexpr s32 MaxMeshPlacementChoices = 10;

s32 ChooseFoliageMeshPlacements(const FoliageSystem& sys,
                                const FoliageCullContext& ctx,
                                MeshPlacementChoice* pOut,
                                s32 maxOut);

// ---- Storage block barrier & copy address helpers (foliage/types.h) ---------

u32 CalcFoliageBlockBarrierBits(u32 secondWord);
u64 CalcFoliageBlockCopyAddress(u64 gpuAddress, u32 memberSize, u16 elementCount, u8 copiesByte, u32 alignment);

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
