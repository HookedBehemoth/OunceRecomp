#pragma once

#include "gsys/gsys_DrawList.h"
#include "gsys/gsys_ModelViews.h"
#include "engine/engine_Boundary.h"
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
    u32 reserved14[3] = {};
};
static_assert(sizeof(ShapeSphere) == 0x20);
static_assert(NN_OFFSETOF(ShapeSphere, radius) == 0x10);

// ---- Region A: Prepare ------------------------------------------------------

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

/// An animation's frame (nn::g3d's AnimFrameCtrl as the cull reads it): the curve takes the stepped value to the next
struct AnimParam {
    f32 value = 0.0f;
    f32 unk04 = 0.0f;                       // +0x04: the start
    f32 unk08 = 0.0f;                       // +0x08: the end
    f32 step = 0.0f;
    engine::GuestCode pFunction{};          // +0x10: the game's curve (g3d_play_policy_onetime, g3d_play_policy_loop)
    u64 functionArg = 0;
};
static_assert(sizeof(AnimParam) == 0x20);
static_assert(NN_OFFSETOF(AnimParam, step) == 0x0c);
static_assert(NN_OFFSETOF(AnimParam, pFunction) == 0x10);
static_assert(NN_OFFSETOF(AnimParam, functionArg) == 0x18);

/// The curve of an animation's frame: the next value from the stepped one, the start and the end
GUEST_CODE(g3d_play_policy_onetime, g3d_play_policy_loop)
f32 CallAnimCurve(engine::GuestCode code, f32 value, f32 start, f32 end, u64 arg);

/// An animation of a model's controller (its class is not known)
struct GUEST_CLASS() AnimItem {
    virtual ~AnimItem() = default;
    AnimParam* pParam = nullptr;   // +0x08

    /// After the owner's step of the frame: the curves at it
    GUEST_VIRTUAL(0x18) void StepOwner();
    /// Its values applied to the model's part (ModelUnit::animTarget)
    GUEST_VIRTUAL(0x38) void Apply(void* pTarget);
};

namespace AnimFlag {
constexpr s32 kSkipList0Bit = 1;
constexpr s32 kSkipList1Bit = 2;
constexpr s32 kSkipList2Bit = 3;
constexpr s32 kEnabledBit = 4;
}  // namespace AnimFlag

struct AnimController {
    /// Empty, at rate 1 and enabled (anim_controller_construct)
    GUEST_REPLACE(anim_controller_construct) void Construct();

    const void* pVtable = nullptr;           // +0x00: engine::pAnimControllerVtable
    const ModelUnit* pOwner = nullptr;       // +0x08: the model that steps the frames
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

/// The models' default animation step (the controller's three lists, by the time step) and shape sphere update (each
/// listed shape's world sphere and box, their union the model's sphere)
void StepModelAnim(ModelUnit& model, f32 timeStep);
/// The controller's three lists stepped on the model by timeStep times its rate (the lists of another model only
/// applied), when it is enabled
GUEST_REPLACE(model_anim_controller_step) void StepAnimController(AnimController* pController, ModelUnit* pModel, f32 timeStep);
void UpdateModelShapeSpheres(ModelUnit& model);

/// The units' default block update (the billboard and LOD words, the unit placements, the shapes' instance lists and
/// the materials' copies; model_unit_blocks_update, the cull's event its billboard rows' scratch) and unit update (the
/// shapes' placement members, the palette and the world units)
void UpdateModelBlocks(ModelUnit& m, const ModelView* pViews, s32 count, ModelEvent& rec);
void UpdateModelUnits(ModelUnit& m);

/// The game's writers of a model part's blocks (ModelUnit::animTarget), for the ring copy
GUEST_CALL(shape_world_write_billboard) void WriteWorldBillboard(void* pPart, u32 view, const f32* pColumns, u32 copy);
GUEST_CALL(shape_model_skeleton_palette_write) void WriteSkeletonPalette(void* pPart, u32 copy);
GUEST_CALL(shape_world_write_units) void WriteWorldUnits(void* pPart, u32 copy);
/// A material's block copy (ring copy copy)
GUEST_CALL(ubo_material_copy_write) void WriteMaterialCopy(Material* pMaterial, u32 copy);
/// The material set's pass bits from the model's materials
GUEST_REPLACE(model_shape_pass_bits_build) void BuildShapePassBits(PassMaterialSet* pSet, ModelUnit* pModel);
/// A shape's slice of the geometry cull's block for a view (GeometryCullingMgr; the pipeline's +0x3b78)
GUEST_CALL(cull_geometry_slot_alloc)
void AllocGeometrySlot(const void* pManager, const void* pObject, u32 view, s32 lod, u32 one, u32 used);

/// A model's manager, as its second base (the model's +0x80: the model manager's +8, model_mgr_ctor)
struct GUEST_CLASS(vt_model_manager_lists) ModelManagerLink {
    /// The model's shapes into the shadow lists, bit 0 set when a list took it (the cull runs the class's own inline)
    GUEST_VIRTUAL_DEFAULT(0x10, model_mgr_shadow_lists_submit, SubmitShadowListsOwn) u32 SubmitShadowLists(ModelUnit& model);
    /// The class's own (gsys_LocalShadowCasters.cpp): the sign value's update (kSignUpdate, with the scene's +0xb90
    /// object); with the model's local shadow (the scene's first, or its second with ModelShadowFlag::kSecondShadow)
    /// enabled, its light pass list (kLightCaster, unless modeA or modeB has bit 0) and its casters' list
    /// (kDepthShadowCaster, unless kSkipCasters: AddCastersByModeA when modeA's bit 0 or modeB is set, else
    /// AddCastersByModeC with ModelInfoCastFlag::CastersByModeC unless modeC is 1 with modeD's bit 0, or modeC is not 1);
    /// then the scene's shape list (kSceneShapeList: every shape, and the result 1) and material list
    GUEST_REPLACE(model_mgr_shadow_lists_submit) u32 SubmitShadowListsOwn(ModelUnit& model);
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

/// What the cull's preparation leaves for the rest: the flags and views it settled on, and the event record the cull's
/// events share
struct ShapePrepareFrame {
    u32 flags = 0;
    u32 viewMask = 0;
    u32 viewTests = 0;
    ModelEvent event{};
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

/// The query blocks the cull pushes for the near views (the pipeline's object +0x3b70): counted on past the capacity
struct QueryBlockPushList {
    u8 reserved00[8] = {};
    s32 count = 0;                       // +0x08
    s32 capacity = 0;                    // +0x0c
    const void** ppEntries = nullptr;    // +0x10
};
static_assert(NN_OFFSETOF(QueryBlockPushList, count) == 0x08);
static_assert(NN_OFFSETOF(QueryBlockPushList, ppEntries) == 0x10);

/// A view's locals of the shape lists, as the cull lays them out on its stack for a shape item's LOD test
struct ShapeViewLocals {
    u32 view = 0;                                       // +0x00
    u32 camera = 0;                                     // +0x04
    s32 lod = 0;                                        // +0x08
    u8 pad0c[4] = {};                                   // +0x0c
    const ViewCamera* pCam = nullptr;                   // +0x10
    const GridOccluder* pOccluder = nullptr;            // +0x18
    const sead::CameraVolume* pCullVolume = nullptr;    // +0x20: the view's of the camera
    const void* pGeometryCull = nullptr;                // +0x28: the pipeline's object +0x3b78 (AllocGeometrySlot)
    f32* pLodDistanceOut = nullptr;                     // +0x30
};
static_assert(sizeof(ShapeViewLocals) == 0x38);
static_assert(NN_OFFSETOF(ShapeViewLocals, pCam) == 0x10);
static_assert(NN_OFFSETOF(ShapeViewLocals, pLodDistanceOut) == 0x30);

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

// ---- Functions --------------------------------------------------------------

void MergeShapeSphere(ShapeSphere& out, const ShapeSphere& a, const ShapeSphere& b);
void UpdateShapeWorldSphere(const nn::g3d::ShapeObj& entry, const nn::g3d::SkeletonObj& skeleton);

u32 PrepareCpuShapes(ModelUnit& model, u32 flags, const ModelView* pViews, u32 viewCount, const RenderPipeline& pipeline,
                     const nn::g3d::ShapeMemberTable& table, ShapePrepareFrame& fr);
u32 ComputeModelViewsIndex(u32 F, const ModelUnit& model, const ModelView* pViews);

/// The model's cube cull for the pipeline's cube faces, when its material set casts into them and a capture runs
u32 CullCpuShapesCubeFaces(ModelUnit& model, const RenderPipeline& pipeline, u32 viewTests);

void CullCpuShapesShapeLists(ModelUnit& model, const ModelViewRecord* pVrs, const RenderPipeline& pipeline, u32 arena);

void CullCpuShapesBlocks(ModelUnit& m, const RenderPipeline& pipeline, const ModelView* pViews, s32 count, ModelEvent& rec);

/// One model's cull for the views: its preparation (event, pass bits, animation, spheres, instances), the view loop,
/// its cube faces, the shadow lists, the views' shape lists and, when anything took it, its blocks
GUEST_REPLACE(cull_cpu_shapes)
void CullModel(ModelUnit& model, u32 flags, ModelView* pViews, u32 viewCount, const RenderPipeline& pipeline, u32 arena);

}  // namespace gsys
