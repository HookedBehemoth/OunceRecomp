#pragma once

#include "gsys/gsys_ModelUnit.h"
#include "gsys/gsys_Occluder.h"
#include "nn/types.h"
#include "sead/sead_BoundBox.h"
#include "sead/sead_Frustum.h"

namespace gsys {

// ---- Camera world bounds & records ------------------------------------------

struct CameraWorldBounds {
    f32 planes[6][4] = {};        // +0x00
    sead::BoundBox3f bounds{};    // +0x60
};
static_assert(sizeof(CameraWorldBounds) == 0x78);
static_assert(NN_OFFSETOF(CameraWorldBounds, bounds) == 0x60);

struct ViewCamera {
    u8 reserved00[0x08] = {};              // +0x000
    f32 sidePlanes[4][4] = {};             // +0x008
    u8 reserved48[0x60] = {};              // +0x048
    f32 viewRows[3][4] = {};               // +0x0a8
    u8 reservedd8[0x30] = {};              // +0x0d8
    f32 viewColumns[4][4] = {};            // +0x108
    f32 projection[4][4] = {};             // +0x148
    f32 inverseProjection[4][4] = {};      // +0x188
    f32 nearDistance = 0.0f;               // +0x1c8
    f32 farDistance = 0.0f;                // +0x1cc
    u8 reserved1d0[0x10] = {};             // +0x1d0
    f32 invTanHalfFovy = 0.0f;             // +0x1e0
    f32 fadeScale = 0.0f;                  // +0x1e4
    u8 reserved1e8[0x08] = {};             // +0x1e8
    CameraWorldBounds worldBounds{};       // +0x1f0
    u8 reserved268[0x28] = {};             // +0x268
    sead::CameraVolume cullVolume{};       // +0x290
};
static_assert(sizeof(ViewCamera) == 0x378);
static_assert(NN_OFFSETOF(ViewCamera, sidePlanes) == 0x008);
static_assert(NN_OFFSETOF(ViewCamera, viewRows) == 0x0a8);
static_assert(NN_OFFSETOF(ViewCamera, viewColumns) == 0x108);
static_assert(NN_OFFSETOF(ViewCamera, nearDistance) == 0x1c8);
static_assert(NN_OFFSETOF(ViewCamera, farDistance) == 0x1cc);
static_assert(NN_OFFSETOF(ViewCamera, invTanHalfFovy) == 0x1e0);
static_assert(NN_OFFSETOF(ViewCamera, fadeScale) == 0x1e4);
static_assert(NN_OFFSETOF(ViewCamera, worldBounds) == 0x1f0);
static_assert(NN_OFFSETOF(ViewCamera, cullVolume) == 0x290);

/// One entry of the view's camera record array (0x480 bytes): the camera at +0x60.
struct ViewCameraRecord {
    u8 reserved000[0x60] = {};    // +0x000
    ViewCamera camera{};          // +0x060
    u8 reserved3d8[0xa8] = {};    // +0x3d8
};
static_assert(sizeof(ViewCameraRecord) == 0x480);
static_assert(NN_OFFSETOF(ViewCameraRecord, camera) == 0x060);

using CameraRecord = ViewCamera;
using CubeFaceCamera = ViewCamera;
using PassViewCamera = ViewCamera;
using ShapeListCamera = ViewCamera;

bool TestCameraAabb(const CameraWorldBounds& c, const f32 mn[3], const f32 mx[3]);
u32 TestCameraAabb5(const CameraWorldBounds& c, const f32 lo[3], const f32 hi[3]);
bool TestCubeFaceSphere(const ViewCamera& c, const f32 s[4]);

// ---- Flags & masks ----------------------------------------------------------

/// The record's view mask (ModelViewRecord::mask, InstanceViewRecord::visibilityMask).
namespace ModelViewMask {
constexpr u32 kView = 1u << 0;
constexpr u32 kCamera0Views = 3u;        // a record of camera index 0 owns bits 0 and 1 (else 1 << index)
constexpr s32 kSecondCameraBit = 3;      // the view's second camera (camera slot 3) also sees it
constexpr u32 kSecondCamera = 1u << kSecondCameraBit;
constexpr s32 kCascade0Bit = 5;          // bits 5..8: the shadow cascades
constexpr u32 kCascade0 = 1u << kCascade0Bit;
constexpr u32 kCascades = 0xfu << kCascade0Bit;
constexpr u32 kBit9 = 1u << 9;
}  // namespace ModelViewMask

/// ModelViewCullParams::flags.
namespace ModelCullFlag {
constexpr s32 kSecondCameraBit = 1;      // with ModelViewFlag::kSecondCameraBit: test the second camera
constexpr s32 kKeepEmptyBit = 2;         // keep a record whose mask is 0 (it still gets a LOD)
constexpr s32 kCubeFacesBit = 5;         // the cube cull runs
}  // namespace ModelCullFlag

/// ModelView::flags.
namespace ModelViewFlag {
constexpr s32 kCascadeIndexBit = 0;
constexpr s32 kSecondCameraBit = 1;
constexpr s32 kRecordFlag5Bit = 3;
}  // namespace ModelViewFlag

/// ModelView::cullBits.
namespace ModelViewCullBit {
constexpr s32 kMaskBit9Bit = 4;          // sets ModelViewMask::kBit9 in the record's full mask
constexpr s32 kCascadesBit = 5;          // the model's cascade bits 0..3 go into the record's mask bits 5..8
}  // namespace ModelViewCullBit

namespace ModelCullFlags {
constexpr s32 kOccluderBit = 4;
constexpr u32 kOccluder = 1u << kOccluderBit;
constexpr u32 kLodCount = 1u << 5;
constexpr s32 kRecordFlags8Bit = 8;
}  // namespace ModelCullFlags

/// ModelViewRecord::flags.
namespace ModelRecordFlag {
constexpr u8 kHadFlaggedInstance = 1u << 0;
constexpr s32 kNearDepthBit = 1;         // z + r below ModelView::nearFlagDepth
constexpr u8 kNearDepth = 1u << kNearDepthBit;
constexpr s32 kFlags8Bit3Bit = 3;
constexpr u8 kFlags8Bit3 = 1u << kFlags8Bit3Bit;
constexpr u8 kFlags8Bits = 0x18u;
constexpr s32 kView5Bit = 5;             // from ModelViewFlag::kRecordFlag5Bit
constexpr s32 kCascadeTestBit = 6;       // the cascade tests run (from ModelViewCullBit::kCascadesBit)
constexpr u8 kCascadeTest = 1u << kCascadeTestBit;
}  // namespace ModelRecordFlag

/// The model's query flags (ModelUnit::state, +0x12).
namespace ModelQueryFlag {
constexpr s32 kMoveSphereBit = 2;        // the query object may move the sphere
constexpr u16 kMoveSphere = 1u << kMoveSphereBit;
constexpr s32 kMoveBoxBit = 3;           // the query object may move the box
constexpr u16 kMoveBox = 1u << kMoveBoxBit;
}  // namespace ModelQueryFlag

namespace ModelInstanceFlag {
constexpr u16 kDraw = 1u << 0;
constexpr s32 kContextBit = 3;
constexpr u16 kContext = 1u << kContextBit;
constexpr u16 kLodChanged = 1u << 5;
constexpr s32 kHasRecordsBit = 6;
constexpr u16 kHasRecords = 1u << kHasRecordsBit;
constexpr s32 kEntryFrom90Bit = 9;
constexpr u16 kEntryFrom90 = 1u << kEntryFrom90Bit;
}  // namespace ModelInstanceFlag

constexpr u32 kModelCascadeBits = 0xfu;
constexpr u32 kRecordUnk14Initial = 0xffffffffu;
constexpr u32 kRecordUnk14Culled = 1u << 29;

enum class ModelQueryKind : u32 {
    kSphere = 2,   // the sphere copy
    kBox = 3,      // the box min / max copies
};

// ---- Bookkeeping (query pool, LOD flush, cull arena) ------------------------

struct GpuMemoryBase {
    u64 address = 0;
};

struct GpuMemoryPool {
    virtual ~GpuMemoryPool() = default;
    u8* pCpuMap = nullptr;
    u32 unk10c = 0;
    const GpuMemoryBase* pBase = nullptr;

    virtual u32 GetFlags() const { return 0; }
    virtual void FlushMappedRange(u64 offset, u64 size) const {}
    virtual void InvalidateMappedRange(u64 offset, u64 size) const {}
};

constexpr u32 kMemoryPoolCpuCachedBit = 2;

/// The pool's report storage (QueryPool +0x28): the memory pool and the offset of the reports in it.
struct QueryReportSource {
    u64 reserved00 = 0;                       // +0x00
    u64 baseOffset = 0;                       // +0x08
    const GpuMemoryPool* pMemory = nullptr;   // +0x10
};
static_assert(sizeof(QueryReportSource) == 0x18);

struct QueryBlock {
    u8 reserved00[0x08] = {};                       // +0x00
    u32 reportBytes = 0;                            // +0x08
    u16 slotsPerRow = 0;                            // +0x0c
    u8 unk0e = 0;                                   // +0x0e
    u8 row = 0;                                     // +0x0f
    u8 reserved10 = 0;                              // +0x10
    u8 state = 0;                                   // +0x11
    u16 nearViews = 0;                              // +0x12
    u8 reserved14[4] = {};                          // +0x14
    u32 flagCount = 0;                              // +0x18
    u32 reserved1c = 0;                             // +0x1c
    u8* pSlotFlags = nullptr;                       // +0x20
    u32 slotTotal = 0;                              // +0x28
    u32 issueFrame = 0;                             // +0x2c
    u64 reportOffset = 0;                           // +0x30
    u32 poolWord = 0;                               // +0x38
    u32 reserved3c = 0;                             // +0x3c
    const GpuMemoryPool* pMemory = nullptr;         // +0x40
    const QueryReportSource* pReportSource = nullptr;  // +0x48
    u64 buffer = 0;                                 // +0x50: the report buffer (nn::gfx::Buffer); its first word
    u8 reserved58[0x28] = {};                       // +0x58
    static constexpr u8 kSlotIssued = 1;

    u64 GetBufferAddress() const { return buffer; }
};
static_assert(sizeof(QueryBlock) == 0x80);
static_assert(NN_OFFSETOF(QueryBlock, reportBytes) == 0x08);
static_assert(NN_OFFSETOF(QueryBlock, slotsPerRow) == 0x0c);
static_assert(NN_OFFSETOF(QueryBlock, unk0e) == 0x0e);
static_assert(NN_OFFSETOF(QueryBlock, row) == 0x0f);
static_assert(NN_OFFSETOF(QueryBlock, state) == 0x11);
static_assert(NN_OFFSETOF(QueryBlock, nearViews) == 0x12);
static_assert(NN_OFFSETOF(QueryBlock, flagCount) == 0x18);
static_assert(NN_OFFSETOF(QueryBlock, pSlotFlags) == 0x20);
static_assert(NN_OFFSETOF(QueryBlock, slotTotal) == 0x28);
static_assert(NN_OFFSETOF(QueryBlock, issueFrame) == 0x2c);
static_assert(NN_OFFSETOF(QueryBlock, reportOffset) == 0x30);
static_assert(NN_OFFSETOF(QueryBlock, poolWord) == 0x38);
static_assert(NN_OFFSETOF(QueryBlock, pMemory) == 0x40);
static_assert(NN_OFFSETOF(QueryBlock, pReportSource) == 0x48);
static_assert(NN_OFFSETOF(QueryBlock, buffer) == 0x50);

/// Engine functions on the block's report buffer (+0x50): its finalization, and its initialization on the pool's
/// memory (the buffer info's device, defaults and storage, then nn::gfx::Buffer::Initialize).
void FinalizeQueryBuffer(QueryBlock& block);
void InitializeQueryBuffer(QueryBlock& block, u64 device, const GpuMemoryPool* pMemory, u64 offset, u32 size);

constexpr u8 kQueryBlockBufferLive = 1u << 0;
constexpr u8 kQuerySlotIssued = 1u << 0;
constexpr u32 kQueryReadbackLatency = 2;

struct QueryPool {
    u8 reserved00[0x08] = {};       // +0x00
    u32 capacity = 0;               // +0x08
    u32 frameCursor[3] = {};        // +0x0c
    u32 cursor = 0;                 // +0x18
    u32 reserved1c = 0;             // +0x1c
    u32 allocatedSlots = 0;         // +0x20
    u8 reserved24[0x04] = {};       // +0x24
    QueryReportSource source{};     // +0x28
    u8 reserved40[0x28] = {};       // +0x40
    u32 flagCapacity = 0;           // +0x68
    u32 reserved6c = 0;             // +0x6c
    u8* pFlags = nullptr;           // +0x70
    u8 reserved78[0x60] = {};       // +0x78
    u32 blockRingSize = 0;          // +0xd8
    u32 blockMark[3] = {};          // +0xdc
    u32 blockIndex = 0;             // +0xe8
    u32 status = 0;                 // +0xec
    u32 allocationCount = 0;        // +0xf0
    u8 reservedf4[0x34] = {};       // +0xf4
    u32 blockCount = 0;             // +0x128
    u32 reserved12c = 0;            // +0x12c
    QueryBlock* pBlocks = nullptr;  // +0x130
    u32 frameSlot = 0;              // +0x138
    u32 reserved13c = 0;            // +0x13c
};
static_assert(sizeof(QueryPool) == 0x140);
static_assert(NN_OFFSETOF(QueryPool, capacity) == 0x08);
static_assert(NN_OFFSETOF(QueryPool, frameCursor) == 0x0c);
static_assert(NN_OFFSETOF(QueryPool, cursor) == 0x18);
static_assert(NN_OFFSETOF(QueryPool, allocatedSlots) == 0x20);
static_assert(NN_OFFSETOF(QueryPool, source) == 0x28);
static_assert(NN_OFFSETOF(QueryPool, flagCapacity) == 0x68);
static_assert(NN_OFFSETOF(QueryPool, pFlags) == 0x70);
static_assert(NN_OFFSETOF(QueryPool, blockRingSize) == 0xd8);
static_assert(NN_OFFSETOF(QueryPool, blockMark) == 0xdc);
static_assert(NN_OFFSETOF(QueryPool, blockIndex) == 0xe8);
static_assert(NN_OFFSETOF(QueryPool, status) == 0xec);
static_assert(NN_OFFSETOF(QueryPool, allocationCount) == 0xf0);
static_assert(NN_OFFSETOF(QueryPool, blockCount) == 0x128);
static_assert(NN_OFFSETOF(QueryPool, pBlocks) == 0x130);
static_assert(NN_OFFSETOF(QueryPool, frameSlot) == 0x138);

constexpr u32 kQueryPoolOverflow = 1u << 0;

struct QueryAllocGlobals {
    u64 device = 0;
    u32* pLiveBuffers = nullptr;
    u32 frame = 0;
};

struct LodBuffer {
    virtual ~LodBuffer() = default;
    u8* pCpuMap = nullptr;
    u64 poolOffset = 0;
    const GpuMemoryPool* pPool = nullptr;
    u32 elementSize = 0;
    u16 unk48 = 0;
    u8 unk4a = 0;
    u32 fieldAlignment = 0;

    virtual s32 GetAlignment() const { return 0x100; }
};

struct LodFlushGlobals {
    u32 lodMemberOffset = 0;   // the LOD word's offset in the instance's uniform block
};

namespace InstanceStateBit {
constexpr u64 kSlot1 = 1ull << 8;
constexpr u64 kSlot0 = 1ull << 26;
constexpr u64 kNotSlot2 = 1ull << 44;
}  // namespace InstanceStateBit

struct CullArenaSlot {
    u32 unk00 = 0;
    u32 unk04 = 0;
    u32 unk08 = 0;
    u32 unk0c = 0;
    u64 cursor = 0;
};

struct ArenaGlobals {
    virtual ~ArenaGlobals() = default;
    CullArenaSlot* pSlots = nullptr;
    u32 coreTlsSlot = 0;

    virtual u64 GetTlsValue(u32 slot) const { return 0; }
    virtual s32 GetCurrentCoreNumber() const { return 0; }
};

// ---- Instances & visible list -----------------------------------------------

struct UniformObject;
using QueryReportBlock = QueryBlock;
using InstanceConditionalBlock = QueryBlock;
struct JobDrawContext;
struct JobShapeItem;
struct NearViewBits;
struct ModelQuery;
struct InstanceQuery;
struct ModelCubeQuery;
struct ModelCubeFaceSet;

struct ModelQueryObject {
    virtual ~ModelQueryObject() = default;
    virtual u32 Gate() const { return 1; }
    virtual void AdjustModel(ModelQuery& args) const {}
    virtual void AdjustInstance(InstanceQuery& args) const {}
    virtual void AdjustCube(ModelCubeQuery& args) const {}
};

struct ModelInstance {
    u8 reserved00[0x08] = {};                         // +0x00
    InstanceViewRecord* pViewRecords = nullptr;       // +0x08
    const UniformObject* pUniformObject = nullptr;    // +0x10
    const LodInstanceResource* pResource = nullptr;   // +0x18
    const LodBuffer* pLodBuffer = nullptr;            // +0x20
    const f32* pWorldSphere = nullptr;                // +0x28
    u8 reserved30[0x3c] = {};                         // +0x30
    u32 lodNibbles = 0;                               // +0x6c
    u32 viewMask = 0;                                 // +0x70
    u32 reserved74 = 0;                               // +0x74
    u64 unk78 = 0;                                    // +0x78
    u32 unk80 = 0;                                    // +0x80
    u16 unk84 = 0;                                    // +0x84
    u16 flags = 0;                                    // +0x86
    u16 unk88 = 0;                                    // +0x88
    u8 reserved8a[6] = {};                            // +0x8a
    InstanceConditionalBlock* pConditionalBlock = nullptr;  // +0x90
    u8 reserved98[8] = {};                            // +0x98
};
static_assert(sizeof(ModelInstance) == 0xa0);
static_assert(NN_OFFSETOF(ModelInstance, pViewRecords) == 0x08);
static_assert(NN_OFFSETOF(ModelInstance, pUniformObject) == 0x10);
static_assert(NN_OFFSETOF(ModelInstance, pResource) == 0x18);
static_assert(NN_OFFSETOF(ModelInstance, pWorldSphere) == 0x28);
static_assert(NN_OFFSETOF(ModelInstance, lodNibbles) == 0x6c);
static_assert(NN_OFFSETOF(ModelInstance, viewMask) == 0x70);
static_assert(NN_OFFSETOF(ModelInstance, unk78) == 0x78);
static_assert(NN_OFFSETOF(ModelInstance, unk80) == 0x80);
static_assert(NN_OFFSETOF(ModelInstance, unk84) == 0x84);
static_assert(NN_OFFSETOF(ModelInstance, flags) == 0x86);
static_assert(NN_OFFSETOF(ModelInstance, unk88) == 0x88);
static_assert(NN_OFFSETOF(ModelInstance, pConditionalBlock) == 0x90);

struct ModelVisibleEntry {
    const UniformObject* pUniformObject = nullptr;
    const InstanceConditionalBlock* pConditionalBlock = nullptr;
    QueryReportBlock* pQueryBlock = nullptr;
    u32 querySlotCount = 0;
    u32 visibilityMask = 0;
    u32 unk20 = 0;
    u16 slot = 0;
    u8 lod = 0;
};

struct ModelVisibleList {
    s32 count = 0;
    ModelVisibleEntry* pEntries = nullptr;
};

struct ModelInstanceSet {
    virtual ~ModelInstanceSet() = default;
    ModelInstance* const* ppInstances = nullptr;
    u16 instanceCount = 0;
    u32 viewCount = 0;
    ModelVisibleList* pVisibleLists = nullptr;

    virtual u64 ResolveVirtualDrawer(s64 thisAdjust, u64 offset) const { return offset; }
    virtual void CallDrawer(u64 function, s64 thisAdjust, JobDrawContext* pCtx, const JobShapeItem* pItem, u32 lod,
                            u32 mask) const {}
};

struct NearViewBits {
    u16 nearViews = 0;
};

struct QueryObject {
    u32 passedViews = 0;
    u32 passedViewsSecond = 0;
};

struct QueryGlobals {
    u32 frame = 0;
    QueryPool* pPool = nullptr;
    const QueryAllocGlobals* pAlloc = nullptr;
};

// ---- Cascades & readback ----------------------------------------------------

constexpr s32 MaxCascadePlanes = 0x18;

/// A cascade record's cull planes (ShadowCascadeRecord +0x490): the count, then up to 24 planes (n, d).
struct ShadowCascadePlanes {
    s32 planeCount = 0;
    f32 planes[MaxCascadePlanes][4] = {};
};
static_assert(sizeof(ShadowCascadePlanes) == 0x184);

struct ModelCascadeSet {
    virtual ~ModelCascadeSet() = default;
    s32 cascadeCount = 0;
    u32 planesCount = 0;
    const ShadowCascadePlanes* pCascadePlanes = nullptr;
    u64 sphereFn = 0;
    s64 sphereAdjust = 0;
    u64 boxFn = 0;
    s64 boxAdjust = 0;

    virtual u64 GetVtableSlot(u64 offset) const { return offset; }
    virtual u32 CallCascadeTest(u64 fn, const f32* pGeom, u32 view, u32 arena) const { return 0; }
};

struct ModelCascadeContext {
    u32 setCount = 0;
    const ModelCascadeSet* pSets = nullptr;
    const f32* pSkipLimits = nullptr;
    u64 defaultSphereFn = 0;
    u64 defaultBoxFn = 0;
};

namespace ReadbackKind {
constexpr u8 kModel = 0;
constexpr u8 kInstance = 1;
}  // namespace ReadbackKind

struct ReadbackEntry {
    u8 kind = ReadbackKind::kModel;
    const void* pSubject = nullptr;
};

struct ReadbackQueue {
    u32 capacity = 0;
    ReadbackEntry* pEntries = nullptr;
    u32 counter = 0;
};

struct ReadbackRecord {
    u16 flags = 0;
    u8 queueIndex = 0;
    ReadbackQueue* pQueues = nullptr;
};

constexpr u32 kReadbackRequested = 0x600;

struct ReadbackSet {
    u32 recordCount = 0;
    ReadbackRecord* pRecords = nullptr;
};

// ---- Views & model views ----------------------------------------------------

struct ModelViewCullParams {
    u8 flags = 0;
    u8 cameraIndex = 0;
    u8 cullBits = 0;
    u8 unk31 = 0;
    s8 lodBias = 0;
};

/// One render pass of the view's cull slot.
struct CullViewPassRecord {
    u64 sortKeyMask = 0;            // +0x00
    const void* pEntries = nullptr;  // +0x08
    u8 reserved10[0x08] = {};       // +0x10
    s32 activeCount = 0;            // +0x18
    u32 drawCount = 0;              // +0x1c
    u8 reserved20[0x10] = {};       // +0x20
    u32 batchCount = 0;             // +0x30
    u8 reserved34[0xcc] = {};       // +0x34
};
static_assert(sizeof(CullViewPassRecord) == 0x100);
static_assert(NN_OFFSETOF(CullViewPassRecord, activeCount) == 0x18);
static_assert(NN_OFFSETOF(CullViewPassRecord, batchCount) == 0x30);

constexpr s32 ViewCameraCount = 28;
constexpr s32 ViewPassCount = 6;

/// The cull's view slot (0x830 bytes), set up per frame by SetupCullView.
struct ModelView {
    u16 viewIndex = 0;                                       // +0x000
    u8 flags = 0;                                            // +0x002: ModelViewFlag
    u8 unk03 = 0;                                            // +0x003: & ModelViewCullParams::unk31 into ModelViewRecord::unk18
    f32 nearFlagDepth = 0.0f;                                // +0x004
    f32 viewDepthLimit = 0.0f;                               // +0x008
    u32 cullMaskBits = 0;                                    // +0x00c
    u32 cullBits = 0;                                        // +0x010: ModelViewCullBit
    u32 reserved14 = 0;                                      // +0x014
    const ViewCamera* ppCameras[ViewCameraCount] = {};       // +0x018
    const sead::CameraVolume* ppCullVolumes[ViewCameraCount] = {};  // +0x0f8
    u8 reserved1d8[0x10] = {};                               // +0x1d8
    CullViewPassRecord passes[ViewPassCount] = {};           // +0x1e8
    u8 reserved7e8[0x30] = {};                               // +0x7e8
    const GridOccluder* pOccluder = nullptr;                 // +0x818
    const ViewCameraRecord* pCameraRecords = nullptr;        // +0x820
    const f32* pMainProjection = nullptr;                    // +0x828: the first camera's projection matrix

    const ViewCamera* GetSecondCamera() const { return ppCameras[3]; }
};
static_assert(sizeof(ModelView) == 0x830);
static_assert(NN_OFFSETOF(ModelView, viewIndex) == 0x000);
static_assert(NN_OFFSETOF(ModelView, flags) == 0x002);
static_assert(NN_OFFSETOF(ModelView, unk03) == 0x003);
static_assert(NN_OFFSETOF(ModelView, nearFlagDepth) == 0x004);
static_assert(NN_OFFSETOF(ModelView, viewDepthLimit) == 0x008);
static_assert(NN_OFFSETOF(ModelView, cullMaskBits) == 0x00c);
static_assert(NN_OFFSETOF(ModelView, cullBits) == 0x010);
static_assert(NN_OFFSETOF(ModelView, ppCameras) == 0x018);
static_assert(NN_OFFSETOF(ModelView, ppCullVolumes) == 0x0f8);
static_assert(NN_OFFSETOF(ModelView, passes) == 0x1e8);
static_assert(NN_OFFSETOF(ModelView, pOccluder) == 0x818);
static_assert(NN_OFFSETOF(ModelView, pCameraRecords) == 0x820);
static_assert(NN_OFFSETOF(ModelView, pMainProjection) == 0x828);

using FirstView = ModelView;

/// The cull's record of one model and view.
struct ModelViewRecord {
    const ModelView* pView = nullptr;                    // +0x00
    const ModelViewCullParams* pModelParams = nullptr;   // +0x08
    u32 mask = 0;                                        // +0x10: ModelViewMask
    u32 unk14 = 0;                                       // +0x14
    u8 unk18 = 0;                                        // +0x18
    u8 biasedLod = 0;                                    // +0x19
    u8 lod = 0;                                          // +0x1a
    u8 flags = 0;                                        // +0x1b: ModelRecordFlag
    f32 maxDepth = 0.0f;                                 // +0x1c
    f32 fade = 1.0f;                                     // +0x20
    u32 fullMask = 0;                                    // +0x24: the mask before the tests
    f32 screenSize = 0.0f;                               // +0x28
    u8 minLod = 0;                                       // +0x2c
    u32 occluderBits = 0;                                // +0x30
};
static_assert(NN_OFFSETOF(ModelViewRecord, mask) == 0x10);
static_assert(NN_OFFSETOF(ModelViewRecord, flags) == 0x1b);
static_assert(NN_OFFSETOF(ModelViewRecord, fade) == 0x20);
static_assert(NN_OFFSETOF(ModelViewRecord, fullMask) == 0x24);
static_assert(NN_OFFSETOF(ModelViewRecord, minLod) == 0x2c);
static_assert(NN_OFFSETOF(ModelViewRecord, occluderBits) == 0x30);

struct ModelLodBlock {
    LodTable lodTable{};          // +0x00
    InstanceViewRecord record{};  // +0x50
    u8 reserved90[0x70] = {};     // +0x90
};
static_assert(sizeof(ModelLodBlock) == 0x100);
static_assert(NN_OFFSETOF(ModelLodBlock, record) == 0x50);

struct ViewsInstanceSet {
    u16 instanceCount = 0;
    f32 box[6] = {};
    f32 sphere[4] = {};
    const void* pCullSet = nullptr;
};

namespace ViewsModelFlag {
constexpr s32 kNoViewsBit = 9;
}  // namespace ViewsModelFlag

struct CullCalc;

struct ViewsModel {
    virtual ~ViewsModel() = default;
    const void* pSelf = nullptr;
    u16 flags = 0;
    u16 queryFlags = 0;
    u8 lodCount = 0;
    const ModelViewCullParams* pParams = nullptr;
    ModelLodBlock* pLodBlocks = nullptr;
    ViewsInstanceSet* pInstanceSet = nullptr;
    NearViewBits* pNearViewBits = nullptr;
    const f32* pSphere = nullptr;
    const SceneLodSettings* pLodOwner = nullptr;
    const ModelQueryObject* pQueryObject = nullptr;
    const ModelUnit* pUnit = nullptr;

    virtual s32 GetQueryCount() const { return 0; }
    virtual QueryObject* GetQueryObject(s32 j) const { return nullptr; }
    virtual u32 CallInstancesView(u32 entry, ModelViewRecord& r, s32 count, const CullCalc* pCalc, u32 flags16,
                                  s32 arena) const {
        return 0;
    }
};

struct CullCalc {
    u32 readbackCount = 0;
    ReadbackRecord* pReadback = nullptr;
    ModelCascadeContext cascades{};
    const void* pSelf = nullptr;
};

struct ViewsGlobals {
    LodGlobals lod{};
    QueryGlobals query{};
};

struct ModelQuery {
    ModelQueryKind kind{};
    const ViewsModel* pModel = nullptr;
    u64 unk10 = 0;
    u64 unk18 = 0;
    u32 viewIndex = 0;
    const ViewCamera* pCamera = nullptr;
    f32* pSphere = nullptr;
    f32* pBoxMin = nullptr;
    f32* pBoxMax = nullptr;
};

struct ModelInstanceCullModel {
    virtual ~ModelInstanceCullModel() = default;
    u16 queryFlags = 0;
    u8 lodCount = 0;
    const ModelViewCullParams* pParams = nullptr;
    const ModelLodBlock* pLodBlocks = nullptr;   // one per view
    ModelInstanceSet* pInstanceSet = nullptr;
    const SceneLodSettings* pLodOwner = nullptr;
    const ModelQueryObject* pQueryObject = nullptr;

    virtual s32 GetQueryCount() const { return 0; }
    virtual QueryObject* GetQueryObject(s32 j) const { return nullptr; }
};

struct InstanceQuery {
    ModelQueryKind kind = ModelQueryKind::kSphere;
    const ModelInstanceCullModel* pModel = nullptr;
    const ModelInstance* pInstance = nullptr;
    u64 unk18 = 0;
    u32 viewIndex = 0;
    const CameraRecord* pCamera = nullptr;
    f32* pSphere = nullptr;
    u64 unk38 = 0;
    u64 unk40 = 0;
};

struct ModelInstanceCullArgs {
    const ModelInstanceCullModel* pModel = nullptr;
    const void* pSelf = nullptr;
    ModelViewRecord* pRecord = nullptr;
    s32 count = 0;
    ReadbackSet* pReadback = nullptr;
    const ModelCascadeContext* pCascades = nullptr;
    u32 flags = 0;
    s32 arena = 0;
};

struct ModelInstanceCullGlobals {
    ModelVisibleEntry* pArenaCursor = nullptr;
    u32 frameParity = 0;
    LodFlushGlobals lodFlush{};
    const ArenaGlobals* pArena = nullptr;
};

// ---- Cube cull types --------------------------------------------------------

struct CubeInstanceSetBounds {
    sead::BoundBox3f bounds{};
};

struct ModelCubeShapeVtable {
    u64 keyFn = 0;
};

struct ModelCubeModel;

struct ModelCubeShape {
    virtual ~ModelCubeShape() = default;
    const ModelCubeShapeVtable* pVtable = nullptr;
    const ModelCubeModel* pModel = nullptr;   // +0x08: the owner model (its material table)
    u16 materialIndex = 0;                    // +0x1a
    u16 drawFlags = 0;                        // +0x1e: bit 2 goes to the record's lodMaterial bit 4
    u8 sortSubKey = 0;                        // +0x20: the key's low field
    u16 sortGroup = 0;                        // +0x22: the key's high field
    s32 keyMiddle = 0;                        // [+0x68]+0x1f8: the key's middle field
    const void* pHostItem = nullptr;

    virtual s32 GetKey() const { return 0; }
};

/// MaterialSetEntry::state bits 2..3: the material casts into the cube map.
constexpr u32 MaterialCastsIntoCube = 0xcu;
/// ModelCubeModelParams::cubeLists: key list sel sets bit 5 + sel.
constexpr u32 CubeListBit0 = 1u << 5;

/// The model's pass parameters as the cube cull reads them ([model+0x38], PassMaterialSet).
struct ModelCubeModelParams {
    const MaterialSetEntry* pMaterials = nullptr;   // +0x08
    u32 cubeLists = 0;                              // +0x18
};

struct ModelCubeModelVtable {
    u64 cubeCull = 0;
    u64 shapeAt = 0;
};

struct ModelCubeModel {
    virtual ~ModelCubeModel() = default;
    const ModelCubeModelVtable* pVtable = nullptr;
    u32 viewResult = 0;
    u16 queryFlags = 0;
    u8 lodCount = 0;
    ModelCubeModelParams* pParams = nullptr;
    const CubeInstanceSetBounds* pInstanceSet = nullptr;
    const f32* pSphere = nullptr;
    const ModelQueryObject* pQueryObject = nullptr;
    u16 shapeCount = 0;
    const u16* pShapeIndices = nullptr;
    u8 paramFlags = 0;

    virtual const ModelCubeShape* GetShapeAt(u16 idx) const { return nullptr; }
    virtual u32 CullCubeFaces(ModelCubeFaceSet& set, bool box) { return 0; }
};

struct ModelCubeShadowRecord {
    u64 key = 0;                             // +0x00: sortGroup << 48 | (sortSubKey | keyMiddle << 8) << 12
    u32 faceMask = 0;                        // +0x08
    u16 unk0c = 0;                           // +0x0c
    u16 lodMaterial = 0;                     // +0x0e: (lod & 0xf) << 6 | drawFlags bit 2 << 2 | the material nibble
    const ModelCubeShape* pShape = nullptr;  // +0x10
};
static_assert(sizeof(ModelCubeShadowRecord) == 0x18);
static_assert(NN_OFFSETOF(ModelCubeShadowRecord, faceMask) == 0x08);
static_assert(NN_OFFSETOF(ModelCubeShadowRecord, lodMaterial) == 0x0e);
static_assert(NN_OFFSETOF(ModelCubeShadowRecord, pShape) == 0x10);

struct ModelCubeRecordBuffer {
    s32 capacity = 0;
    ModelCubeShadowRecord* pRecords = nullptr;
};

struct ModelCubeKeyList {
    s32 count = 0;
    ModelCubeShadowRecord** ppEntries = nullptr;
};

struct ModelCubeFaceSet {
    s32 faceCount = 0;
    s32 lodLimit = 0;
    const CubeFaceCamera* const* ppFaceCameras = nullptr;
    s32* pRecordCounter = nullptr;
    ModelCubeRecordBuffer* pRecordBuffer = nullptr;
    ModelCubeKeyList* pKeyLists[2] = {};
};

struct ModelCubeQuery {
    ModelQueryKind kind{};
    const ModelCubeModel* pModel = nullptr;
    u64 unk10 = 0;
    u64 unk18 = 0;
    u32 faceIndex = 0;
    const CubeFaceCamera* pCamera = nullptr;
    f32* pSphere = nullptr;
    f32* pBoxMin = nullptr;
    f32* pBoxMax = nullptr;
};

struct ModelCubeGlobals {
    u64 defaultCubeCull = 0;
    u64 defaultShapeAt = 0;
    u64 defaultQueryGate = 0;
    u64 defaultShapeKey = 0;
};

// ---- Functions --------------------------------------------------------------

QueryBlock& AllocQueryBlock(QueryPool& pool, s32 slots, const QueryAllocGlobals& g);
bool ReadQueryResult(const QueryBlock& b, u64& res, s32 a2, s32 a3);
void FlushInstanceLod(ModelInstance& inst, const LodBuffer& b, const LodFlushGlobals& g);
void CommitCullArena(const ModelVisibleList& list, s32 arena, const ArenaGlobals& g);

void ChooseInstanceLod(InstanceViewRecord& rec, const LodQuery& query, const LodGlobals& globals);
void StoreModelInstanceLodNibble(ModelInstance& inst, u8 lod, u32 view, u32 parity);
void AddModelVisibleListEntry(ModelVisibleList& list, const ModelInstance& inst, s32 view, u32 mask, u8 lod);
void RotateQueryRecord(const ViewsModel* pModel, InstanceViewRecord& q, u32 view, s32 count,
                       bool pair, const QueryGlobals& g);
void RotateQueryRecord(const ModelInstanceCullModel* pModel, InstanceViewRecord& q, u32 view,
                       s32 count, bool pair, const QueryGlobals& g);

s32 AddModelCubeRecord(ModelCubeFaceSet& set, const ModelCubeShape& shape, u32 mask, u32 lod,
                       const ModelCubeGlobals& g);
u32 RunModelCubeCull(ModelCubeModel& model, ModelCubeFaceSet& set, bool box, const ModelCubeGlobals& g);

u32 TestModelCascadeBox(const ModelCascadeContext& ctx, f32 sizeMetric, u32 view, const f32 box[6], u32 mask,
                        u32 arena);
u32 TestModelCascadeSphere(const ModelCascadeContext& ctx, u32 view, u32 activeMask, const f32 sphere[4], u32 arena);
void TestModelSphereView(f32 viewZ, ModelViewRecord& rec, const f32 sphere[4], u32 cullFlags);
void CalcModelCascadeMaskSphere(f32 sizeMetric, ModelViewRecord& rec, const ModelCascadeContext& ctx,
                                const f32 sphere[4], u32 arena);
void CalcModelCascadeMaskBox(f32 sizeMetric, ModelViewRecord& rec, const ModelCascadeContext& ctx, const f32 box[6],
                             u32 arena);
void CalcModelCascadeMaskInstance(f32 sizeMetric, ModelViewRecord& rec, const ModelCascadeContext& ctx,
                                  const f32 sphere[4]);

u32 CallModelInstancesView(u32 entry, const ModelInstanceCullArgs& args, const LodGlobals& lg,
                           const ModelInstanceCullGlobals& cg, const QueryGlobals& qg);

u32 CallModelViews(u32 index, ViewsModel& model, const ModelView* pViews, s32 count, ModelViewRecord* pRecs,
                   CullCalc* pCalc, u32 mask, u64 flags, s32 arena, const ViewsGlobals& g);

}  // namespace gsys
