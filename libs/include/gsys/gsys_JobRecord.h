#pragma once

#include "sead/sead_Delegate1.h"
#include "agl/agl_DrawContext.h"
#include "gsys/gsys_DrawList.h"
#include "gsys/gsys_Occluder.h"
#include "gsys/gsys_RenderPassKey.h"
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

struct JobPassView {
    static constexpr u8 Flag_Used = 1u << 0;   // a draw reads the block

    u8 unk000[0x2d0] = {};            // +0x000
    const GridOccluder* pOccluder = nullptr;  // +0x2d0
    u8 unk2d8[0x10] = {};             // +0x2d8
    s32 occluderIndexThreshold = 0;   // +0x2e8
    u8 unk2ec[4] = {};                // +0x2ec
    sead::CameraVolume cullVolume{};  // +0x2f0
    u8 reservedVolumeEnd[0x3e0 - 0x2f0 - sizeof(sead::CameraVolume)] = {};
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

/// The blocks a program's two groups of locations take (0x70 bytes)
struct DrawBlockSet {
    static constexpr u16 Uniforms = 0x00f;   // mask: one bit per block
    static constexpr u16 Storages = 0xff0;

    u64 unk00 = 0;                                     // +0x00
    const agl::UniformBlock* pUniforms[4] = {};        // +0x08
    const agl::UniformBlock* pStorages[8] = {};        // +0x28
    u16 mask = 0;                                      // +0x68
    u8 reserved6a[6] = {};
};
static_assert(NN_OFFSETOF(DrawBlockSet, mask) == 0x68);
static_assert(sizeof(DrawBlockSet) == 0x70);

/// A texture slot's place among the handles of a table item
struct JobPassTextureHandle {
    u8 reserved00[9] = {};
    u8 handle = 0;            // +0x09
    u8 reserved0a[6] = {};
};
static_assert(sizeof(JobPassTextureHandle) == 0x10);

/// An env block, written by the first draw that binds it
struct JobEnvBlock {
    agl::UniformBlock block;        // +0x00
    u8 reserved88[0x38] = {};       // +0x88
    u32 written = 0;                // +0xc0: bit 0
    u32 reservedc4 = 0;
};
static_assert(NN_OFFSETOF(JobEnvBlock, written) == 0xc0);
static_assert(sizeof(JobEnvBlock) == 0xc8);

struct JobPass {
    u8 unk00[8] = {};                        // +0x00
    u8 viewSlot = 0;                         // +0x08
    u8 modeSelect = 0;                       // +0x09
    u8 queueFlags = 0;                       // +0x0a
    s8 mainViewIndex = 0;                    // +0x0b: a draw of this view takes the items' view lists
    u16 flags = 0;                           // +0x0c
    s8 firstView = 0;                        // +0x0e: the view the first gated key drew (-1: none yet)
    u8 unk0f = 0;                            // +0x0f
    u32 viewCount = 0;                       // +0x10
    u32 unk14 = 0;                           // +0x14
    JobPassView* pViews = nullptr;           // +0x18
    const void* pTextures[44] = {};          // +0x20: by the texture slot (JobPassTexture)
    JobPassTextureHandle textureHandles[30]; // +0x180
    u8 unk360[0xe8] = {};                    // +0x360
    u32 tableCount = 0;                      // +0x448
    u32 unk44c = 0;                          // +0x44c
    const JobPassTableEntry* pTable = nullptr;// +0x450
    DrawBlockSet blocks;                     // +0x458
    u32 polygonOffsets[10][2] = {};          // +0x4c8: by the polygon offset mode (units, factor)
    const void* pEnvBlocks = nullptr;        // +0x518: null: no env block is bound
    u8 unk520[0x18] = {};                    // +0x520
    const agl::UniformBlock* pBlock538 = nullptr;   // +0x538
    const agl::UniformBlock* pBlock540 = nullptr;   // +0x540
    u8 unk548[8] = {};                       // +0x548
    u32 blendColor[4] = {};                  // +0x550
    f32 lineWidth = 0.0f;                    // +0x560
    f32 pointSize = 0.0f;                    // +0x564
    u8 observer[0x20] = {};                  // +0x568: the draw observer (sead::AnyDelegate1 of JobObserverEvent)
    const ModelUnit* pSceneMaterialUnit = nullptr;   // +0x588: its first material's block is every draw's
    u32 envCount = 0;                        // +0x590
    u32 unk594 = 0;                          // +0x594
    JobEnvBlock* pEnvs = nullptr;            // +0x598
    u8 unk5a0[0x28] = {};                    // +0x5a0
    u64 channelMask = 0;                     // +0x5c8
};
static_assert(NN_OFFSETOF(JobPass, tableCount) == 0x448);
static_assert(NN_OFFSETOF(JobPass, blocks) == 0x458);
static_assert(NN_OFFSETOF(JobPass, textureHandles) == 0x180);
static_assert(NN_OFFSETOF(JobPass, pBlock538) == 0x538);
static_assert(NN_OFFSETOF(JobPass, pEnvs) == 0x598);
static_assert(NN_OFFSETOF(JobPass, mainViewIndex) == 0x0b);
static_assert(NN_OFFSETOF(JobPass, firstView) == 0x0e);
static_assert(NN_OFFSETOF(JobPass, polygonOffsets) == 0x4c8);
static_assert(NN_OFFSETOF(JobPass, blendColor) == 0x550);
static_assert(NN_OFFSETOF(JobPass, observer) == 0x568);
static_assert(NN_OFFSETOF(JobPass, channelMask) == 0x5c8);

struct JobContext {
    u64 passWord = 0;                 // +0x000
    u32 itemMask = 0;                 // +0x008
    u32 unk0c = 0;                    // +0x00c
    u32 unk10 = 0;                    // +0x010
    u32 unk14 = 0;                    // +0x014
    const JobPass* pPass = nullptr;   // +0x018
    const void* const* ppPassTextures = nullptr;   // +0x020: JobPass::pTextures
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
    u8 boundEnv = 0xff;               // +0x060
    u8 unk61 = 0;                     // +0x061
    u8 slotOverride = 0xff;           // +0x062
    u8 viewIndex = 0xff;              // +0x063
    u8 cascade = 0;                   // +0x064
    u8 unk65[3] = {};                 // +0x065
    u32 stateClassMask = 0;           // +0x068
    u32 unk6c = 0;                    // +0x06c
    u32 channelMask = 0;              // +0x070
    u32 unk74 = 0;                    // +0x074
    u32 viewLocation = 0;             // +0x078: what the last program bound, and its tables' ids
    u32 materialLocation = 0;         // +0x07c
    u32 envLocation = 0;              // +0x080
    u32 passLocations[2] = {};        // +0x084
    u32 textureTable = 0;             // +0x08c
    u32 uniformTable = 0;             // +0x090
    u32 storageTable = 0;             // +0x094
    s32 materialState = -1;           // +0x098: MaterialResource::stateId
    u32 passKind = 0;                 // +0x09c
    u32 blendColorSource[4] = {};     // +0x0a0
    u16 passBlockMask = 0;            // +0x0b0: JobPass::blocks' blocks
    u16 boundPassBlocks = 0;          // +0x0b2
    u32 unkB4 = 0;                    // +0x0b4
    u64 tableItem = 0;                // +0x0b8
    u64 renderDisabled = 0;           // +0x0c0
    s32 unkC8 = -1;                   // +0x0c8
    u32 unkCc = 0;                    // +0x0cc
    u64 vertexState = 0;              // +0x0d0
    const void* pBoundProgram = nullptr;   // +0x0d8
    u64 unke0 = 0;                    // +0x0e0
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
    bool flag80 = true;      // JobContext::flags gets 0x80 (always for a job; a pass drawn inline by its argument)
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
struct ModelInstanceSet;
struct ViewCamera;
using PassViewCamera = ViewCamera;

struct JobOcclusionQuery {
    virtual ~JobOcclusionQuery() = default;
    virtual u32 BeginGate(agl::JobHolder* pJob, u8 viewSlot) const { return 0; }
    virtual void EndGate(agl::JobHolder* pJob, u8 viewSlot) const {}
    virtual void OnGatedDraw(const JobShapeItem* pItem, const JobDrawContext* pCtx) const {}
    virtual u32 BeginInstanceGate(agl::JobHolder* pJob, u8 viewSlot, u32 index) const { return 0; }
    virtual void DrawIndirect(agl::JobHolder* pJob, u8 viewSlot, u32 index) const {}
    virtual void SetPrimitiveRestart(agl::JobHolder* pJob, u32 enable) const {}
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
    f32 lineWidth = 0.0f;   // the job's state: the command buffer's line width and point size
    f32 pointSize = 0.0f;
    static constexpr u8 kNoFirstView = 0xff;

    virtual void BindStateGroup(JobDrawContext& ctx, const JobQueueRecord& rec, u32 group) const {}
    virtual void BindStateClass(JobDrawContext& ctx, const JobQueueRecord& rec, u32 stateClass) const {}
    virtual void RunSpecialisedLoop(u32 mask, const JobQueueRecord* const* ppRecords, s32 count, JobDrawContext* pCtx,
                                    u32 itemMask, u32 unk0c, u32 drawFlags) const {}
    virtual const PassViewCamera* GetPassViewCamera(u32 viewIndex) const { return nullptr; }
};

struct JobLodDrawList {
    u64 commandList = 0;
    u8 flags = 0;
    s32 triangleCount = 0;
    static constexpr u8 kValid = 1u << 0;
};

using JobShapeFshp = nn::g3d::ResShape;

/// A shape's draw state in one of the pass slots (0x40 bytes)
struct JobShapeSlot {
    u64 program = 0;                // +0x00
    u64 programObject = 0;          // +0x08
    u8 reserved10[0x10] = {};       // +0x10
    u32 stateKey = 0;               // +0x20
    u8 reserved24[0x1c] = {};       // +0x24
};
static_assert(sizeof(JobShapeSlot) == 0x40);
static_assert(NN_OFFSETOF(JobShapeSlot, stateKey) == 0x20);

struct JobShapeResource {
    u8 reserved00[0x08] = {};                         // +0x000
    const nn::g3d::ResShape* pFshp = nullptr;             // +0x008
    u8 reserved10[8] = {};                            // +0x010
    JobShapeSlot slots[23];                           // +0x018
    u8 reserved5d8[0x60] = {};                        // +0x5d8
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
static_assert(NN_OFFSETOF(JobShapeResource, slots) == 0x018);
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
    u16 blocksPerView = 0;
    u32 unkC8 = 0;
    const u32* pViewBlockBases = nullptr;
    const nn::g3d::ShapeObj* pShapeEntries = nullptr;

    virtual u32 GetBlocksPerView() const { return blocksPerView; }
};

using JobViewSubmeshList = ItemSubmeshRuns;

struct JobProgramEntry {
    u64 program = 0;
    u64 programObject = 0;
};

/// What a shape's draw delegate is called with
struct ShapeDrawRecord {
    JobDrawContext* pContext = nullptr;
    const JobShapeItem* pItem = nullptr;
    const JobShapeSlot* pSlot = nullptr;   // the shape's slot of the pass
    u32 lod = 0;
    u32 drawFlags = 0;
};
using ShapeDrawFunction = sead::IDelegate1<const ShapeDrawRecord&>;

struct JobShapeItem {
    virtual ~JobShapeItem() = default;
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
    ShapeDrawFunction* pDrawFunction = nullptr;   // the terrain's and foliage's shapes: what draws them
    static constexpr s32 kLodLimitShift = 4;
    static constexpr u32 kLodLimitMask = 0xf;
    static constexpr s64 kNoEntry = -1;

    /// The item's draw of a record: by default DrawOcclusionHelper (the material, then the path the draw flags choose)
    virtual void Draw(JobDrawContext& ctx, u32 lod, u32 drawFlags) const;
    virtual u32 BindMaterial(JobDrawContext* pCtx) const { return 1; }
};

struct JobDrawContext {
    u64 passWord = 0;
    const JobRenderPass* pPass = nullptr;
    agl::JobHolder* pJob = nullptr;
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

struct JobMaskResult {
    u32 mask = 0;
    u32 drawFlags = 0;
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

/// The observer's listener (the engine's delegate: an object and its member function)
struct JobObserverListener {
    virtual ~JobObserverListener() = default;
    virtual void Invoke(const JobObserverEvent& event) const = 0;
};

/// The pass's observer of its state class binds: whether it observes, and the event's delivery (by default to its
/// listener)
struct JobPassObserver {
    virtual ~JobPassObserver() = default;
    const JobObserverListener* pListener = nullptr;

    virtual bool IsEnabled() const { return true; }
    virtual void Notify(const JobObserverEvent& event) const {
        if (pListener != nullptr) pListener->Invoke(event);
    }
};

struct JobPolygonOffset {
    f32 units = 0.0f;
    f32 factor = 0.0f;
};

struct JobPassBindState {
    const JobPolygonOffset* pPolygonOffsets = nullptr;
    const JobPassObserver* pObserver = nullptr;   // (the pass's observer, E+0x568)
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

u64 SetupJobContext(JobContext& ctx, const JobPass& pass, const RenderPassKey& key, const JobContextInputs& in);
void CopyDrawContextValues(JobDrawContext& out, const JobContext& ctx);

/// The job mask (the record loop clone) and the draw flags; sets the pass's line width and point size and its first
/// view. The mask's bit 0: the key's per-shape draw is bound.
JobMaskResult ComputeJobMask(JobDrawContext& ctx, JobRenderPass& pass, const RenderPassKey& key, const JobDrawQueue& queue);

void DispatchJobRecords(JobDrawContext& ctx, const RenderPassKey& key, const JobDrawQueue& queue,
                        const JobQueueRange& range, const JobMaskResult& mask);

void RunInlineRecordLoop(JobDrawContext& ctx, const JobQueueRecord* const* ppRecords, s64 first, s64 end,
                         u32 itemMask, u32 drawFlags);

void RunPlainRecordLoop(JobDrawContext& ctx, JobStateBindContext& sb, const JobPassBindState& pass,
                        const JobQueueRecord* const* ppRecords, s32 count, u32 itemMask, u32 drawFlags);

void RunHelperRecordLoop(JobDrawContext& ctx, const JobQueueRecord* const* ppRecords, s32 count, u32 itemMask,
                         u32 drawFlags);

void RunGatedRecordLoop(JobDrawContext& ctx, const JobQueueRecord* const* ppRecords, s32 count, u32 itemMask,
                        u32 drawFlags);

/// The draw of a shape that another system draws: the geometry mode, the material bind, then the item's delegate
void DrawShapeByItem(const JobShapeItem& item, JobDrawContext& ctx, u32 lod, u32 drawFlags);
void DrawOcclusionHelper(const JobShapeItem& item, JobDrawContext& ctx, u32 lod, u32 drawFlags);

inline void JobShapeItem::Draw(JobDrawContext& ctx, u32 lod, u32 drawFlags) const {
    DrawOcclusionHelper(*this, ctx, lod, drawFlags);
}

bool DrawPathChoose(const JobDrawContext& ctx, const JobShapeItem& item, u32 lod, u32 drawFlags, s32* pTriangles);

const JobProgramEntry* SelectMaterialBindEntry(const JobDrawContext& ctx, const JobShapeItem& item);

}  // namespace gsys
