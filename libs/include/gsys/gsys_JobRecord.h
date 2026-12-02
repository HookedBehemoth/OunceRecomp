#pragma once

#include "gsys/gsys_DrawList.h"
#include "gsys/gsys_Occluder.h"
#include "nn/types.h"
#include "sead/sead_Frustum.h"

namespace gsys {

// ---- Layout-exact job context setup types -----------------------------------

/// A core's slot of the cull arena (gsys::CullArenaSlot's layout): the job's scratch is its visible entries' cursor.
struct ArenaSlot {
    u32 unk00 = 0;        // +0x00: read from the next slot: added to the scratch size
    u32 unk04 = 0;        // +0x04
    u32 unk08 = 0;        // +0x08
    u32 unk0c = 0;        // +0x0c
    u64 cursor = 0;       // +0x10
};
static_assert(sizeof(ArenaSlot) == 0x18);
static_assert(NN_OFFSETOF(ArenaSlot, cursor) == 0x10);

struct JobKey {
    u32 itemMask = 0;            // +0x00
    u32 passByte = 0;            // +0x04
    u32 viewIndex = 0;           // +0x08
    u32 unk0c = 0;               // +0x0c
    u32 unk10 = 0;               // +0x10
    s32 tableIndex = -1;         // +0x14
    u64 passFlags = 0;           // +0x18
    u64 channelMask = 0;         // +0x20
    u32 unk28 = 0;               // +0x28
    u32 unk2c = 0;               // +0x2c
    u32 slotOverride = 0xff;     // +0x30
    u32 passKind = 0;            // +0x34
    u32 cascade = 0;             // +0x38
    u32 blendColor[4] = {};      // +0x3c
    u32 stateClassMask = 0;      // +0x4c
    u8 unk50[0x28] = {};         // +0x50
    u32 rect[4] = {};            // +0x78
    u8 unk88[0x1c] = {};         // +0x88
    u32 depthRange[2] = {};      // +0xa4
    u32 unkAc = 0;               // +0xac
};
static_assert(NN_OFFSETOF(JobKey, passFlags) == 0x18);
static_assert(NN_OFFSETOF(JobKey, stateClassMask) == 0x4c);
static_assert(NN_OFFSETOF(JobKey, rect) == 0x78);
static_assert(NN_OFFSETOF(JobKey, depthRange) == 0xa4);
static_assert(sizeof(JobKey) == 0xb0);

struct JobPassView {
    u8 unk000[0x2d0] = {};            // +0x000
    const GridOccluder* pOccluder = nullptr;  // +0x2d0
    u8 unk2d8[0x10] = {};             // +0x2d8
    s32 occluderIndexThreshold = 0;   // +0x2e8
    u8 unk2ec[0xf4] = {};             // +0x2ec
    u8 viewBlock[0x88] = {};          // +0x3e0: the view's uniform block
    u16 flags468 = 0;                 // +0x468
    u8 flags = 0;                     // +0x46a
    u8 unk46b[0x15] = {};             // +0x46b
};
static_assert(NN_OFFSETOF(JobPassView, flags468) == 0x468);
static_assert(sizeof(JobPassView) == 0x480);

struct JobPassTableEntry {
    u32 count = 0;              // +0x00
    u32 unk04 = 0;              // +0x04
    const u64* pItems = nullptr;// +0x08
    u8 index = 0;               // +0x10
    u8 unk11[7] = {};           // +0x11
};
static_assert(sizeof(JobPassTableEntry) == 0x18);

struct JobPass {
    u8 unk00[8] = {};                        // +0x00
    u8 viewSlot = 0;                         // +0x08
    u8 modeSelect = 0;                       // +0x09
    u8 queueFlags = 0;                       // +0x0a
    u8 unk0b = 0;                            // +0x0b
    u16 flags = 0;                           // +0x0c
    u16 unk0e = 0;                           // +0x0e
    u32 viewCount = 0;                       // +0x10
    u32 unk14 = 0;                           // +0x14
    JobPassView* pViews = nullptr;           // +0x18
    u8 unk20[0x428] = {};                    // +0x20
    u32 tableCount = 0;                      // +0x448
    u32 unk44c = 0;                          // +0x44c
    const JobPassTableEntry* pTable = nullptr;// +0x450
    u8 unk458[0x68] = {};                    // +0x458
    u16 unk4c0 = 0;                          // +0x4c0
    u8 unk4c2[0x8e] = {};                    // +0x4c2
    u32 blendColor[4] = {};                  // +0x550
    u8 unk560[0x68] = {};                    // +0x560
    u64 channelMask = 0;                     // +0x5c8
};
static_assert(NN_OFFSETOF(JobPass, tableCount) == 0x448);
static_assert(NN_OFFSETOF(JobPass, unk4c0) == 0x4c0);
static_assert(NN_OFFSETOF(JobPass, blendColor) == 0x550);
static_assert(NN_OFFSETOF(JobPass, channelMask) == 0x5c8);

struct JobContext {
    u64 passWord = 0;                 // +0x000
    u32 itemMask = 0;                 // +0x008
    u32 unk0c = 0;                    // +0x00c
    u32 unk10 = 0;                    // +0x010
    u32 unk14 = 0;                    // +0x014
    const JobPass* pPass = nullptr;   // +0x018
    const u8* pPassData = nullptr;    // +0x020: the pass's words from +0x20
    u64 job = 0;                      // +0x028
    const u8* pViewBlock = nullptr;   // +0x030: JobPassView::viewBlock of the current view
    u8 viewSlot = 0;                  // +0x038
    u8 passByte = 0;                  // +0x039
    u8 unk3a = 0;                     // +0x03a
    u8 geometryMode = 0;              // +0x03b
    u32 rect[4] = {};                 // +0x03c
    u32 rectArea = 0;                 // +0x04c
    s32 triangleCount = 0;            // +0x050
    s32 occluderIndexThreshold = 0;   // +0x054
    u8 polygonOffsetMode = 0;         // +0x058
    u8 groupBits = 0;                 // +0x059
    u8 stateClass = 0xff;             // +0x05a
    u8 stateGroup = 0xff;             // +0x05b
    u32 flags = 0;                    // +0x05c
    u8 unk60 = 0xff;                  // +0x060
    u8 unk61 = 0;                     // +0x061
    u8 slotOverride = 0xff;           // +0x062
    u8 viewIndex = 0xff;              // +0x063
    u8 cascade = 0;                   // +0x064
    u8 unk65[3] = {};                 // +0x065
    u32 stateClassMask = 0;           // +0x068
    u32 unk6c = 0;                    // +0x06c
    u32 channelMask = 0;              // +0x070
    u32 unk74 = 0;                    // +0x074
    u64 unk78[4] = {};                // +0x078
    s32 unk98 = -1;                   // +0x098
    u32 passKind = 0;                 // +0x09c
    u32 blendColorSource[4] = {};     // +0x0a0
    u16 unkB0 = 0;                    // +0x0b0
    u16 unkB2 = 0;                    // +0x0b2
    u32 unkB4 = 0;                    // +0x0b4
    u64 tableItem = 0;                // +0x0b8
    u64 renderDisabled = 0;           // +0x0c0
    s32 unkC8 = -1;                   // +0x0c8
    u32 unkCc = 0;                    // +0x0cc
    u64 unkD0[3] = {};                // +0x0d0
    const GridOccluder* pOccluder = nullptr;  // +0x0e8
    u8 depthTest = 1;                 // +0x0f0
    u8 depthWrite = 1;                // +0x0f1
    u8 unkF2 = 0;                     // +0x0f2
    u8 stencilTest = 0;               // +0x0f3
    u32 blendTargets = 0;             // +0x0f4
    u32 blendColor[4] = {};           // +0x0f8
    u32 unk108 = 0;                   // +0x108
    s32 boundChannelMask = -1;        // +0x10c
    u32 stencilRef = 0;               // +0x110
    s32 stencilValueMask = -1;        // +0x114
    u8 blend[8][6] = {};              // +0x118
    u32 offsetFactor = 0;             // +0x148
    u32 offsetUnits = 0;              // +0x14c
    u32 offsetClamp = 0;              // +0x150
    u8 depthFunc = 4;                 // +0x154
    u8 cullFace = 2;                  // +0x155
    u8 unk156 = 5;                    // +0x156
    u8 stencil[4] = {1, 1, 1, 1};     // +0x157
    u8 polygonMode = 2;               // +0x15b
    u8 polygonModeLast = 2;           // +0x15c
    u8 polygonOffsetEnables = 0;      // +0x15d
    u8 depthClamp = 0;                // +0x15e
    u8 unk15f = 0;                    // +0x15f
    s32 unk160 = -1;                  // +0x160
    u32 unk164 = 0;                   // +0x164
    u64 scratch = 0;                  // +0x168
    u32 scratchSize = 0;              // +0x170
    u32 unk174 = 0xffffffffu;         // +0x174
    u64 unk178 = 0;                   // +0x178
};
static_assert(NN_OFFSETOF(JobContext, rect) == 0x3c);
static_assert(NN_OFFSETOF(JobContext, flags) == 0x5c);
static_assert(NN_OFFSETOF(JobContext, channelMask) == 0x70);
static_assert(NN_OFFSETOF(JobContext, pOccluder) == 0xe8);
static_assert(NN_OFFSETOF(JobContext, blend) == 0x118);
static_assert(NN_OFFSETOF(JobContext, depthFunc) == 0x154);
static_assert(NN_OFFSETOF(JobContext, scratch) == 0x168);
static_assert(sizeof(JobContext) == 0x180);

struct JobContextInputs {
    u64 job = 0;
    u64 unkC0 = 0;
    const ArenaSlot* pSlots = nullptr;
    u32 coreIndex = 0;       // the core index the scratch's slot is picked with
    u32 sizeCoreIndex = 0;   // the engine's second read of the core index: the slot the scratch size is taken from
};

// ---- Draw path & record loop types ------------------------------------------

namespace JobMask {
constexpr u32 kFunction = 0x01;
constexpr u32 kFirstView = 0x02;
constexpr u32 kUnk0c = 0x04;
constexpr u32 kPassBit33 = 0x08;
constexpr u32 kQueue = 0x10;
constexpr u32 kSel20 = 0x20;
constexpr u32 kSel40 = 0x40;
constexpr u32 kSel80 = 0x80;
constexpr u32 kInlineLoop = kSel40;
}  // namespace JobMask

namespace RecordState {
constexpr u32 kClassMask = 0xf;
constexpr s32 kGroupBit = 4;
constexpr s32 kLodShift = 6;
constexpr u32 kLodMask = 0xf;
constexpr s32 kClassAdjustBit = 10;
}  // namespace RecordState

namespace StateClass {
constexpr u32 kAdjust = 0x40;
constexpr s32 kAdjustShift = 13;
constexpr u32 kUnadjusted = 0xffffff80u;
}  // namespace StateClass

namespace QueueFlag {
constexpr u8 kMaskQueue = 1u << 0;
}  // namespace QueueFlag

namespace PassFlag {
constexpr s32 kNoDrawFlagsBit = 5;
constexpr s32 kMaskSelectBit = 6;
constexpr s32 kMaskSelect80Bit = 7;
}  // namespace PassFlag

namespace PassQueueFlag {
constexpr u8 kForceMaskQueue = 1u << 0;
}  // namespace PassQueueFlag

namespace PassWord {
constexpr s32 kMaskQueueBit = 23;
constexpr s32 kMaskSel40Bit = 24;
constexpr s32 kMaskSel20Bit = 25;
constexpr s32 kMaskSel80Bit = 26;
constexpr s32 kOccluderOnlyBit = 29;
constexpr s32 kGateABit = 30;
constexpr u64 kGateA = 1ull << kGateABit;
constexpr u64 kFirstView = 1ull << 31;
constexpr s32 kMask8Shift = 30;
}  // namespace PassWord

namespace ContextFlag {
constexpr s32 kPrecompiledListsBit = 5;
constexpr u32 kGeometryMode1 = 1u << 14;
constexpr u32 kMaskSel40 = 1u << 16;
constexpr u32 kMaskSel20 = 1u << 17;
constexpr u32 kMaskSel80 = 1u << 18;
constexpr u32 kMaskSels = kMaskSel40 | kMaskSel20 | kMaskSel80;
}  // namespace ContextFlag

namespace GeometryMode {
constexpr u8 kMode1 = 1;
}  // namespace GeometryMode

enum class JobMeshKind : u8 {
    kIndexed = 0,
    kMeshTasks = 1,
    kMeshTaskGroups = 2,
};

struct JobShapeItem;

struct JobQueueRecord {
    u64 sortKey = 0;
    u32 passMask = 0;
    u16 unk0c = 0;
    u16 state = 0;
    const JobShapeItem* pItem = nullptr;
};

struct JobDrawQueue {
    u8 flags = 0;
    const JobQueueRecord* const* ppRecords = nullptr;
    s32 recordCount = 0;
};

struct JobQueueRange {
    s32 start = 0;
    s32 count = 0;
    static constexpr s32 kToEnd = -1;
};

struct JobPassViewDesc {
    const GridOccluder* pOccluder = nullptr;
    s32 occluderIndexThreshold = 0;
    const sead::CameraVolume* pCullVolume = nullptr;
    u8 flags = 0;
};

struct JobDrawContext;
struct JobHolder;
struct ModelInstanceSet;
struct ViewCamera;
using PassViewCamera = ViewCamera;

struct JobOcclusionQuery {
    virtual ~JobOcclusionQuery() = default;
    virtual u32 BeginGate(const JobHolder* pJob, u8 viewSlot) const { return 0; }
    virtual void EndGate(const JobHolder* pJob, u8 viewSlot) const {}
    virtual void OnGatedDraw(const JobShapeItem* pItem, const JobDrawContext* pCtx) const {}
    virtual u32 BeginInstanceGate(const JobHolder* pJob, u8 viewSlot, u32 index) const { return 0; }
    virtual void DrawIndirect(const JobHolder* pJob, u8 viewSlot, u32 index) const {}
    virtual void SetPrimitiveRestart(const JobHolder* pJob, u32 enable) const {}
};

struct JobRenderPass {
    virtual ~JobRenderPass() = default;
    u8 viewSlot = 0;
    u8 unk09 = 0;
    u8 queueFlags = 0;
    s8 mainViewIndex = 0;
    u16 flags = 0;
    s8 firstView = -1;
    u32 viewCount = 0;
    JobPassViewDesc* pViews = nullptr;
    f32 stateA = 0.0f;
    f32 stateB = 0.0f;
    static constexpr u8 kNoFirstView = 0xff;

    virtual void BindStateGroup(JobDrawContext& ctx, const JobQueueRecord& rec, u32 group) const {}
    virtual void BindStateClass(JobDrawContext& ctx, const JobQueueRecord& rec, u32 stateClass) const {}
    virtual void RunSpecialisedLoop(u32 mask, const JobQueueRecord* const* ppRecords, s32 count, JobDrawContext* pCtx,
                                    u32 itemMask, u32 unk0c, u32 drawFlags) const {}
    virtual const PassViewCamera* GetPassViewCamera(u32 viewIndex) const { return nullptr; }
};

struct JobPassKey {
    virtual ~JobPassKey() = default;
    u32 itemMask = 0;
    u32 passByte = 0;
    u32 viewIndex = 0;
    u32 unk0c = 0;
    u64 passFlags = 0;
    u32 unk28 = 0;
    u32 slotOverride = 0;
    u32 stateClassMask = 0;
    u64 maskFunction = 0;
    u32 jobHintMode = 0;
    static constexpr u32 kNoUnk0c = 0xffff;

    virtual u64 ComputeMask() const { return 0; }
};

struct JobLodDrawList {
    u64 commandList = 0;
    u8 flags = 0;
    s32 triangleCount = 0;
    static constexpr u8 kValid = 1u << 0;
};

using JobShapeFshp = ShapeFshpDesc;

struct JobShapeResource {
    u8 reserved00[0x08] = {};                         // +0x000
    const ShapeFshpDesc* pFshp = nullptr;             // +0x008
    u8 reserved10[0x628] = {};                        // +0x010
    const JobLodDrawList* pLodDrawLists = nullptr;    // +0x638
    u8 reserved640[0x5c] = {};                        // +0x640
    u8 lodCount = 0;                                  // +0x69c
    u8 reserved69d = 0;                               // +0x69d
    u8 geometryMode = 0;                              // +0x69e
    JobMeshKind meshKind = JobMeshKind::kIndexed;     // +0x69f
    u8 reserved6a0[4] = {};                           // +0x6a0
    u32 meshTaskCount = 0;                            // +0x6a4
};
static_assert(sizeof(JobShapeResource) == 0x6a8);
static_assert(NN_OFFSETOF(JobShapeResource, pFshp) == 0x008);
static_assert(NN_OFFSETOF(JobShapeResource, pLodDrawLists) == 0x638);
static_assert(NN_OFFSETOF(JobShapeResource, lodCount) == 0x69c);
static_assert(NN_OFFSETOF(JobShapeResource, geometryMode) == 0x69e);
static_assert(NN_OFFSETOF(JobShapeResource, meshKind) == 0x69f);
static_assert(NN_OFFSETOF(JobShapeResource, meshTaskCount) == 0x6a4);

struct JobViewBlockList {
    virtual ~JobViewBlockList() = default;
    u16 unk0c = 0;
    u8 unk0f = 0;
    u32 dirtyCount = 0;
    u8* pDirty = nullptr;
    u32 unk28 = 0;
    u64 buffer = 0;
    static constexpr u8 kDirty = 1;

    virtual u64 GetBufferAddress() const { return buffer; }
};

struct JobDrawModel {
    virtual ~JobDrawModel() = default;
    JobViewBlockList* const* ppViewBlockLists = nullptr;
    u64 unk48 = 0;
    const ModelInstanceSet* pInstanceSet = nullptr;
    u64 blocksPerViewFunction = 0;
    u16 blocksPerView = 0;
    u32 unkC8 = 0;
    const u32* pViewBlockBases = nullptr;
    const ShapeCullEntry* pShapeEntries = nullptr;

    virtual u32 GetBlocksPerView() const { return blocksPerView; }
};

using JobViewSubmeshList = ItemSubmeshRuns;

struct JobProgramEntry {
    u64 program = 0;
    u64 programObject = 0;
};

struct JobShapeItem {
    virtual ~JobShapeItem() = default;
    u64 drawer = 0;
    const JobDrawModel* pModel = nullptr;
    u16 shapeIndex = 0;
    u16 lodLimitBits = 0;
    u8 passSlot[15] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14};
    s8 slotEntry[23] = {};
    u32 pathFlags = 0;
    u16 instanceCount = 0;
    u8 entryStride = 0;
    const u8* pEntries = nullptr;
    const JobShapeResource* pShape = nullptr;
    const void* pBindingQueryArg = nullptr;
    const JobViewSubmeshList* pViewLists = nullptr;
    const JobOcclusionQuery* pOcclusionQuery = nullptr;
    static constexpr s32 kLodLimitShift = 4;
    static constexpr u32 kLodLimitMask = 0xf;
    static constexpr s64 kNoEntry = -1;

    virtual void DrawSelf(JobDrawContext* pCtx, u32 lod, u32 drawFlags) const {}
    virtual u32 BindMaterial(JobDrawContext* pCtx) const { return 1; }
};

struct JobHolder {
    nn::gfx::CommandBuffer* pCommandBuffer = nullptr;
};

struct JobDrawContext {
    u64 passWord = 0;
    const JobRenderPass* pPass = nullptr;
    const JobHolder* pJob = nullptr;
    u8 viewSlot = 0;
    u8 passByte = 0;
    u8 geometryMode = 0;
    s32 triangleCount = 0;
    s32 occluderIndexThreshold = 0;
    u8 stateClass = 0xff;
    s8 stateGroup = -1;
    u32 flags = 0;
    u8 unk61 = 0;
    u8 slotOverride = 0xff;
    u8 viewIndex = 0xff;
    u32 stateClassMask = 0;
    const GridOccluder* pOccluder = nullptr;
    u8* pScratch = nullptr;
    u32 scratchSize = 0;
    // Extended fields for helper / gated / instanced clones
    u32 instanceMask = 0;
    u32 unk4c = 0;
    const void* pConditionalBlock = nullptr;
    s32 conditionalIndex = -1;
    const void* pBoundProgram = nullptr;
    static constexpr u32 kNoSlot = 0xff;
    static constexpr s32 kNoConditionalIndex = -1;
};

struct JobMaskFunctions {
    u64 givesZero = 0;
    u64 givesOne = 0;
};

struct JobMaskResult {
    u32 mask = 0;
    u32 drawFlags = 0;
};

struct JobRecordDefaults {
    u64 blocksPerViewFunction = 0;
    u64 itemDrawer = 0;
};

struct JobHelperDefaults {
    u64 blocksPerViewFunction = 0;
    u64 itemDrawer = 0;
};

// ---- Plain clone state bind & observer types --------------------------------

struct JobObserverEvent {
    const void* pHolder = nullptr;
    s32 kind = 0;
    s32 passKind = 0;
    const void* pContext = nullptr;
    const void* pState = nullptr;
    const void* pPass = nullptr;
    const void* pPass2 = nullptr;
};

struct JobPassObserver {
    virtual ~JobPassObserver() = default;
    u64 notifyFunction = 0;
    u64 enabledFunction = 0;
    const void* pTarget = nullptr;
    u64 memberFunction = 0;
    s64 memberAdjust = 0;
    u64 memberVfunction = 0;

    virtual bool IsEnabled() const { return false; }
    virtual void Notify(const JobObserverEvent& event) const {}
    virtual void InvokeMember(const JobObserverEvent& event) const {}
};

struct JobObserverDefaults {
    u64 noObserver = 0;
    u64 alwaysEnabled = 0;
    u64 defaultNotify = 0;
    u64 noMember = 0;
};

struct JobPolygonOffset {
    f32 units = 0.0f;
    f32 factor = 0.0f;
};

struct JobPassBindState {
    const JobPolygonOffset* pPolygonOffsets = nullptr;
    JobPassObserver observer{};
};

struct JobBlendTarget {
    u8 srcColor = 0;
    u8 srcAlpha = 0;
    u8 dstColor = 0;
    u8 dstAlpha = 0;
    u8 colorEq = 0;
    u8 alphaEq = 0;
};

struct JobStateBindContext {
    u8 unk3a = 0;
    u8 polygonOffsetMode = 8;
    u8 groupBits = 0;
    u8 unk60 = 0xff;
    s8 cascade = 0;
    u32 channelMask = 0;
    u64 unk78[2] = {};
    u64 unk88[2] = {};
    s32 unk98 = -1;
    s32 passKind = 0;
    f32 blendColorSource[4] = {};
    u16 unkB2 = 0;
    u64 renderDisabled = 0;
    s32 unkC8 = -1;
    u64 unkD0 = 0;
    u64 unkD8 = 0;
    u8 depthTest = 0;
    u8 depthWrite = 0;
    u8 unkF2 = 0;
    u8 stencilTest = 0;
    u32 blendTargets = 0;
    f32 blendColor[4] = {};
    u32 boundChannelMask = 0;
    u32 stencilRef = 0;
    u32 stencilValueMask = 0;
    JobBlendTarget blend[8] = {};
    f32 offsetFactor = 0.0f;
    f32 offsetUnits = 0.0f;
    f32 offsetClamp = 0.0f;
    u8 depthFunc = 4;
    u8 cullFace = 0;
    u8 unk156 = 0;
    u8 stencilFail = 0;
    u8 stencilDepthFail = 0;
    u8 stencilDepthPass = 0;
    u8 stencilFunc = 0;
    u8 polygonMode = 2;
    u8 polygonModeLast = 2;
    u8 polygonOffsetEnables = 0;
    u8 depthClamp = 0;
};

// ---- Functions --------------------------------------------------------------

u64 SetupJobContext(JobContext& ctx, const JobPass& pass, const JobKey& key, const JobContextInputs& in);
void CopyDrawContextValues(JobDrawContext& out, const JobContext& ctx);

JobMaskResult ComputeJobMask(JobDrawContext& ctx, JobRenderPass& pass, const JobPassKey& key, const JobDrawQueue& queue,
                             const JobMaskFunctions& functions);

void DispatchJobRecords(JobDrawContext& ctx, const JobPassKey& key, const JobDrawQueue& queue,
                        const JobQueueRange& range, const JobMaskResult& mask, const JobRecordDefaults& defaults);

void RunInlineRecordLoop(JobDrawContext& ctx, const JobQueueRecord* const* ppRecords, s64 first, s64 end,
                         u32 itemMask, u32 drawFlags, const JobRecordDefaults& defaults);

void RunPlainRecordLoop(JobDrawContext& ctx, JobStateBindContext& sb, const JobPassBindState& pass,
                        const JobObserverDefaults& observer, const JobQueueRecord* const* ppRecords, s32 count,
                        u32 itemMask, u32 drawFlags, const JobRecordDefaults& defaults);

void RunHelperRecordLoop(JobDrawContext& ctx, const JobQueueRecord* const* ppRecords, s32 count, u32 itemMask,
                         u32 drawFlags, const JobRecordDefaults& defaults, const JobHelperDefaults& more);

void RunGatedRecordLoop(JobDrawContext& ctx, const JobQueueRecord* const* ppRecords, s32 count, u32 itemMask,
                        u32 drawFlags, const JobRecordDefaults& defaults);

void DrawOcclusionHelper(const JobShapeItem& item, JobDrawContext& ctx, u32 lod, u32 drawFlags);

bool DrawPathChoose(const JobDrawContext& ctx, const JobShapeItem& item, u32 lod, u32 drawFlags, s32* pTriangles);

const JobProgramEntry* SelectMaterialBindEntry(const JobDrawContext& ctx, const JobShapeItem& item);

}  // namespace gsys
