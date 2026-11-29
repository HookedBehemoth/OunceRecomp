#pragma once

#include "gsys/gsys_ModelUnit.h"
#include "gsys/gsys_Occluder.h"
#include "nn/types.h"

namespace gsys {

// ---- Camera world bounds & records ------------------------------------------

struct CameraWorldBounds {
    f32 planes[6][4] = {};
    f32 boxMin[3] = {};
    f32 boxMax[3] = {};
};

struct CameraRecord {
    f32 sidePlanes[4][4] = {};
    f32 viewRows[4][4] = {};
    f32 nearDistance = 0.0f;
    f32 farDistance = 0.0f;
    f32 invTanHalfFovy = 0.0f;
};

struct ViewCamera {
    CameraRecord record{};
    f32 fadeScale = 0.0f;
    CameraWorldBounds worldBounds{};
};

struct CubeFaceCamera {
    f32 sidePlanes[4][4] = {};
    f32 viewColumns[4][4] = {};
    f32 nearDistance = 0.0f;
    f32 farDistance = 0.0f;
    CameraWorldBounds worldBounds{};
};

bool TestCameraAabb(const CameraWorldBounds& c, const f32 mn[3], const f32 mx[3]);
u32 TestCameraAabb5(const CameraWorldBounds& c, const f32 lo[3], const f32 hi[3]);
bool TestCubeFaceSphere(const CubeFaceCamera& c, const f32 s[4]);

// ---- Flags & masks ----------------------------------------------------------

namespace ModelViewMask {
constexpr u32 kView = 1u << 0;
constexpr s32 kSecondCameraBit = 1;
constexpr u32 kSecondCamera = 1u << kSecondCameraBit;
constexpr u32 kCamera0Views = 3u;
constexpr s32 kCascade0Bit = 5;
constexpr u32 kCascade0 = 1u << kCascade0Bit;
constexpr u32 kCascades = 0xffu << kCascade0Bit;
constexpr u32 kBit9 = 1u << 9;
}  // namespace ModelViewMask

namespace ModelCullFlag {
constexpr s32 kSecondCameraBit = 1;
constexpr s32 kKeepEmptyBit = 4;
constexpr s32 kCubeFacesBit = 5;
}  // namespace ModelCullFlag

namespace ModelViewFlag {
constexpr s32 kSecondCameraBit = 1;
constexpr s32 kCascadeIndexBit = 3;
constexpr s32 kRecordFlag5Bit = 6;
}  // namespace ModelViewFlag

namespace ModelViewCullBit {
constexpr s32 kCascadesBit = 4;
constexpr s32 kMaskBit9Bit = 5;
}  // namespace ModelViewCullBit

namespace ModelCullFlags {
constexpr s32 kOccluderBit = 4;
constexpr u32 kOccluder = 1u << kOccluderBit;
constexpr u32 kLodCount = 1u << 5;
constexpr s32 kRecordFlags8Bit = 8;
}  // namespace ModelCullFlags

namespace ModelRecordFlag {
constexpr u8 kHadFlaggedInstance = 1u << 0;
constexpr s32 kNearDepthBit = 1;
constexpr u8 kNearDepth = 1u << kNearDepthBit;
constexpr s32 kCascadeTestBit = 2;
constexpr u8 kCascadeTest = 1u << kCascadeTestBit;
constexpr s32 kFlags8Bit3Bit = 3;
constexpr u8 kFlags8Bit3 = 1u << kFlags8Bit3Bit;
constexpr u8 kFlags8Bits = 0x18u;
constexpr s32 kView5Bit = 5;
}  // namespace ModelRecordFlag

namespace ModelQueryFlag {
constexpr s32 kMoveSphereBit = 10;
constexpr u16 kMoveSphere = 1u << kMoveSphereBit;
constexpr s32 kMoveBoxBit = 11;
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
constexpr u32 kRecordUnk14Culled = 1u;

enum class ModelQueryKind : u32 {
    kSphere = 0,
    kBox = 1,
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

struct QueryReportSource {
    u64 baseOffset = 0;
    const GpuMemoryPool* pMemory = nullptr;
};

struct QueryBlock {
    virtual ~QueryBlock() = default;
    u32 reportBytes = 0;
    u16 slotsPerRow = 0;
    u8 unk0e = 0;
    u8 row = 0;
    u8 state = 0;
    u32 flagCount = 0;
    u8* pSlotFlags = nullptr;
    u32 slotTotal = 0;
    u32 issueFrame = 0;
    u64 reportOffset = 0;
    u32 poolWord = 0;
    u64 buffer = 0;
    const GpuMemoryPool* pMemory = nullptr;
    const QueryReportSource* pReportSource = nullptr;
    static constexpr u8 kSlotIssued = 1;

    virtual void Finalize() {}
    virtual void InitializeStorage(u64 device, const GpuMemoryPool* pMem, u64 offset, u32 size) {}
    virtual u64 GetBufferAddress() const { return buffer; }
};

constexpr u8 kQueryBlockBufferLive = 1u << 0;
constexpr u8 kQuerySlotIssued = 1u << 0;
constexpr u32 kQueryReadbackLatency = 2;

struct QueryPool {
    u32 capacity = 0;
    u32 frameCursor[3] = {};
    u32 cursor = 0;
    u32 allocatedSlots = 0;
    QueryReportSource source{};
    u32 flagCapacity = 0;
    u8* pFlags = nullptr;
    u32 blockRingSize = 0;
    u32 blockMark[3] = {};
    u32 blockIndex = 0;
    u32 status = 0;
    u32 allocationCount = 0;
    u32 blockCount = 0;
    QueryBlock* pBlocks = nullptr;
    u32 frameSlot = 0;
};

constexpr u32 kQueryPoolOverflow = 1u << 0;

struct QueryAllocGlobals {
    u64 device = 0;
    u32* pLiveBuffers = nullptr;
    u32 frame = 0;
};

struct LodBufferVtable {
    u64 alignment = 0;
};

struct LodBuffer {
    virtual ~LodBuffer() = default;
    const LodBufferVtable* pVtable = nullptr;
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
    u64 defaultAlignmentFn = 0;
    u64 fieldAlignmentFn = 0;
    u32 lodMemberOffset = 0;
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
struct InstanceConditionalBlock;
struct JobDrawContext;
struct JobShapeItem;
struct QueryRecordTail;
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
    const LodInstanceResource* pResource = nullptr;
    const UniformObject* pUniformObject = nullptr;
    const f32* pWorldSphere = nullptr;
    u32 viewMask = 0;
    u64 unk78 = 0;
    u32 unk80 = 0;
    u16 unk84 = 0;
    u16 flags = 0;
    u16 unk88 = 0;
    const InstanceConditionalBlock* pConditionalBlock = nullptr;
    u32 lodNibbles = 0;
    InstanceViewRecord* pViewRecords = nullptr;
    QueryRecordTail* pRecordTails = nullptr;
    NearViewBits* pDepthBits = nullptr;
    const LodBuffer* pLodBuffer = nullptr;
};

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

struct QueryRecordTail {
    const QueryBlock* pPreviousBlock = nullptr;
    u32 previousSlotCount = 0;
    u64 resultSum = 0;
    f32 resultRatio = 0.0f;
    u32 readbackFrame = 0;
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

constexpr s32 kModelMaxCascadePlanes = 0x18;

struct ModelCascadePlanes {
    s32 planeCount = 0;
    f32 planes[kModelMaxCascadePlanes][4] = {};
};

struct ModelCascadeSet {
    virtual ~ModelCascadeSet() = default;
    s32 cascadeCount = 0;
    u32 planesCount = 0;
    const ModelCascadePlanes* pCascadePlanes = nullptr;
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

struct ModelView {
    u16 viewIndex = 0;
    u8 flags = 0;
    u8 unk03 = 0;
    f32 nearFlagDepth = 0.0f;
    f32 viewDepthLimit = 0.0f;
    u32 cullBits = 0;
    const ViewCamera* const* ppCameras = nullptr;
    const ViewCamera* pSecondCamera = nullptr;
    const GridOccluder* pOccluder = nullptr;
};

struct ModelViewRecord {
    const ModelView* pView = nullptr;
    const ModelViewCullParams* pModelParams = nullptr;
    u32 mask = 0;
    u32 unk14 = 0;
    u8 unk18 = 0;
    u8 biasedLod = 0;
    u8 lod = 0;
    u8 flags = 0;
    f32 maxDepth = 0.0f;
    u32 occluderBits = 0;
    u32 fullMask = 0;
    f32 screenSize = 0.0f;
    u8 minLod = 0;
    f32 fade = 1.0f;
};

struct ModelLodBlock {
    const u8* pLodTable = nullptr;
    InstanceViewRecord record{};
    QueryRecordTail queryTail{};
};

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
    const LodModelUnit* pUnit = nullptr;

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
    const u8* pLodTables = nullptr;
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
    f32 boxMin[3] = {};
    f32 boxMax[3] = {};
};

struct ModelCubeShapeVtable {
    u64 keyFn = 0;
};

struct ModelCubeShape {
    virtual ~ModelCubeShape() = default;
    const ModelCubeShapeVtable* pVtable = nullptr;
    u16 drawFlags = 0;
    u8 sortSubKey = 0;
    u16 sortGroup = 0;
    u32 materialIndex = 0;
    const void* pModel = nullptr;
    s32 keyMiddle = 0;
    const void* pHostItem = nullptr;

    virtual u32 GetKey() const { return 0; }
};

struct ModelCubeModelParams {
    const u8* pMaterials = nullptr;
    u32 cubeLists = 0;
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
    const ModelCubeShape* pShape = nullptr;
    u32 faceMask = 0;
    u32 reserved0c = 0;
    u64 key = 0;
    u16 lodMaterial = 0;
};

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

void StoreModelInstanceLodNibble(ModelInstance& inst, u8 lod, u32 view, u32 parity);
void AddModelVisibleListEntry(ModelVisibleList& list, const ModelInstance& inst, s32 view, u32 mask, u8 lod);
void RotateQueryRecord(const ViewsModel* pModel, InstanceViewRecord& q, QueryRecordTail& x, u32 view, s32 count,
                       bool pair, const QueryGlobals& g);
void RotateQueryRecord(const ModelInstanceCullModel* pModel, InstanceViewRecord& q, QueryRecordTail& x, u32 view,
                       s32 count, bool pair, const QueryGlobals& g);

s32 AddModelCubeRecord(ModelCubeFaceSet& set, const ModelCubeShape& shape, u32 mask, u32 lod,
                       const ModelCubeGlobals& g);
u32 RunModelCubeCull(ModelCubeModel& model, ModelCubeFaceSet& set, bool box, const ModelCubeGlobals& g);

u32 TestModelCascadeBox(const ModelCascadeContext& ctx, f32 sizeMetric, u32 view, const f32 box[6], u32 mask,
                        u32 arena);
u32 TestModelCascadeSphere(const ModelCascadeContext& ctx, u32 view, u32 activeMask, const f32 sphere[4], u32 arena);
void TestModelSphereViewRecord(f32 viewZ, ModelViewRecord& rec, const f32 sphere[4], u32 cullFlags);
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
