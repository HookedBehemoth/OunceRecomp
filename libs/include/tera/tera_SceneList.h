#pragma once

#include "nn/os/os_Mutex.h"
#include "sead/sead_OffsetList.h"
#include "tera/tera_Node.h"

namespace tera {

struct GraphicsConfig;

class SceneStage;

// Told when a scene was loaded
class SceneAddedCallback {
public:
    virtual void OnSceneAdded(Scene& scene) = 0;
    virtual bool IsSet() = 0;
};

// Is in the list of those told of every scene; its callback is at +0x08.
struct SceneAddedListener {
    u8 unk_00[0x8];
    u8 callback[0x8];
    sead::ListNode node;

    SceneAddedCallback& GetCallback() { return *reinterpret_cast<SceneAddedCallback*>(callback); }
};

struct SceneAddedListeners {
    sead::OffsetList<SceneAddedListener> list;   // +0x00
    nn::os::MutexType mutex;                     // +0x18

    static SceneAddedListeners* s_pInstance;
};
static_assert(NN_OFFSETOF(SceneAddedListeners, mutex) == 0x18);

// What a scene is loaded with
struct SceneLoadArg {
    u8 unk_00[0x33];
    u8 draws;          // +0x33: bit 0: the scene draws
    u8 unk_34;
    u8 unk_35;         // +0x35: into Show
    u8 unk_36[0x2];
    u8 callback[0x8];  // +0x38

    SceneAddedCallback& GetCallback() { return *reinterpret_cast<SceneAddedCallback*>(callback); }
};
static_assert(NN_OFFSETOF(SceneLoadArg, draws) == 0x33);
static_assert(NN_OFFSETOF(SceneLoadArg, callback) == 0x38);

// The loaded scenes
struct SceneList {
    u8 unk_000[0x270];
    SceneStage* stage;             // +0x270
    u8 unk_278[0x2c8 - 0x278];
    sead::PtrArray<Scene> scenes;  // +0x2c8

    // Adds a loaded scene (the last part of f_80b0c4e0): its number among those of the same folder, its draw flag; then
    // tells everyone.
    void Add(Scene& scene, SceneLoadArg& arg);
    // The engine's (f_809dc340, not ported)
    static void Show(GraphicsConfig* pGraphics, SceneStage* stage, Scene& scene, u8 how);

private:
    u8 FindIndex(const Scene& scene) const;
};
static_assert(NN_OFFSETOF(SceneList, stage) == 0x270);
static_assert(NN_OFFSETOF(SceneList, scenes) == 0x2c8);

}  // namespace tera
