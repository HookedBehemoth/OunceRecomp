// The scene's lights for the frame (EnvBa0): their storage blocks' records and the light clusters they belong to.
// UpdateSceneEnv's GatherEnvLights is this for view 0.
#pragma once

#include "engine/engine_Boundary.h"
#include "agl/agl_DrawContext.h"
#include "agl/agl_ViewFrustumCluster.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_EnvObject.h"
#include "sead/sead_PtrArray.h"
#include "nn/util/util_EnumFlags.h"

namespace gsys {

/// SceneLight::flags
enum class SceneLightFlag : u8 {
    None = 0,
    On = 1u << 0,
    AllClusters = 1u << 7,          // added to every cluster, else to the main one
};
NN_UTIL_ENUM_FLAGS(SceneLightFlag)

/// A light of the scene (an engine class)
struct GUEST_CLASS(vt_scene_light, vt_scene_light_a) SceneLight {
    u8 reserved000[0xf0] = {};
    const void* pUnkF0 = nullptr;   // +0x0f0: null: the light is off
    u8 reserved0f8[0x10] = {};
    u32 group = 0;                  // +0x108
    u8 reserved10c[0x25] = {};
    u8 viewsOn = 0;                 // +0x131: a bit per view
    SceneLightFlag flags = SceneLightFlag::None;  // +0x132
    u8 reserved133[0x15] = {};
    u8 viewsSeen = 0;               // +0x148: a bit per view

    /// Whether the gathering takes it
    GUEST_VIRTUAL(0xa8) bool IsGathered() const;
    /// Its debug shape (a spot light's cones; none for a point light), through the camera and the projection
    GUEST_VIRTUAL(0xb0) void DrawDebugShape(agl::DrawHolder& holder, const agl::ViewCamera& camera,
                                            const nn::util::MatrixRowMajor4x4f& projection, u32 viewSlot);
    /// Its second debug draw (none for the point and spot lights)
    GUEST_VIRTUAL(0xb8) void DrawDebugSecond(agl::DrawHolder& holder, const agl::ViewCamera& camera,
                                             const nn::util::MatrixRowMajor4x4f& projection, u32 viewSlot);
    /// The debug shape when the light is on, gathered and on and seen in the view
    GUEST_REPLACE(scene_light_debug_shape_draw) void DrawDebugShapeIfSeen(agl::DrawHolder& holder,
                                                                          const agl::ViewCamera& camera,
                                                                          const nn::util::MatrixRowMajor4x4f& projection,
                                                                          u32 viewSlot);
    /// The same with the second debug draw
    GUEST_REPLACE(scene_light_debug_second_draw) void DrawDebugSecondIfSeen(agl::DrawHolder& holder,
                                                                            const agl::ViewCamera& camera,
                                                                            const nn::util::MatrixRowMajor4x4f& projection,
                                                                            u32 viewSlot);
    /// Its data for the storage blocks
    GUEST_VIRTUAL(0x60) s32 GetBlockData(EnvObjectBlockData& data);

    bool IsOn() const { return pUnkF0 != nullptr && NN_UTIL_HAS_ANY(flags, SceneLightFlag::On); }

private:
    bool IsSeen(u32 viewSlot) const {
        const u32 bit = 1u << viewSlot;
        return (viewsOn & bit) != 0 && (viewsSeen & bit) != 0;
    }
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

    /// Calls the function for each light in use, the list locked (every list's +0x28, which calls a callback)
    template <typename F>
    void ForEachInUse(F&& function) {
        nn::os::LockMutex(&mutex);
        for (s32 i = 0; i < count; i++) function(*ppLights[i]);
        nn::os::UnlockMutex(&mutex);
    }

    u8 reserved00[8];
    nn::os::MutexType mutex;      // +0x08
    u8 reserved28[0x20];
    s32 count;                    // +0x48: the lights in use
    s32 capacity;                 // +0x4c
    SceneLight** ppLights;        // +0x50
};
static_assert(NN_OFFSETOF(SceneLightList, mutex) == 0x08);
static_assert(NN_OFFSETOF(SceneLightList, count) == 0x48);
static_assert(NN_OFFSETOF(SceneLightList, ppLights) == 0x50);

/// The lights' debug draws the scene's lights take (EnvLightScene::debugFlags)
enum class EnvLightDebugFlag : u32 {
    None = 0,
    Shapes = 1u << 15,        // the debug shapes of the lights of the lists of debugLists
    Seconds = 1u << 16,       // with Shapes: their second debug draws too
    Kinds = 1u << 18,         // a walk of the lights of the groups in use that draws nothing
    NoDepthTest = 1u << 30,
};
NN_UTIL_ENUM_FLAGS(EnvLightDebugFlag)

/// The lights of group 6's debug draw (scene_light_debug_draw)
GUEST_CALL(scene_light_debug_draw) void DrawSceneLightDebug(SceneLight& light, agl::DrawHolder& holder,
                                                            const agl::ViewCamera& camera,
                                                            const nn::util::MatrixRowMajor4x4f& projection, u32 viewSlot);
/// The object of more lights the scene's lights have at +0xd008 for their debug draw (its entries' lights at +0x180)
struct EnvDebugLights;
/// Its debug draw (env_debug_lights_draw)
GUEST_CALL(env_debug_lights_draw) void DrawEnvDebugLights(EnvDebugLights* pLights, agl::DrawHolder& holder, const RmViewRecord& view);

/// EnvLightScene::flags
enum class EnvLightSceneFlag : u32 {
    None = 0,
    NoGather = 1u << 17,
    GroupSixDebug = 1u << 20,                        // group 6's lights' debug draws
};
NN_UTIL_ENUM_FLAGS(EnvLightSceneFlag)

/// The lights' part of EnvBa0
struct EnvLightScene {
    static constexpr s32 ListCount = 5;

    u8 reserved00000[0x28] = {};
    const RmModelScene* pModelScene = nullptr;       // +0x00028
    EnvLightSceneFlag flags = EnvLightSceneFlag::None;  // +0x00030
    EnvLightDebugFlag debugFlags = EnvLightDebugFlag::None;   // +0x00034
    u8 reserved00038[4] = {};
    u32 updatedLists = 0;                            // +0x0003c: a bit per list
    u32 debugLists = 0;                              // +0x00040: a bit per list: their lights' debug shapes are drawn
    u8 reserved00044[0xc] = {};
    u16 groupMask = 0;                               // +0x00050: the groups in use
    u8 reserved00052[2] = {};
    u8 gatheredLists = 0;                            // +0x00054: a bit per list
    u8 reserved00055[3] = {};
    SceneLightList* pLists[ListCount] = {};            // +0x00058
    u8 reserved00080[0x140] = {};
    s32 currentCopy = 0;                             // +0x001c0: of the lights' own data
    u8 reserved001c4[0xd008 - 0x1c4] = {};
    EnvDebugLights* pDebugLights = nullptr;          // +0x0d008: more lights the debug draw shows (env_debug_lights_draw)
    u8 reserved0d010[0xd0d0 - 0xd010] = {};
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
    /// The lights' debug draws into the view, of debugFlags (and group 6's of flags bit 20)
    GUEST_REPLACE(env_lights_debug_draw) void DrawDebug(agl::DrawHolder& holder, const RmViewRecord& view);

private:
    bool IsInUse(const SceneLight& light) const { return ((groupMask >> (light.group & 31)) & 1) != 0; }
};
static_assert(NN_OFFSETOF(EnvLightScene, pModelScene) == NN_OFFSETOF(EnvBa0, pModelScene));
static_assert(NN_OFFSETOF(EnvLightScene, debugFlags) == 0x34);
static_assert(NN_OFFSETOF(EnvLightScene, debugLists) == 0x40);
static_assert(NN_OFFSETOF(EnvLightScene, pDebugLights) == 0xd008);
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
