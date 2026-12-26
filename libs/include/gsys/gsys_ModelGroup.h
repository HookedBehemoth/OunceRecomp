#pragma once

#include "engine/engine_Boundary.h"
#include "gsys/gsys_ModelUnit.h"
#include "nn/os/os_Mutex.h"
#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"
#include "nn/util/util_MathTypes.h"
#include "sead/sead_BoundBox.h"
#include "sead/sead_OffsetList.h"
#include "sead/sead_SafeString.h"

namespace game::gfx {
struct WarpParam;
}

namespace gsys {

class RenderPipeline;
struct ModelGroup;
struct ModelManager;
struct LocalShadowLight;

/// A list of the frame's groups, the threads append to: a group that finds it full is left out, but counted
struct ModelGroupList {
    s32 count = 0;
    s32 capacity = 0;
    ModelGroup** ppGroups = nullptr;

    /// The entries that are there
    s32 GetListedCount() const { return count < capacity ? count : capacity; }
};

/// Told before a visible model is culled
struct GUEST_CLASS() ModelCullCallback {
    GUEST_VIRTUAL(0x0) void OnCull(f32 lodScale, ModelUnit& unit, u32 viewMask);
};

/// A group node's flags (+0x1e)
enum class ModelGroupNodeFlag : u8 {
    Setup = 1u << 1,        // a model of the group's resource (gsys::SetUpModelGroup; AddNode's fromSetup)
    Listed = 1u << 2,
    Skip = 1u << 3,         // the whole chain of this head
    Added = 1u << 4,        // set by every add, with Enabled
    Enabled = 1u << 5,
    Visible = 1u << 6,      // in this frame
};
NN_UTIL_ENUM_FLAGS(ModelGroupNodeFlag)

/// A model of a group. The models of one place (its levels of detail) are a chain from the head.
struct ModelGroupNode {
    static constexpr s16 NoParent = -1;

    ModelUnit* pUnit = nullptr;                 // +0x00
    ModelGroupNode* pNext = nullptr;            // +0x08
    ModelGroupNode* pNextVisible = nullptr;     // +0x10
    s16 parentHead = NoParent;                  // +0x18: the bone that moves it: its model's head
    s16 parentBone = NoParent;                  // +0x1a
    u16 headIndex = 0;                          // +0x1c
    ModelGroupNodeFlag flags{};                 // +0x1e
    u8 reserved1f = 0;
    sead::OffsetList<ModelCullCallback> callbacks{};   // +0x20
};
static_assert(NN_OFFSETOF(ModelGroupNode, flags) == 0x1e);
static_assert(sizeof(ModelGroupNode) == 0x38);

/// Told of every visible model of a group
class ModelGroupListener {
public:
    virtual void v0() {}
    virtual void v1() {}
    virtual void v2() {}
    virtual void v3() {}
    virtual void OnVisible(ModelGroup& group, ModelUnit& unit, u32 headIndex, u32 order) = 0;   // +0x20
};

/// The group's state in the frame (its frame update's)
enum class ModelGroupFrameFlag : u8 {
    Off = 1u << 0,
    Listed = 1u << 1,       // in one of its pipeline's lists of the frame, until its update
    Calc = 1u << 2,         // the group's calc job is due
    Unk3 = 1u << 3,         // set by every update
    Unk5 = 1u << 5,         // set by every update
    Updated = 1u << 6,      // in this frame
};
NN_UTIL_ENUM_FLAGS(ModelGroupFrameFlag)
/// The parts of the group's calc job (+0x243)
enum class ModelGroupCalc : u8 {
    Animation = 1u << 0,
    Listener = 1u << 1,
    Points = 1u << 2,
};
NN_UTIL_ENUM_FLAGS(ModelGroupCalc)

/// The group's flags, most of them its creation's settings (gsys::CreateModelGroup)
enum class ModelGroupFlag : u8 {
    Made = 1u << 0,                 // set by every creation
    Unk1 = 1u << 1,                 // ModelGroupCreateArg::unk09: carried to its units' ModelInitRecord (+0x19, which
                                    // gsys::InitModelUnit does not read); actor model groups set it, the pipeline's does not
    ViewLists = 1u << 2,            // its models' items take per-view lists (ModelGroupCreateArg::viewLists)
    Off = 1u << 3,
    SharesGroupId = 1u << 4,        // its models' materials have one group id (ModelGroupCreateArg::hasModelBit)
    FollowsSceneChanges = 1u << 5,
    PipelineGroup = 1u << 6,        // the render pipeline's own group (headKind Pipeline)
    QueueSet13 = 1u << 7,           // ModelGroupCreateArg::queueSet13
};
NN_UTIL_ENUM_FLAGS(ModelGroupFlag)

/// What the group's heads are (+0x24a)
enum class ModelGroupHeadKind : u8 {
    One = 0,        // at most one head
    Several = 1,
    Pipeline = 2,   // the render pipeline's group (ModelGroupFlag::PipelineGroup)
};

/// The models that move and are shown together (an actor's)
struct ModelGroup {
    static constexpr s16 NoIndex = -1;
    /// copyCount's: its models have no copies
    static constexpr u8 NoCopies = 0xff;
    static constexpr s32 NameSize = 0x100;
    /// Where an attachment's node lies in it
    static constexpr s32 AttachmentNodeOffset = 0x18;

    const void* pVtable = nullptr;              // +0x000: engine::pModelGroupVtable (gsys::VfxBoneModel's view)
    const void* pSecondaryVtable = nullptr;     // +0x008: its second base's
    u32 nodeCount = 0;                          // +0x010
    u8 reserved014[4] = {};
    ModelGroupNode* pNodes = nullptr;           // +0x018
    s32 headCount = 0;                          // +0x020
    s32 headCapacity = 0;                       // +0x024
    ModelGroupNode** ppHeads = nullptr;         // +0x028
    s32 preparedCount = 0;                      // +0x030: the models whose points are prepared in the calc
    s32 preparedCapacity = 0;                   // +0x034
    ModelGroupNode** ppPrepared = nullptr;      // +0x038
    u8 reserved040[8] = {};
    ModelGroupListener* pListener = nullptr;    // +0x048
    u8 reserved050[0x60 - 0x50] = {};
    RenderPipeline* pPipeline = nullptr;        // +0x060
    u8 reserved068[8] = {};
    const nn::util::Float4* pSphere = nullptr;  // +0x070: in place of its models' (null: theirs)
    u64 unk78 = 0;                              // +0x078: ModelGroupCreateArg::unk10 (libs' makers pass 0)
    u8 reserved080[0x10] = {};                  // (+0x88: the shared record gsys::ShareGroupRecordOfGame gives it)
    sead::FixedSafeString<NameSize> name;       // +0x090 (to +0x1a0 with its padding)
    sead::OffsetList<void> attachments{};       // +0x1a0: objects of the group's (their node at +0x18, the group at +0x10),
                                                // each destroyed with it
    nn::os::MutexType attachmentsMutex;         // +0x1b8
    sead::ListNode managerNode{};               // +0x1d8: in the pipeline manager's groups
    sead::ListNode sublistNode{};               // +0x1e8: in one of the manager's lists at +0xf8 / +0x110
    nn::util::MatrixRowMajor4x3f matrix = {{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}}};   // +0x1f8: identity at its making
    f32 scales[2][3] = {{1, 1, 1}, {1, 1, 1}};  // +0x228: ones at its making
    ModelGroupFlag flags = ModelGroupFlag::Made;   // +0x240
    ModelGroupFrameFlag frameFlags{};           // +0x241
    u8 viewCount = 1;                           // +0x242: its pipeline's (ModelGroupCreateArg::viewCount)
    ModelGroupCalc calcFlags{};                 // +0x243
    u32 sceneChange = 0;                        // +0x244: the pipeline's sceneChangeCount the models were told of
    u16 nodeLimit = 0;                          // +0x248: the nodes past it are left out of the updates
    ModelGroupHeadKind headKind{};              // +0x24a
    u8 copyCount = NoCopies;                    // +0x24b: its models' copies (ModelInitRecord::copyCount)
    s16 pivotHead = NoIndex;                    // +0x24c: the bone that places the models: its model's head
    s16 pivotBone = NoIndex;                    // +0x24e
    f32 reserved250 = 1.0f;                     // (1 at its making)
    u32 serial = 0;                             // +0x254: the pipeline manager's count of groups made before it

    /// The group's part of the frame: its calc job, its models' place. False when the group is off.
    bool UpdateFrame();
    /// The group's calc job: the parts calcFlags asks for
    void RunCalcJob();
    /// Links the head's visible models (pNextVisible), tells the listener of them and returns the first; null: none.
    /// order counts the group's visible models.
    ModelGroupNode* LinkVisible(s32 head, u32 viewMask, u8 layerMask, u32& order);

    /// The sphere around its models' spheres (those seen in some view): each in turn, starting from the first. A sphere
    /// set at the group's +0x70 stands for it
    nn::util::Float4 GetSphere() const;
    /// The spheres of the models GetSphere looks at, when they are out of date
    void PrepareSphere();

    // ---- What an actor writes to its models (gsys_ModelGroupMaterials.cpp) ----
    /// A parameter of every material that has it
    void SetMaterialParams(const char* pName, f32 value);
    void SetMaterialParams(const char* pName, const nn::util::Float4& value);
    void SetMaterialColors(const char* pName, const nn::util::Float4& value);
    /// p_stun_ratio: each material's own ratio (ModelInfoRecord::stunRatio) by the actor's
    void SetStunRatio(f32 ratio);
    /// The warp effect's look of a kind at a ratio
    void SetWarp(const game::gfx::WarpParam& param, s32 kind, f32 ratio);
    /// MaterialState::Fade of every material
    void SetFadeState(bool isOn);
    /// MaterialState::Summary40Bit of every material (on: of those whose shading does not refuse it)
    void SetMaterialState24(bool isOn);
    /// A variant flag of every material in every view, and the materials' group id
    void SetVariantFlag(u32 flag, bool isOn);
    void SetMaterialGroupId(u16 groupId);
    /// The models' alpha, and whether they fade
    void SetFade(bool isFading, f32 alpha);
    void SetTranslucent(ModelManager& manager, bool isOn);
    /// The LOD the models are drawn with whatever their distance (ModelInfo::NoForcedLod: none)
    void SetForcedLod(u8 lod);
    /// The models start with their best LOD in 0, or 1 (ModelInfo::raisedStartLod)
    void RaiseStartLod(s32 lod);
    /// The models' lights by the time of the day on or off, their callbacks told (those that have such a table)
    void SetTimeLights(bool isOn);
    /// The models among the local shadow's casters of its second gate for the frame
    void AddToCastersC();
    /// Whether the models are drawn in the first view (ModelUnit::viewMask)
    void SetInFirstView(bool isOn);
    void SetLocalShadowLight(const LocalShadowLight& light);
    void ClearLocalShadowLight();
    /// The models in the shape list of a small view (its sub-index), in it alone with isOnly
    void SetSmallViewList(ModelManager& manager, s32 subIndex, bool isIn, bool isOnly);
    /// The rows of the models' shape blocks: the group's scale, the actor's place, its box
    void WriteScale();
    void WritePosition(const nn::util::Float3& position);
    void WriteBounds(const sead::BoundBox3f& box);
    /// In their place, where a picture seen through the matrix (world to clip space) lies in texture coordinates
    void WritePictureProjection(const nn::util::MatrixRowMajor4x4f& viewProjection);

    /// A new head of the unit (the game's); returns the unit
    GUEST_CALL() ModelUnit* AddNode(ModelUnit& unit, bool fromSetup, const SetupAllocContext* pContext);
    /// Takes every model out (each told, ModelUnit::OnRemoved)
    void Clear();
    /// model_group_scene_set: the old scene left, the models told of the new one
    void SetScene(RenderPipeline* pScene);
    /// In its pipeline's list of its headKind for the frame (once; while the pipeline takes groups)
    void List();

    /// f(unit) of every head
    template <typename F>
    void ForEachHead(F f) const {
        const s32 count = headCount;
        for (s32 i = 0; i < count; ++i) f(*ppHeads[i]->pUnit);
    }

private:
    u32 GetUpdatedNodeCount() const { return nodeCount < nodeLimit ? nodeCount : nodeLimit; }
    void UpdatePlace();
    void TellSceneChange();
};
static_assert(NN_OFFSETOF(ModelGroup, pListener) == 0x48);
static_assert(NN_OFFSETOF(ModelGroup, pPipeline) == 0x60);
static_assert(NN_OFFSETOF(ModelGroup, flags) == 0x240);
static_assert(NN_OFFSETOF(ModelGroup, pivotBone) == 0x24e);
static_assert(NN_OFFSETOF(ModelGroup, name) == 0x90);
static_assert(NN_OFFSETOF(ModelGroup, attachments) == 0x1a0);
static_assert(NN_OFFSETOF(ModelGroup, managerNode) == 0x1d8);
static_assert(NN_OFFSETOF(ModelGroup, matrix) == 0x1f8);
static_assert(sizeof(ModelGroup) == 0x258);

/// A bone's world matrix as most models give it: the skeleton's, moved by the model's offset
nn::util::MatrixRowMajor4x3f CalcUnitBoneMatrix(const ModelUnit& unit, s32 bone);

/// The group's settings at its making (gsys::CreateModelGroup's x1)
struct ModelGroupCreateArg {
    u32 nodeCapacity = 0;    // +0x00: its nodes' and heads' room
    s32 viewCount = 0;       // +0x04: the pipeline's
    u8 sharesRecord = 0;     // +0x08: 1: the group takes the pipeline manager's shared record (f_809dd1a0)
    u8 unk09 = 0;            // +0x09: ModelGroupFlag::Unk1
    u8 viewLists = 0;        // +0x0a: ModelGroupFlag::ViewLists
    u8 hasModelBit = 0;      // +0x0b
    u8 reserved0c[4] = {};
    u64 unk10 = 0;           // +0x10: ModelGroup::unk78
    u8 copyCount = 0;        // +0x18: ModelGroup::copyCount (0xff: none)
    u8 queueSet13 = 0;       // +0x19: the pipeline's pass config flag 13
    u8 reserved1a[6] = {};
};
static_assert(NN_OFFSETOF(ModelGroupCreateArg, queueSet13) == 0x19);

/// A name and its length (gsys::SetUpModelGroup's and gsys::FindModelResource's x2)
struct ResourceNameArg {
    const char* pName = nullptr;
    u32 length = 0;
    u32 reserved0c = 0;
};

struct ModelResource;
/// A unit of the resource's model of the name (none: of no model) made in the group and added as a head: its record
/// from the group's settings, its materials' group id the group's when it shares one, the heads' order of their
/// prepared points by their depth, the pipeline manager's listener told; the unit
GUEST_REPLACE() ModelUnit* SetUpModelGroup(ModelGroup* pGroup, const ModelResource* pResource,
                                                            const ResourceNameArg* pName, SetupAllocContext* pContext);

struct RenderPipelineManager;
/// The pipeline manager's shared record given the group (the first other group's made with it when there is none)
GUEST_CALL() void ShareGroupRecordOfGame(RenderPipelineManager* pManager, ModelGroup* pGroup);

/// A group made (0x258 bytes) of its name and settings: its nodes' and heads' room, its flags, its serial, put in the
/// pipeline manager's groups (the manager's shared record given it when the settings ask), the manager's listener told
GUEST_REPLACE() ModelGroup* CreateModelGroup(const char* const* ppName, const ModelGroupCreateArg* pArg,
                                                            const SetupAllocContext* pContext);
/// The group out of the scene's list, the scene's listeners told
GUEST_CALL() void RemoveSceneGroup(const RenderPipeline& scene, ModelGroup& group);
/// The group's models told of its scene (or of none)
GUEST_CALL() void OnGroupSceneSet(ModelGroup& group);
nn::util::MatrixRowMajor4x3f GetUnitBoneMatrix(const ModelUnit& unit, s32 bone);   // the model's virtual +0x78
ModelUnit* CastModelUnit(ModelUnit* pUnit);                // null: another kind of model
void ApplyGroupAnimation(ModelGroup& group);               // group_anim_apply_job
void UpdateGroupListener(ModelGroup& group, ModelGroupListener* pListener);
/// The unit's shapes' world spheres and their union, when its own sphere is out of date (UpdateShapeSpheres)
GUEST_REPLACE() void PrepareUnitPoints(ModelUnit& unit);

}  // namespace gsys
