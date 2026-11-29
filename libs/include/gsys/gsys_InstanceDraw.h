#pragma once

#include "gsys/gsys_JobRecord.h"
#include "gsys/gsys_ModelViews.h"
#include "nn/types.h"

namespace gsys {

// ---- Drawer table & index bits ----------------------------------------------

struct DrawerEntry {
    u64 function = 0;
    s64 adjust = 0;
    static constexpr s64 kVirtual = 1;
};

constexpr u32 kDrawerTableEntries = 512;
constexpr u32 kPathBit9 = 1u << 9;

namespace DrawerIndex {
constexpr u32 kStoredList = 1u << 0;
constexpr u32 kGateA = 1u << 1;
constexpr u32 kContextBit8 = 1u << 2;
constexpr u32 kPrecompiledList = 1u << 3;
constexpr u32 kPathBit9 = 1u << 4;
constexpr u32 kPassQueueBit0 = 1u << 5;
constexpr u32 kMaskSel20 = 1u << 6;
constexpr u32 kMaskSel40 = 1u << 7;
constexpr u32 kMaskSel80 = 1u << 8;

constexpr s32 kContextBit8Shift = 6;
constexpr s32 kMaskSel20Shift = 11;
constexpr s32 kMaskSel40Shift = 9;
constexpr s32 kMaskSel80Shift = 10;
constexpr s32 kPassQueueBit = 5;
constexpr s32 kPrecompiledShift = 3;

constexpr u32 kListLoop = kContextBit8 | kPrecompiledList;
constexpr u32 kListLoopQueried = kListLoop | kMaskSel40;
constexpr u32 kListLoopGated = kListLoop | kMaskSel20 | kMaskSel80;
}  // namespace DrawerIndex

namespace InstanceContextFlag {
constexpr s32 kPrecompiledBit = 6;
constexpr s32 kIndexBit2Bit = 8;
}  // namespace InstanceContextFlag

constexpr u32 kInstanceDrawKeys = 64;

constexpr u32 ComputeInstanceDrawKey(u32 index) {
    return ((index & DrawerIndex::kGateA) ? 1u : 0u) | ((index & DrawerIndex::kPrecompiledList) ? 2u : 0u) |
           (index >> 5 << 2);
}

// ---- Program locations & uniform object -------------------------------------

struct ProgramLocations {
    u32 instanceLocation = 0xffffffffu;
    u32 secondLocation = 0xffffffffu;
};

struct BoundProgram {
    const ProgramLocations* pLocations = nullptr;
};

struct UniformObjectVtable {
    u64 alignment = 0;
    u64 bind = 0;
};

constexpr u32 kUboAlignment = 0x100;

enum class ShaderStage : s32 {
    kVertex = 0,
    kFragment = 1,
    kGeometry = 2,
    kCompute = 5,
    kTask = 6,
    kMesh = 7,
    kStage8 = 8,
};

struct UniformObject {
    virtual ~UniformObject() = default;
    const UniformObjectVtable* pVtable = nullptr;
    u32 size = 0;
    u16 elementCount = 0;
    u8 copies = 0;
    u64 baseAddress = 0;
    u32 storageAlignment = 0;
    static constexpr s32 kCurrentCopyShift = 4;

    virtual u32 GetAlignment() const { return kUboAlignment; }
    virtual void BindStage(nn::gfx::CommandBuffer* pCmd, ShaderStage stage, s32 slot, u64 address, u64 size) const {}
    virtual void BindElement(const JobHolder* pJob, u32 location, u32 element) const {}
};

struct UniformObjectDefaults {
    u64 uboAlignmentGet = 0;
    u64 ssbAlignmentGet = 0;
    u64 uniformBlockBind = 0;
    u64 storageBlockBind = 0;
};

namespace LocationWord {
constexpr u32 kNone = 0xffffffffu;
constexpr u32 kNoSlot = 0xffu;
constexpr s32 kSlot1Shift = 8;
constexpr s32 kSlot2Shift = 16;
constexpr s32 kModeShift = 24;
constexpr s32 kModeHighShift = 25;
constexpr u32 kModeHigh = 0x7fu;
}  // namespace LocationWord

enum class LocationMode : u8 {
    kGraphics = 0xff,
    kMesh = 0xfe,
    kAllStages = 0xfb,
    kCompute = 0xfd,
    kStage8 = 0xfc,
};

// ---- Occlusion query & conditional blocks -----------------------------------

struct InstanceConditionalBlock : QueryBlock {
    u16 nearViews = 0;
};

constexpr s32 kReportShift = 5;
constexpr u32 kCounterSamplesPassed = 1;
constexpr u32 kConditionalRenderMode = 1;
constexpr u32 kRenderEnable = 1;

// ---- Instance draw set & camera ---------------------------------------------

struct InstanceSetParams {
    u16 flags = 0;
    static constexpr s32 kSphereTestBit = 3;
};

struct InstanceDrawSet : ModelInstanceSet {
    const InstanceSetParams* pParams = nullptr;
    u16 drawCount = 0;

    virtual s32 DrawElsewhere(u32 index, JobDrawContext* pCtx, const JobShapeItem* pItem, s32 lod, u32 mask) const {
        return 0;
    }
};

struct PassViewCamera {
    f32 sidePlanes[4][4] = {};
    f32 viewColumns[4][4] = {};
    f32 nearDistance = 0.0f;
    f32 farDistance = 0.0f;
};

struct InstanceDrawCall {
    u32 index = 0;
    const InstanceConditionalBlock* pConditionalBlock = nullptr;
    QueryReportBlock* pQueryBlock = nullptr;
    u32 querySlotCount = 0;
    s32 lod = 0;
};

struct InstanceDrawerDefaults {
    u64 modelShapeItemCount = 0;
    u64 drawVisibleListLoop = 0;
    u64 drawVisibleListQueried = 0;
    u64 drawVisibleListGated = 0;
    UniformObjectDefaults uniform{};
};

// ---- Functions --------------------------------------------------------------

u32 ComputeDrawerIndex(const JobShapeItem& item, const JobDrawContext& ctx, u32 drawFlags);

void BindUniformObjectLocation(const UniformObject& obj, nn::gfx::CommandBuffer* pCmd, u32 element, u32 location,
                               const UniformObjectDefaults& defaults);

void DrawVisibleListLoop(const ModelInstanceSet& set, JobDrawContext& ctx, const JobShapeItem& item, u32 mask,
                         const InstanceDrawerDefaults& defaults);

void DrawVisibleListQueried(const ModelInstanceSet& set, JobDrawContext& ctx, const JobShapeItem& item, u32 mask,
                            const InstanceDrawerDefaults& defaults);

void DrawVisibleListGated(const ModelInstanceSet& set, JobDrawContext& ctx, const JobShapeItem& item, u32 mask,
                          const InstanceDrawerDefaults& defaults);

void DrawOcclusionGated(const JobShapeItem& item, JobDrawContext& ctx, u32 lod, u32 drawFlags,
                        const DrawerEntry* pTable, const InstanceDrawerDefaults& defaults);

void DrawShapeLod(const JobShapeResource& shape, const JobHolder* pJob, s32 lod, s32 instances);

void DrawInstanceLodList(const JobShapeItem& item, const JobHolder* pJob, JobDrawContext& ctx, s32 lod);

void CallInstanceDrawByKey(u32 key, const JobShapeItem& item, const JobHolder* pJob, JobDrawContext& ctx,
                           const InstanceDrawCall& call);

s32 CallInstanceDrawer(u32 index, const InstanceDrawSet& set, JobDrawContext& ctx, const JobShapeItem& item, s32 lod,
                       u32 mask);

}  // namespace gsys
