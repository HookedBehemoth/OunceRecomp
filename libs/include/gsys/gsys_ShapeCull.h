#pragma once

#include <cstdio>
#include <cstdlib>

#include "gsys/gsys_DrawList.h"
#include "gsys/gsys_ModelViews.h"
#include "gsys/gsys_Occluder.h"
#include "nn/g3d/g3d_ShapeObj.h"
#include "nn/types.h"
#include "sead/sead_Frustum.h"

namespace nn::g3d {
class ModelObj;
}

namespace gsys {

// ---- Shape world spheres & boxes (Region A) ---------------------------------

struct ShapeSphere {
    f32 center[4] = {};
    f32 radius = 0.0f;
    u32 unk14[3] = {};
};
static_assert(sizeof(ShapeSphere) == 0x20);
static_assert(NN_OFFSETOF(ShapeSphere, radius) == 0x10);

// ---- Region A: Prepare ------------------------------------------------------

struct CullModelUnit;

struct ShapeViewCache;

namespace ShapePassViewFlag {
constexpr s32 kFirstViewSelectBit = 5;
}  // namespace ShapePassViewFlag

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
    virtual void Apply(CullModelUnit& model) {}
};

namespace AnimFlag {
constexpr s32 kSkipList0Bit = 1;
constexpr s32 kSkipList1Bit = 2;
constexpr s32 kSkipList2Bit = 3;
constexpr s32 kEnabledBit = 4;
}  // namespace AnimFlag

struct AnimController {
    u8 reserved00[8] = {};
    const CullModelUnit* pOwner = nullptr;   // +0x08
    s32 list0Count = 0;                      // +0x10: skeletal animations
    s32 list0Capacity = 0;
    AnimItem** ppList0 = nullptr;
    s32 list1Count = 0;                      // +0x20: material animations
    s32 list1Capacity = 0;
    AnimItem** ppList1 = nullptr;
    s32 list2Count = 0;                      // +0x30: bone visibility animations
    s32 list2Capacity = 0;
    AnimItem** ppList2 = nullptr;
    f32 rate = 0.0f;                         // +0x40
    u8 flags = 0;                            // +0x44: AnimFlag
};
static_assert(sizeof(AnimController) == 0x48);
static_assert(NN_OFFSETOF(AnimController, pOwner) == 0x08);
static_assert(NN_OFFSETOF(AnimController, list0Count) == 0x10);
static_assert(NN_OFFSETOF(AnimController, list0Capacity) == 0x14);
static_assert(NN_OFFSETOF(AnimController, ppList0) == 0x18);
static_assert(NN_OFFSETOF(AnimController, list1Count) == 0x20);
static_assert(NN_OFFSETOF(AnimController, list1Capacity) == 0x24);
static_assert(NN_OFFSETOF(AnimController, ppList1) == 0x28);
static_assert(NN_OFFSETOF(AnimController, list2Count) == 0x30);
static_assert(NN_OFFSETOF(AnimController, list2Capacity) == 0x34);
static_assert(NN_OFFSETOF(AnimController, ppList2) == 0x38);
static_assert(NN_OFFSETOF(AnimController, rate) == 0x40);
static_assert(NN_OFFSETOF(AnimController, flags) == 0x44);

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

namespace ShapePlacementFlag {
constexpr u32 kWorldMatrixMode = 1u << 7;
constexpr s32 kAddOffsetBit = 8;
}  // namespace ShapePlacementFlag

struct ShapeCullContext;

struct ShapeCullContext;

struct CullModelUnit;

/// The models' default animation step (the controller's three lists) and shape sphere update (each listed shape's
/// world sphere and box, their union the model's sphere)
void StepModelAnim(CullModelUnit& model, ShapeCullContext& ctx);
void UpdateModelShapeSpheres(CullModelUnit& model);

struct BlocksGlobals;

/// The units' default block update (the billboard and LOD words, the unit placements, the shapes' instance lists and
/// the materials' copies) and unit update (the shapes' placement members)
void UpdateModelBlocks(CullModelUnit& m, const ModelView* pViews, s32 count, const BlocksGlobals& g, ModelEvent& rec);
void UpdateModelUnits(CullModelUnit& m, const BlocksGlobals& g);

/// A model's manager
struct ModelManagerLink {
    virtual ~ModelManagerLink() = default;
    /// The model's shapes into the shadow lists, bit 0 set when a list took it (the engine's default is
    /// SubmitModelShadowLists on the manager's scene, inlined in its CullModel)
    virtual u32 SubmitShadowLists(CullModelUnit& model) = 0;
};

/// A model's unit with the cull's functions (in the engine they are ModelUnit's own: here the units of the other code
/// do without them)
struct CullModelUnit : ModelUnit {
    /// Its model object (its part +0xd8). A unit whose animations apply themselves to it must say where it is: the base's
    /// parts of it are fields of ModelUnit (pSkeleton, pMaterials ...)
    virtual nn::g3d::ModelObj* GetModelObj() {
        std::fputs("gsys::CullModelUnit::GetModelObj: an animation is applied to a unit whose class does not override this\n", stderr);
        std::abort();
    }
    virtual void BuildPassBits(PassMaterialSet& set) {}
    virtual void StepAnim(ShapeCullContext& ctx, u32 flags, u32 viewMask, const FirstView* pViews, u32 viewCount) {
        StepModelAnim(*this, ctx);
    }
    virtual void UpdateShapeSpheres() { UpdateModelShapeSpheres(*this); }
    /// Its own sphere (not another's) is out of date
    bool NeedsShapeSpheres() const { return ((state >> ShapeModelState::kSpheresDirtyBit) & 1u) && HasInlineSphere(); }
    virtual void GetInstanceSetScale(f32* pRows, f32 out[3], u32 w3) {}
    /// The model as the placement model the instance set's matrix mode is read from (a runtime type cast: itself, or
    /// null when it is not one)
    virtual const ModelUnit* AsPlacementModel() const { return this; }
    /// The view loop (the engine calls the table's entry)
    virtual u32 CullViews(u32 entry, ModelView* pViews, s32 count, ModelViewRecord* pRecords, CullCalc& calc, u32 viewMask,
                          u32 flags, s32 arena, const ViewsGlobals& g) {
        return CallModelViews(entry, *this, pViews, count, pRecords, &calc, viewMask, flags, arena, g);
    }
    /// The instances' cull of a view (entry: the table's, by the pass set's and the view's place)
    virtual u32 CallInstancesView(u32 entry, ModelViewRecord& record, s32 count, const CullCalc& calc, u32 flags,
                                  s32 arena, const ViewsGlobals& g) const {
        ReadbackSet readback{calc.readbackCount, calc.pReadback};
        ModelInstanceCullArgs args{};
        args.pModel = this;
        args.pRecord = &record;
        args.count = count;
        args.pReadback = &readback;
        args.pCascades = &calc.cascades;
        args.flags = flags;
        args.arena = arena;
        return CallModelInstancesView(entry, args, g.lod, g.instances, g.query);
    }
    /// Its cube cull: by default its shapes' records for the faces its box (or sphere) is seen in
    virtual u32 CullCubeFaces(ModelCubeFaceSet& set, bool box) { return CullModelCubeFaces(*this, set, box); }
    /// The update before the blocks' (once, when the state asks for it)
    virtual void PreUpdate(void* pCtx) {}
    /// The blocks' update; the globals and the event are the engine's statics the default reads
    virtual void UpdateBlocks(void* pCtx, const ModelView* pViews, s32 count, const BlocksGlobals& g, ModelEvent& rec) {
        UpdateModelBlocks(*this, pViews, count, g, rec);
    }
    virtual void UpdateUnits(const BlocksGlobals& g) { UpdateModelUnits(*this, g); }
    virtual void WriteWorldBillboard(u32 view, const f32 colMajor[16], u32 copy) {}
    virtual void WriteSkeletonPalette(u32 copy) {}
    virtual void WriteWorldUnits(u32 copy) {}
    virtual void BuildShapeList(ShapeListItem* pShape, u32 copy) {}
    virtual void WriteMaterialCopy(Material* pMaterial, u32 copy) {}
};

struct ShapeCullContext {
    u32 viewMask = 0;
    f32 timeStep = 0.0f;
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
    u32 viewTests = 0;
    ModelEvent event{};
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

namespace ShapeRecordFlag {
constexpr u32 kMaterial20 = 0x400u;
constexpr u32 kMaterial25 = 0x800u;
}  // namespace ShapeRecordFlag

/// MaterialSetEntry::state
namespace ShapeListMaterialFlag {
constexpr u32 kState20 = 1u << 20;
constexpr u32 kThirdMask22 = 1u << 22;
constexpr u32 kState25 = 1u << 25;
}  // namespace ShapeListMaterialFlag

/// MaterialViewEntry::drawFlags
namespace ShapeVariantFlag {
constexpr u32 kFirstRecord = 1u << 0;
constexpr u32 kThirdRecord = 1u << 2;
constexpr u32 kLodTests = kFirstRecord | kThirdRecord;
constexpr s32 kOpaqueBit = 3;
constexpr u32 kOpaque = 1u << kOpaqueBit;
constexpr u32 kPassWord3 = 1u << 4;
}  // namespace ShapeVariantFlag

namespace ShapeViewRecordByte {
constexpr u32 kThirdAlways = 1u << 0;
constexpr u32 kSortHigh = 1u << 1;
constexpr u32 kLodTest = 1u << 3;
constexpr u32 kCascades = 1u << 4;
constexpr u32 kRebuild = 0x18u;
constexpr s32 kSecondRecordBit = 5;
constexpr u32 kShadowLow = 1u << 6;
}  // namespace ShapeViewRecordByte

struct PushList {
    s32 count = 0;
    s32 capacity = 0;
    const void** ppEntries = nullptr;
};

struct ShapeListContext {
    virtual ~ShapeListContext() = default;
    ShadowCullContext shadows{};
    PushList* pPushList = nullptr;
    const void* pSlotContext = nullptr;

    virtual void AllocGeometrySlot(const void* pObj, u32 view, s32 lod, u32 one, u32 b44) const {}
};

struct ShapeViewLocals {
    u32 view = 0;
    u32 camera = 0;
    s32 lod = 0;
    const ViewCamera* pCam = nullptr;
    const GridOccluder* pOccluder = nullptr;
    const sead::CameraVolume* pCullVolume = nullptr;
    const void* pSlot = nullptr;
    const ShapeListContext* pListContext = nullptr;   // (the default LOD test's geometry slot allocation)
    f32* pLodDistanceOut = nullptr;
    f32 lodDistance = 0.0f;
};

// ---- Region G: Unit blocks --------------------------------------------------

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

struct BlocksGlobals {
    u32 frameHalf = 0;
    nn::g3d::ShapeMemberTable members{};
};

// ---- Functions --------------------------------------------------------------

void MergeShapeSphere(ShapeSphere& out, const ShapeSphere& a, const ShapeSphere& b);
void UpdateShapeWorldSphere(const nn::g3d::ShapeObj& entry, const nn::g3d::SkeletonObj& skeleton);

u32 PrepareCpuShapes(CullModelUnit& model, u32 flags, const FirstView* pViews, u32 viewCount,
                     ShapeCullContext& ctx, u32 arenaSlot, const nn::g3d::ShapeMemberTable& table, ShapePrepareFrame& fr);
u32 ComputeModelViewsIndex(u32 F, const ModelUnit& model, const ModelView* pViews);

CubeFacesResult CullCpuShapesCubeFaces(CullModelUnit& model, u32 viewsResult, const CubeCaptureContext& ctx,
                                       u32 viewTests);

void CullCpuShapesShapeLists(ModelUnit& model, const ModelViewRecord* pVrs, const ShapeListContext& ctx, u32 a5);

void CullCpuShapesBlocks(CullModelUnit& m, void* pCtx, u32 frameWord, const ModelView* pViews, s32 count,
                         const BlocksGlobals& g, ModelEvent& rec);

/// What CullModel reads of the render pipeline (the engine passes the pipeline itself)
struct ModelCullContext {
    ShapeCullContext prepare{};
    CullCalc calc{};
    CubeCaptureContext cubes{};
    const ShapeListContext* pLists = nullptr;
    void* pPipeline = nullptr;
    u32 frame = 0;
};

/// The engine's statics CullModel reads
struct ModelCullGlobals {
    ViewsGlobals views{};
    BlocksGlobals blocks{};
};

/// cull_cpu_shapes: one model's cull for the views. Its preparation (event, pass bits, animation, spheres, instances),
/// the view loop, its cube faces, the shadow lists, the views' shape lists and, when anything took it, its blocks
void CullModel(CullModelUnit& model, u32 flags, ModelView* pViews, u32 viewCount, ModelCullContext& ctx, u32 arena,
               const ModelCullGlobals& g);

}  // namespace gsys
