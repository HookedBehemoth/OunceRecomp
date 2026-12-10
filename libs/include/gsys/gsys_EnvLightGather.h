// The scene's lights for the frame (EnvBa0): their storage blocks' records and the light clusters they belong to.
// UpdateSceneEnv's GatherEnvLights is this for view 0.
#pragma once

#include "engine/engine_Boundary.h"
#include "agl/agl_DrawContext.h"
#include "agl/agl_ViewFrustumCluster.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_EnvObject.h"
#include "sead/sead_PtrArray.h"

namespace gsys {

/// A light of the scene (an engine class)
struct GUEST_CLASS(vt_scene_light, vt_scene_light_a) SceneLight {
    static constexpr u8 Flag_On = 1u << 0;
    static constexpr u8 Flag_AllClusters = 1u << 7;   // added to every cluster, else to the main one

    u8 reserved000[0xf0] = {};
    const void* pUnkF0 = nullptr;   // +0x0f0: null: the light is off
    u8 reserved0f8[0x10] = {};
    u32 group = 0;                  // +0x108
    u8 reserved10c[0x25] = {};
    u8 viewsOn = 0;                 // +0x131: a bit per view
    u8 flags = 0;                   // +0x132
    u8 reserved133[0x15] = {};
    u8 viewsSeen = 0;               // +0x148: a bit per view

    /// Whether the gathering takes it
    GUEST_VIRTUAL(0xa8) bool IsGathered() const;
    /// Its data for the storage blocks
    GUEST_VIRTUAL(0x60) s32 GetBlockData(EnvObjectBlockData& data);

    bool IsOn() const { return pUnkF0 != nullptr && (flags & Flag_On) != 0; }
};
static_assert(NN_OFFSETOF(SceneLight, pUnkF0) == 0xf0);
static_assert(NN_OFFSETOF(SceneLight, group) == 0x108);
static_assert(NN_OFFSETOF(SceneLight, viewsOn) == 0x131);
static_assert(NN_OFFSETOF(SceneLight, viewsSeen) == 0x148);

struct EnvLightScene;

/// One of the engine's callbacks for a light: what it does is its table's (the lights of a group in use: the copy
/// selected, the view updated, the light gathered)
struct SceneLightCallback {
    const void* pTable = nullptr;
    const void* pArgument = nullptr;   // the copy's number, the view; of the gathering: the scene
    EnvLightScene* pScene = nullptr;
};

/// A list of lights (an engine class)
struct GUEST_CLASS(vt_scene_light_list_a, vt_scene_light_list_b, vt_scene_light_list_c, vt_scene_light_list_d,
                   vt_scene_light_list_e) SceneLightList {
    /// Calls for each light
    GUEST_VIRTUAL(0x20) void ForEach(const SceneLightCallback& callback);
};

/// The lights' part of EnvBa0
struct EnvLightScene {
    static constexpr s32 ListCount = 5;
    static constexpr u32 Flag_NoGather = 1u << 17;

    u8 reserved00000[0x30] = {};
    u32 flags = 0;                                   // +0x00030
    u8 reserved00034[8] = {};
    u32 updatedLists = 0;                            // +0x0003c: a bit per list
    u8 reserved00040[0x10] = {};
    u16 groupMask = 0;                               // +0x00050: the groups in use
    u8 reserved00052[2] = {};
    u8 gatheredLists = 0;                            // +0x00054: a bit per list
    u8 reserved00055[3] = {};
    SceneLightList* pLists[ListCount] = {};            // +0x00058
    u8 reserved00080[0x140] = {};
    s32 currentCopy = 0;                             // +0x001c0: of the lights' own data
    u8 reserved001c4[0xcf0c] = {};
    u32 viewCount = 0;                               // +0x0d0d0
    u8 pad0d0d4[4] = {};
    EnvBa0::View* pViews = nullptr;                  // +0x0d0d8
    u8 reserved0d0e0[0xf6a0] = {};
    sead::PtrArray<agl::ViewFrustumCluster> clusters{};     // +0x1c780
    u8 reserved1c790[0x80] = {};
    agl::ViewFrustumCluster* pMainCluster = nullptr; // +0x1c810
    EnvObjectElementBlock* pElements = nullptr;      // +0x1c818: the current copies' data
    EnvObjectBounds* pBounds = nullptr;              // +0x1c820
    s32 elementCount = 0;                            // +0x1c828
    u8 pad1c82c[4] = {};
    agl::ShaderStorageBlock elementBlock;            // +0x1c830
    agl::ShaderStorageBlock boundsBlock;             // +0x1c8c0

    /// env_light_gather: the frame's lights; only view 0 has any
    GUEST_REPLACE(env_light_gather) void Gather(u32 viewIndex);
    /// The engine's callback for a light of a list (EnvLightGatherCall)
    void GatherLight(SceneLight& light);

private:
    bool IsInUse(const SceneLight& light) const { return ((groupMask >> (light.group & 31)) & 1) != 0; }
};
static_assert(NN_OFFSETOF(EnvLightScene, groupMask) == 0x50);
static_assert(NN_OFFSETOF(EnvLightScene, pLists) == 0x58);
static_assert(NN_OFFSETOF(EnvLightScene, currentCopy) == 0x1c0);
static_assert(NN_OFFSETOF(EnvLightScene, pViews) == NN_OFFSETOF(EnvBa0, pViews));
static_assert(NN_OFFSETOF(EnvLightScene, clusters) == 0x1c780);
static_assert(NN_OFFSETOF(EnvLightScene, pMainCluster) == 0x1c810);
static_assert(NN_OFFSETOF(EnvLightScene, elementBlock) == NN_OFFSETOF(EnvBa0, elementBlock));
static_assert(NN_OFFSETOF(EnvLightScene, boundsBlock) == NN_OFFSETOF(EnvBa0, boundsBlock));

/// The engine's callback for a light of a list as the game makes it: its scene at +0x08, and a call of GatherLight built
/// into its function (env_light_gather_one)
struct EnvLightGatherCall {
    const void* pVirtuals = nullptr;
    EnvLightScene* pScene = nullptr;   // +0x08

    GUEST_REPLACE(env_light_gather_one) void Invoke(SceneLight& light) const;
};
static_assert(NN_OFFSETOF(EnvLightGatherCall, pScene) == 0x08);

}  // namespace gsys
