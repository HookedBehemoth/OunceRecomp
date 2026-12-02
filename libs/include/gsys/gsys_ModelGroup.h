#pragma once

#include "gsys/gsys_ModelUnit.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"
#include "sead/sead_OffsetList.h"

namespace gsys {

class RenderPipeline;
struct ModelGroup;

/// Told before a visible model is culled
class ModelCullCallback {
public:
    virtual void OnCull(f32 lodScale, ModelUnit& unit, u32 viewMask) = 0;
};

/// A model of a group. The models of one place (its levels of detail) are a chain from the head.
struct ModelGroupNode {
    static constexpr u8 Flag_Listed = 1u << 2;
    static constexpr u8 Flag_Skip = 1u << 3;      // the whole chain of this head
    static constexpr u8 Flag_Enabled = 1u << 5;
    static constexpr u8 Flag_Visible = 1u << 6;   // in this frame
    static constexpr u8 Flag_Unk1 = 1u << 1;
    static constexpr u8 Flag_Unk4 = 1u << 4;
    static constexpr s16 NoParent = -1;

    ModelUnit* pUnit = nullptr;                 // +0x00
    ModelGroupNode* pNext = nullptr;            // +0x08
    ModelGroupNode* pNextVisible = nullptr;     // +0x10
    s16 parentHead = NoParent;                  // +0x18: the bone that moves it: its model's head
    s16 parentBone = NoParent;                  // +0x1a
    u16 headIndex = 0;                          // +0x1c
    u8 flags = 0;                               // +0x1e: Flag_*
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

/// The models that move and are shown together (an actor's)
struct ModelGroup {
    static constexpr u8 Flag240_Off = 1u << 3;
    static constexpr u8 Flag240_SharesGroupId = 1u << 4;   // its models' materials have one group id
    static constexpr u8 Flag240_FollowsSceneChanges = 1u << 5;
    static constexpr u8 Flag240_Unk6 = 1u << 6;
    static constexpr u8 Flag241_Off = 1u << 0;
    static constexpr u8 Flag241_Unk1 = 1u << 1;
    static constexpr u8 Flag241_Calc = 1u << 2;       // the group's calc job is due
    static constexpr u8 Flag241_Unk3 = 1u << 3;       // set by every update
    static constexpr u8 Flag241_Unk5 = 1u << 5;       // set by every update
    static constexpr u8 Flag241_Updated = 1u << 6;    // in this frame
    static constexpr u8 Calc_Animation = 1u << 0;
    static constexpr u8 Calc_Listener = 1u << 1;
    static constexpr u8 Calc_Points = 1u << 2;
    static constexpr s16 NoIndex = -1;

    u8 reserved000[0x10] = {};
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
    const RenderPipeline* pPipeline = nullptr;  // +0x060
    u8 reserved068[0x240 - 0x68] = {};
    u8 flags240 = 0;                            // +0x240: Flag240_*
    u8 flags241 = 0;                            // +0x241: Flag241_*
    u8 reserved242 = 0;
    u8 calcFlags = 0;                           // +0x243: Calc_*
    u32 sceneChange = 0;                        // +0x244: the pipeline's sceneChangeCount the models were told of
    u16 nodeLimit = 0;                          // +0x248: the nodes past it are left out of the updates
    u8 unk24a = 0;                              // +0x24a: 2: Flag240_Unk6, else 1 with more than one head
    u8 reserved24b = 0;
    s16 pivotHead = NoIndex;                    // +0x24c: the bone that places the models: its model's head
    s16 pivotBone = NoIndex;                    // +0x24e

    /// The group's part of the frame: its calc job, its models' place. False when the group is off.
    bool UpdateFrame();
    /// The group's calc job: the parts calcFlags asks for
    void RunCalcJob();
    /// Links the head's visible models (pNextVisible), tells the listener of them and returns the first; null: none.
    /// order counts the group's visible models.
    ModelGroupNode* LinkVisible(s32 head, u32 viewMask, u8 layerMask, u32& order);

    /// cull_group_node_add: a new head. nextGroupId: the engine's counter of material group ids (*[g_84ca9cc0]+0x98).
    void AddNode(ModelUnit& unit, bool setsUnk1, u32& nextGroupId);
    /// Takes every model out
    void Clear();
    /// model_group_scene_set
    void SetScene(const RenderPipeline* pScene);

private:
    void ShareGroupId(const ModelUnit& unit, u32& nextGroupId) const;
    void ListPrepared();
    s32 GetDepth(const ModelGroupNode& node) const;
    u32 GetUpdatedNodeCount() const { return nodeCount < nodeLimit ? nodeCount : nodeLimit; }
    void UpdatePlace();
    void TellSceneChange();
};
static_assert(NN_OFFSETOF(ModelGroup, pListener) == 0x48);
static_assert(NN_OFFSETOF(ModelGroup, pPipeline) == 0x60);
static_assert(NN_OFFSETOF(ModelGroup, flags240) == 0x240);
static_assert(NN_OFFSETOF(ModelGroup, pivotBone) == 0x24e);

/// A bone's world matrix as most models give it: the skeleton's, moved by the model's offset
nn::util::MatrixRowMajor4x3f CalcUnitBoneMatrix(const ModelUnit& unit, s32 bone);

// The engine's (not ported)
void OnUnitAdded(ModelGroup& group, ModelUnit& unit);      // the model's virtual +0x280
void OnUnitRemoved(ModelUnit& unit);                       // the model's virtual +0x290
void OnGroupNodeAdded(ModelGroup& group, ModelUnit& unit);   // the engine's listener *[g_84ca9cc0]+0x50
void RemoveSceneGroup(const RenderPipeline& scene, ModelGroup& group);   // f_80809a60
void OnGroupSceneSet(ModelGroup& group);                   // f_80809cb0
nn::util::MatrixRowMajor4x3f GetUnitBoneMatrix(const ModelUnit& unit, s32 bone);   // the model's virtual +0x78
ModelUnit* CastModelUnit(ModelUnit* pUnit);                // null: another kind of model
void ApplyGroupAnimation(ModelGroup& group);               // group_anim_apply_job
void UpdateGroupListener(ModelGroup& group, ModelGroupListener* pListener);
void PrepareUnitPoints(ModelUnit& unit);                   // model_unit_spheres_prepare

}  // namespace gsys
