#pragma once

#include "gsys/gsys_DrawList.h"
#include "gsys/gsys_ModelViews.h"
#include "gsys/gsys_Occluder.h"
#include "nn/g3d/g3d_ShapeObj.h"
#include "nn/types.h"
#include "sead/sead_Frustum.h"

namespace gsys {

// ---- Shape world spheres & boxes (Region A) ---------------------------------

struct ShapeSphere {
    f32 center[4] = {};
    f32 radius = 0.0f;
    u32 unk14[3] = {};
};
static_assert(sizeof(ShapeSphere) == 0x20);
static_assert(NN_OFFSETOF(ShapeSphere, radius) == 0x10);

struct ShapeLinkTarget {
    u16 shapeIndex = 0;
};

struct ShapeLink {
    const ShapeLinkTarget* pTarget = nullptr;
    const ShapeLink* pNext = nullptr;
};

struct ShapeResourceLinks {
    const ShapeLink* pFirst = nullptr;
};

struct ShapeWorldResource {
    const ShapeLodBoxes* pLods = nullptr;
    const u16* pSphereMatrices = nullptr;
    const ShapeLocalBox* pLocalBoxes = nullptr;
    const f32* pLocalSpheres = nullptr;
    const ShapeResourceLinks* pLinks = nullptr;
    u16 rigidMatrix = 0;
    u16 sphereCount = 0;
    u8 skinned = 0;
    u8 lodCount = 0;
};

struct MatrixBuffer {
    const f32* pMatrices = nullptr;
};

struct ShapeWorldEntry {
    const ShapeWorldResource* pResource = nullptr;
    ShapeSphere* pWorldSphere = nullptr;
    sead::CullBox* pWorldBoxes = nullptr;
};

// ---- Region A: Prepare ------------------------------------------------------

struct ShapePrepareModel;
struct ShapePrepareInstanceSet;

enum class ShapeEventKind : u32 {
    kModel = 0,
    kInstance = 1,
    kBlocks = 5,
};

struct ShapeEventRecord {
    ShapeEventKind kind = ShapeEventKind::kModel;
    u32 unk04 = 0;
    const void* pModel = nullptr;
    const void* pInstance = nullptr;
    u64 unk18 = 0;
    s32 unk20 = -1;
    u32 unk24 = 0;
    u64 unk28 = 0;
    u64 unk30 = 0;
    u64 unk38 = 0;
    u64 unk40 = 0;
};
static_assert(sizeof(ShapeEventRecord) == 0x48);
static_assert(NN_OFFSETOF(ShapeEventRecord, unk04) == 0x04);
static_assert(NN_OFFSETOF(ShapeEventRecord, pModel) == 0x08);
static_assert(NN_OFFSETOF(ShapeEventRecord, pInstance) == 0x10);
static_assert(NN_OFFSETOF(ShapeEventRecord, unk18) == 0x18);
static_assert(NN_OFFSETOF(ShapeEventRecord, unk20) == 0x20);
static_assert(NN_OFFSETOF(ShapeEventRecord, unk24) == 0x24);
static_assert(NN_OFFSETOF(ShapeEventRecord, unk28) == 0x28);
static_assert(NN_OFFSETOF(ShapeEventRecord, unk40) == 0x40);

/// A listener of a model's events (the engine's delegate: an object and its member function)
struct ShapeEventListener {
    virtual ~ShapeEventListener() = default;
    virtual void Invoke(const ShapeEventRecord& record) = 0;
};

/// A model's event sink: whether anyone listens, and an event's delivery (by default to the sink's listener)
struct ShapeEventSink {
    virtual ~ShapeEventSink() = default;
    virtual bool HasListeners() const { return true; }
    virtual void Invoke(const ShapeEventRecord& record) {
        if (pListener != nullptr) pListener->Invoke(record);
    }

    ShapeEventListener* pListener = nullptr;
};

constexpr u64 kShapeViewCacheSize = 0x78;
constexpr u64 kShapeViewCacheFlagsOffset = 0x74;

namespace ShapeViewCacheFlag {
constexpr u8 kRebuild = 1u << 0;
}  // namespace ShapeViewCacheFlag

namespace ShapePassFlag {
constexpr u8 kRebuild = 1u << 0;
}  // namespace ShapePassFlag

namespace ShapePassViewFlag {
constexpr s32 kFirstViewSelectBit = 5;
}  // namespace ShapePassViewFlag

struct ShapePassBits {
    u8* pViewCaches = nullptr;
    u32 queuesUsed = 0;
    u8 viewCacheCount = 0;
    u8 flags = 0;
    u32 viewFlags = 0;
};

struct ShapeDef {
    u16 entryIndex = 0;
    u32 flags = 0;
};

namespace ShapeItemFlag {
constexpr u32 kSubmeshRuns = 0x3u;
constexpr u32 kSlotAlloc = 1u << 3;
constexpr u32 kWorldBoxes = (1u << 0) | (1u << 6);
constexpr u32 kOccluderTest = 1u << 7;
}  // namespace ShapeItemFlag

/// An animation parameter's curve: the next value from the stepped one and the parameter's two words
using AnimCurveFunc = f32 (*)(f32 value, f32 unk04, f32 unk08, u64 arg);

struct AnimParam {
    f32 value = 0.0f;
    f32 unk04 = 0.0f;
    f32 unk08 = 0.0f;
    f32 step = 0.0f;
    AnimCurveFunc pFunction = nullptr;
    u64 functionArg = 0;
};
static_assert(sizeof(AnimParam) == 0x20);
static_assert(NN_OFFSETOF(AnimParam, step) == 0x0c);
static_assert(NN_OFFSETOF(AnimParam, pFunction) == 0x10);
static_assert(NN_OFFSETOF(AnimParam, functionArg) == 0x18);

struct AnimItem {
    virtual ~AnimItem() = default;
    AnimParam* pParam = nullptr;

    /// After the owner's step of the parameter
    virtual void StepOwner() {}
    /// The item's value applied to the model
    virtual void Apply(ShapePrepareModel& model) {}
};

namespace AnimFlag {
constexpr s32 kSkipList0Bit = 1;
constexpr s32 kSkipList1Bit = 2;
constexpr s32 kSkipList2Bit = 3;
constexpr s32 kEnabledBit = 4;
}  // namespace AnimFlag

struct AnimController {
    const ShapePrepareModel* pOwner = nullptr;
    s32 list0Count = 0;
    AnimItem* const* ppList0 = nullptr;
    s32 list1Count = 0;
    AnimItem* const* ppList1 = nullptr;
    s32 list2Count = 0;
    AnimItem* const* ppList2 = nullptr;
    f32 rate = 0.0f;
    u8 flags = 0;
};

struct ModelViewFlags {
    u16 views = 0;
};

/// The instances' uniform block (ModelInstance::pUniformBlock, gsys_ModelViews.h) and the set instance's elements in it.
struct InstanceBufferView {
    virtual ~InstanceBufferView() = default;
    const agl::UniformBlock* pBuffer = nullptr;
    u64 firstElement = 0;
    u64* pDirtyMask = nullptr;
    u16* pSlotState = nullptr;

    virtual void WriteMember0(u32 w1, u64 x2) {}
    virtual void WriteMember(u32 member, u64 x2, u32 slot) {}
};

struct InstanceMemberLayout {
    s32 memberOffset[10] = {};
    s32 vecMemberOffset = 0;
};

constexpr u32 kInstanceMemberCount = 18;
constexpr u32 kInstanceScalarMembers = 10;
constexpr u32 kInstanceSlotDirtyMask = 0x3ffffu;

namespace SetInstanceFlag {
constexpr s32 kWorldDirtyBit = 1;
constexpr u16 kEvent = 1u << 2;
constexpr s32 kSlotCopyBit = 4;
constexpr u16 kSlotCopy = 1u << kSlotCopyBit;
constexpr s32 kLiveBit = 6;
constexpr s32 kMemberWritesBit = 7;
constexpr u16 kPush = 1u << 9;
}  // namespace SetInstanceFlag

namespace InstanceSlot {
constexpr u32 kCurrentMask = 3u;
constexpr s32 kCountShift = 2;
constexpr u32 kCountMask = 3u;
}  // namespace InstanceSlot

struct SetInstance {
    virtual ~SetInstance() = default;
    const agl::UniformBlock* pBuffer = nullptr;
    const f32* pWorldSphere = nullptr;
    u64 dirtyMask = 0;
    u16 bufferIndex = 0;
    u16 flags = 0;
    u16 slotState = 0;

    virtual void SetWorldMatrixFull(const f32* pSphere, f32* pRows, u32 w3, f32 s0) {}
    virtual void WriteMember0(InstanceBufferView& view, u32 w1, u64 x2) {}
    virtual void WriteMember(InstanceBufferView& view, u32 member, u64 x2, u32 slot) {}
};

namespace ShapeInstanceSetFlag {
constexpr u8 kRebuildAll = 1u << 0;
constexpr u8 kUnk3 = 1u << 3;
constexpr s32 kPendingBit = 4;
constexpr s32 kDoneBit = 5;
constexpr u8 kDone = 1u << kDoneBit;
}  // namespace ShapeInstanceSetFlag

struct ShapePrepareInstanceSet {
    u8 reserved00[0x08] = {};                  // +0x00
    ShapePrepareModel* pModel = nullptr;       // +0x08
    SetInstance* const* ppInstances = nullptr;  // +0x10
    u8 reserved18[0x0a] = {};                  // +0x18
    u16 instanceCount = 0;                     // +0x22
    u16 liveEnd = 0;                           // +0x24
    u16 liveEndNext = 0;                       // +0x26
    u16 liveCount = 0;                         // +0x28
    u8 reserved2a[0x16] = {};                  // +0x2a
    f32 rows[12] = {};                         // +0x40
    u8 flags = 0;                              // +0x70
    u8 pad71[3] = {};                          // +0x71
    sead::BoundBox3f bounds{};                 // +0x74
    sead::Sphere3f sphere{};                   // +0x8c
    u8 pad9c[4] = {};                          // +0x9c
};
static_assert(sizeof(ShapePrepareInstanceSet) == 0xa0);
static_assert(NN_OFFSETOF(ShapePrepareInstanceSet, pModel) == 0x08);
static_assert(NN_OFFSETOF(ShapePrepareInstanceSet, ppInstances) == 0x10);
static_assert(NN_OFFSETOF(ShapePrepareInstanceSet, instanceCount) == 0x22);
static_assert(NN_OFFSETOF(ShapePrepareInstanceSet, liveEnd) == 0x24);
static_assert(NN_OFFSETOF(ShapePrepareInstanceSet, liveEndNext) == 0x26);
static_assert(NN_OFFSETOF(ShapePrepareInstanceSet, liveCount) == 0x28);
static_assert(NN_OFFSETOF(ShapePrepareInstanceSet, rows) == 0x40);
static_assert(NN_OFFSETOF(ShapePrepareInstanceSet, flags) == 0x70);
static_assert(NN_OFFSETOF(ShapePrepareInstanceSet, bounds) == 0x74);
static_assert(NN_OFFSETOF(ShapePrepareInstanceSet, sphere) == 0x8c);

namespace ShapeModelState {
constexpr u32 kEvent = 1u << 0;
constexpr s32 kQuerySphereBit = 2;
constexpr s32 kQueryBoxBit = 3;
constexpr u32 kQuerySphere = 1u << kQuerySphereBit;
constexpr u32 kScaleRows = 0x180u;
constexpr u32 kAnimStepped = 1u << 8;
constexpr s32 kSpheresDirtyBit = 9;
constexpr u32 kSpheresDirty = 1u << kSpheresDirtyBit;
}  // namespace ShapeModelState

namespace ShapeModelCycle {
constexpr u32 kPhaseMask = 3u;
constexpr s32 kLengthShift = 2;
constexpr u32 kLengthMask = 3u;
constexpr s32 kStepBitsShift = 7;
constexpr u32 kStepBits = 7u << kStepBitsShift;
}  // namespace ShapeModelCycle

namespace ShapeModelFrameFlag {
constexpr u8 kUnk0 = 1u << 0;
}  // namespace ShapeModelFrameFlag

namespace ShapePlacementFlag {
constexpr u32 kWorldMatrixMode = 1u << 7;
constexpr s32 kAddOffsetBit = 8;
}  // namespace ShapePlacementFlag

struct ShapeCullContext;

struct ShapeCullContext;
struct ShapePrepareModel;

/// The models' default animation step (the controller's three lists) and shape sphere update (each listed shape's
/// world sphere and box, their union the model's sphere)
void StepModelAnim(ShapePrepareModel& model, ShapeCullContext& ctx);
void UpdateModelShapeSpheres(ShapePrepareModel& model);

struct ShapePrepareModel {
    virtual ~ShapePrepareModel() = default;
    u32 viewMask = 0;
    u16 cullFlags = 0;
    u16 state = 0;
    u16 cycle = 0;
    u8 frameFlags = 0;
    u16 shapeCount = 0;
    const u16* pShapeList = nullptr;
    ShapePassBits* pPassBits = nullptr;
    ShapePrepareInstanceSet* pInstanceSet = nullptr;
    ModelViewFlags* pViewFlags = nullptr;
    f32* pSphere = nullptr;
    f32 sphereStorage[4] = {};
    ShapeEventSink* pEventSink = nullptr;
    const MatrixBuffer* pMatrices = nullptr;
    ShapeWorldEntry* pShapeEntries = nullptr;
    ShapeSphere* pSphereAccumulator = nullptr;
    const ShapeDef* const* ppShapeDefs = nullptr;
    AnimController* pAnim = nullptr;
    f32 offset[3] = {};
    u16 placementFlags = 0;

    virtual void BuildPassBits(ShapePassBits* pR) {}
    virtual void StepAnim(ShapeCullContext& ctx, u32 flags, u32 viewMask, const FirstView* pViews, u32 viewCount) {
        StepModelAnim(*this, ctx);
    }
    virtual void UpdateShapeSpheres() { UpdateModelShapeSpheres(*this); }
    virtual const ShapeDef* GetShapeDef(u32 entry) const { return ppShapeDefs[entry]; }
    virtual void GetInstanceSetScale(f32* pRows, f32 out[3], u32 w3) {}
    /// The model as the placement model the instance set's matrix mode is read from (a runtime type cast: itself, or
    /// null when it is not one)
    virtual const ShapePrepareModel* AsPlacementModel() const { return this; }
};

struct ShapeCullContext {
    u32 viewMask = 0;
    f32 timeStep = 0.0f;
};

struct ShapePrepareGlobals {
    const InstanceMemberLayout* pMemberLayout = nullptr;
    u64 member0WriterArg = 0;
    u64 memberWriterArg = 0;
};

namespace ShapeCullFlag {
constexpr u32 kNearFlag = 1u << 0;
constexpr s32 kQueryAllocBit = 1;
constexpr s32 kQueryRotateBit = 2;
constexpr s32 kViewTestsBit = 3;
constexpr u32 kViewTests = 1u << kViewTestsBit;
constexpr u32 kSkipCascadeCalls = 1u << 6;
constexpr u32 kViewTestsNoCascade = kViewTests | kSkipCascadeCalls;
constexpr s32 kCycleStepBit = 7;
}  // namespace ShapeCullFlag

struct ShapePrepareFrame {
    u32 flags = 0;
    u32 viewMask = 0;
    u32 arenaSlot = 0;
    ShapeCullContext* pContext = nullptr;
    u32 viewCount = 0;
    const FirstView* pViews = nullptr;
    ModelViewFlags* pViewFlags = nullptr;
    u32 viewTests = 0;
    u8 dispatchFlags[6] = {};
    u8 viewRecords[11][0xa8] = {};
    ShapeEventRecord event{};
};

// ---- Region E1: Cube faces --------------------------------------------------

struct CubeCaptureState {
    u8 capturing = 0;
};

struct CubeCaptureContext {
    ModelCubeFaceSet* pFaceSet = nullptr;
    const CubeCaptureState* pState = nullptr;
};

struct CubeFacesResult {
    u32 result = 0;
    u32 faceMask = 0;
    bool faceMaskSet = false;
};

// ---- Region E2: Shape lists -------------------------------------------------

struct ShapeListGlobals {
    u64 defaultPartCount = 0;
    u64 defaultSphere = 0;
    u64 defaultPassWord = 0;
    u64 defaultLodTest = 0;
    u64 defaultSphereTest = 0;
    u64 shapeItemPassWordAddr = 0;
};

namespace ShapeRecordFlag {
constexpr u32 kMaterial20 = 0x400u;
constexpr u32 kMaterial25 = 0x800u;
}  // namespace ShapeRecordFlag

struct ShapeListQueue {
    ShapeListRecord** ppRecords = nullptr;  // +0x00
    u16 count = 0;                          // +0x08
    u8 pad0a[6] = {};                       // +0x0a

    u16 size() const { return count; }
    bool empty() const { return count == 0; }
    void pushBack(ShapeListRecord* pRec) { ppRecords[count++] = pRec; }
    ShapeListRecord** begin() { return ppRecords; }
    ShapeListRecord** end() { return ppRecords + count; }
    ShapeListRecord* const* begin() const { return ppRecords; }
    ShapeListRecord* const* end() const { return ppRecords + count; }
};
static_assert(sizeof(ShapeListQueue) == 0x10);
static_assert(NN_OFFSETOF(ShapeListQueue, count) == 0x08);

namespace ShapeQueue {
constexpr s32 kCount = 6;
constexpr s32 kOpaque = 0;
constexpr s32 kXlu = 1;
constexpr s32 kReflectionOpaque = 2;
constexpr s32 kReflectionXlu = 3;
constexpr s32 kShadow = 4;
constexpr s32 kZPrePassAlt = 5;
}  // namespace ShapeQueue

struct ShapeViewCache {
    ShapeListRecord* pRecords = nullptr;       // +0x00
    ShapeListQueue queues[ShapeQueue::kCount];  // +0x08
    u64 key = 0;                               // +0x68
    u32 word = 0;                              // +0x70
    u8 flags = 0;                              // +0x74
    u8 pad75[3] = {};                          // +0x75
};
static_assert(sizeof(ShapeViewCache) == 0x78);
static_assert(NN_OFFSETOF(ShapeViewCache, queues) == 0x08);
static_assert(NN_OFFSETOF(ShapeViewCache, key) == 0x68);
static_assert(NN_OFFSETOF(ShapeViewCache, word) == 0x70);
static_assert(NN_OFFSETOF(ShapeViewCache, flags) == 0x74);

namespace ShapeListMaterialFlag {
constexpr u32 kState20 = 1u << 20;
constexpr u32 kThirdMask22 = 1u << 22;
constexpr u32 kState25 = 1u << 25;
}  // namespace ShapeListMaterialFlag

struct MaterialViewVariant {
    u32 reserved00 = 0;    // +0x00
    u8 flags = 0;          // +0x04
    u8 shadowMask = 0;     // +0x05
    u8 pad06[2] = {};      // +0x06
    u32 cameraMask = 0;    // +0x08
};
static_assert(sizeof(MaterialViewVariant) == 0x0c);
static_assert(NN_OFFSETOF(MaterialViewVariant, flags) == 0x04);
static_assert(NN_OFFSETOF(MaterialViewVariant, shadowMask) == 0x05);
static_assert(NN_OFFSETOF(MaterialViewVariant, cameraMask) == 0x08);

namespace ShapeVariantFlag {
constexpr u32 kFirstRecord = 1u << 0;
constexpr u32 kThirdRecord = 1u << 2;
constexpr u32 kLodTests = kFirstRecord | kThirdRecord;
constexpr s32 kOpaqueBit = 3;
constexpr u32 kOpaque = 1u << kOpaqueBit;
constexpr u32 kPassWord3 = 1u << 4;
}  // namespace ShapeVariantFlag

struct ShapeListParams {
    ShapeViewCache* pViewCaches = nullptr;
    const ShapeListMaterial* pMaterials = nullptr;
    const MaterialViewVariant* pVariants = nullptr;
    u32 queuesUsed = 0;
    u8 variantCount = 0;
    u8 camera = 0;
};

struct ViewShapeList {
    ShapeListRecord** ppEntries = nullptr;
    s32 count = 0;
};

struct ShapeListView {
    u16 viewIndex = 0;
    u8 viewBits = 0;
    const ViewCamera* ppCameras[28] = {};
    ViewShapeList lists[ShapeQueue::kCount];
    const GridOccluder* pOccluder = nullptr;
};

struct ShapeViewRecord {
    ShapeListView* pView = nullptr;
    u32 cameraMask = 0;
    u32 recordMask = 0;
    u32 bytes = 0;
    f32 lodDistance = 0.0f;
    u8 ShadowLod() const { return static_cast<u8>(bytes >> 8); }
    u8 Lod() const { return static_cast<u8>(bytes >> 16); }
    u8 Flags() const { return static_cast<u8>(bytes >> 24); }
};

namespace ShapeViewRecordByte {
constexpr u32 kThirdAlways = 1u << 0;
constexpr u32 kSortHigh = 1u << 1;
constexpr u32 kLodTest = 1u << 3;
constexpr u32 kCascades = 1u << 4;
constexpr u32 kRebuild = 0x18u;
constexpr s32 kSecondRecordBit = 5;
constexpr u32 kShadowLow = 1u << 6;
}  // namespace ShapeViewRecordByte

struct ShapeListInstance {
    u16 flags = 0;
    const void* pPushObject = nullptr;
    u16 pushCount = 0;
    static constexpr u32 kPush = 0x200u;
};

struct ShapeListInstanceSet {
    const ShapeListInstance* const* ppInstances = nullptr;
    u16 count = 0;
};

struct ShapeListModel {
    virtual ~ShapeListModel() = default;
    u16 shapeCount = 0;
    const u16* pShapeIndices = nullptr;
    ShapeListParams* pParams = nullptr;
    const ShapeListInstanceSet* pInstanceSet = nullptr;
    const void* pPushObject = nullptr;
    u16 pushCount = 0;
    ShapeListItem* const* ppShapes = nullptr;

    virtual ShapeListItem* GetShapeItem(u16 idx) const { return ppShapes[idx]; }
};

struct PushList {
    s32 count = 0;
    s32 capacity = 0;
    const void** ppEntries = nullptr;
};

struct ShapeListContext {
    virtual ~ShapeListContext() = default;
    ModelCascadeContext shadows{};
    const u8* pShadowUnk2b0 = nullptr;  // per-shadow unk2b0 byte (optional)
    PushList* pPushList = nullptr;
    const void* pSlotContext = nullptr;

    virtual void AllocGeometrySlot(const void* pObj, u32 view, s32 lod, u32 one, u32 b44) const {}
};

struct ShapeViewLocals {
    u32 view = 0;
    u32 camera = 0;
    s32 lod = 0;
    const ShapeListCamera* pCam = nullptr;
    const GridOccluder* pOccluder = nullptr;
    const sead::CameraVolume* pCullVolume = nullptr;
    const void* pSlot = nullptr;
    f32* pLodDistanceOut = nullptr;
    f32 lodDistance = 0.0f;
};

// ---- Region G: Unit blocks --------------------------------------------------

struct BlocksModel;
struct BlocksGlobals;

/// The unit models' default block update (the billboard and LOD words, the unit placements, the shapes' instance
/// lists and the materials' copies) and unit update (the shapes' placement members)
void UpdateModelBlocks(BlocksModel& m, const ModelView* pViews, s32 count, const BlocksGlobals& g,
                       ShapeEventRecord& rec);
void UpdateModelUnits(BlocksModel& m, const BlocksGlobals& g);

namespace BlocksState {
constexpr s32 kEventBit = 5;
constexpr s32 kPreUpdateBit = 6;
constexpr u16 kEndClear = 0xff7fu;
}  // namespace BlocksState

namespace BlocksPlacement {
constexpr s32 kOffsetBit = 9;
constexpr s32 kTranslationBit = 11;
constexpr s32 kLodMaskBit = 12;
constexpr u16 kAny = 0x1a00u;
constexpr u16 kClear = 0xe5ffu;
}  // namespace BlocksPlacement

struct BlocksShapeRecord {
    u64 dirty = 0;        // +0x00
    u8 pending = 0;       // +0x08
    u8 pad09[7] = {};     // +0x09
};
static_assert(sizeof(BlocksShapeRecord) == 0x10);
static_assert(NN_OFFSETOF(BlocksShapeRecord, pending) == 0x08);

struct BlocksShapeSlot {
    virtual ~BlocksShapeSlot() = default;
    u8* pCpuMap = nullptr;
    u32* pMapCounter = nullptr;
    void* pUserSlot = nullptr;

    virtual u8* Map() {
        if (pMapCounter) *pMapCounter += 1;
        return pCpuMap;
    }
    virtual void Flush(u64 offset, u64 size) {}
    virtual void Release() {}
};

struct BlocksShapeItem {
    u8 copyCount = 0;
    u8 perView = 0;
    u8 viewStride = 0;
    BlocksShapeSlot* pSlots = nullptr;
};

struct BlocksModel {
    virtual ~BlocksModel() = default;
    u32 viewResult = 0;
    u16 state = 0;
    u16 ring = 0;
    u32 frame = 0;
    u8 cameraIndex = 0;
    const u8* pLodBlocks = nullptr;
    const void* pInstanceSet = nullptr;
    void* pShapeModel = nullptr;
    u8 billboard = 0;
    u16 shapeCount = 0;
    u16 materialCount = 0;
    BlocksShapeItem* pItems = nullptr;
    u8* pMaterials = nullptr;
    void* const* ppMaterials = nullptr;
    void* const* ppShapes = nullptr;
    BlocksShapeRecord* pRecords = nullptr;
    u32 offset[3] = {};
    u32 translation[3] = {};
    u32 lodMask = 0;
    u16 placementFlags = 0;
    ShapeEventSink* pEventSink = nullptr;
    static constexpr u8 kBillboardModel = 1;

    virtual s32 GetMaterialCount() const { return materialCount; }
    virtual s32 GetShapeCount() const { return shapeCount; }
    /// The update before the blocks' (once, when the state asks for it)
    virtual void PreUpdate(void* pCtx) {}
    /// The blocks' update; the globals and the event record are the engine's statics the default reads
    virtual void UpdateBlocks(void* pCtx, const ModelView* pViews, s32 count, const BlocksGlobals& g,
                              ShapeEventRecord& rec) {
        UpdateModelBlocks(*this, pViews, count, g, rec);
    }
    virtual void UpdateUnits(const BlocksGlobals& g) { UpdateModelUnits(*this, g); }
    virtual void WriteWorldBillboard(void* pShapeMdl, u32 view, const f32 colMajor[16], u32 copy) {}
    virtual void WriteSkeletonPalette(void* pShapeMdl, u32 copy) {}
    virtual void WriteWorldUnits(void* pShapeMdl, u32 copy) {}
    virtual void BuildShapeList(void* pShape, u32 copy) {}
    virtual void WriteMaterialCopy(void* pMaterial, u32 copy) {}
};

struct BlocksGlobals {
    u32 frameHalf = 0;
    nn::g3d::ShapeMemberTable members{};
};

// ---- Functions --------------------------------------------------------------

void MergeShapeSphere(ShapeSphere& out, const ShapeSphere& a, const ShapeSphere& b);
void UpdateShapeWorldSphere(const ShapeWorldEntry& entry, const MatrixBuffer& mb);

void InitShapeViewRecords(u8 (&rec)[11][0xa8]);
u32 PrepareCpuShapes(ShapePrepareModel& model, u32 flags, const FirstView* pViews, u32 viewCount,
                     ShapeCullContext& ctx, u32 arenaSlot, ShapePrepareGlobals& g, ShapePrepareFrame& fr);
u32 ComputeModelViewsIndex(u32 F, const ViewsModel& model, const ModelView* pViews);

CubeFacesResult CullCpuShapesCubeFaces(ModelCubeModel& model, u32 viewsResult, const CubeCaptureContext& ctx,
                                       u32 viewTests);

u32 GetShapeItemPassWord(const ShapeListItem& si, s32 k, const ShapeListGlobals& g);
void CullCpuShapesShapeLists(ShapeListModel& model, const ShapeViewRecord* pVrs, const ShapeListContext& ctx,
                             const ShapeListGlobals& g, u32 a5);

void CullCpuShapesBlocks(BlocksModel& m, void* pCtx, u32 frameWord, const ModelView* pViews, s32 count,
                         const BlocksGlobals& g, ShapeEventRecord& rec);

}  // namespace gsys
