#include "nn/util/util_MinMax.h"
#include "tera/tera_SceneList.h"

#include <cstring>

#include "tera/tera_System.h"

namespace tera {

SceneAddedListeners* SceneAddedListeners::s_pInstance = nullptr;

namespace {

constexpr u32 kIndexShift = 8;   // Scene::id

}  // namespace

// One above the highest index of the scenes of the same folder
u8 SceneList::FindIndex(const Scene& scene) const {
    s32 last = -1;
    for (const Scene* other : scenes) {
        if (std::strcmp(other->folder_name, scene.folder_name) == 0) last = nn::util::Max(last, other->id >> kIndexShift);
    }
    return static_cast<u8>(last + 1);
}

void SceneList::Add(Scene& scene, SceneLoadArg& arg) {
    scene.id = static_cast<u16>((scene.id & 0xff) | FindIndex(scene) << kIndexShift);
    if ((arg.draws & 1) == 0) scene.flags &= ~static_cast<u32>(SceneFlag::kDraw);
    if (arg.GetCallback().IsSet()) arg.GetCallback().OnSceneAdded(scene);

    System& system = System::GetInstance();
    nn::os::LockMutex(&system.mutex_a48);
    nn::os::LockMutex(&system.mutex_a68);
    if (NN_UTIL_HAS_ANY(system.flags, SystemFlag::Runs)) Show(system.graphics, stage, scene, arg.unk_35);
    nn::os::UnlockMutex(&system.mutex_a68);
    nn::os::UnlockMutex(&system.mutex_a48);
    scenes.pushBack(&scene);

    SceneAddedListeners& listeners = *SceneAddedListeners::s_pInstance;
    nn::os::LockMutex(&listeners.mutex);
    for (SceneAddedListener* listener : listeners.list) listener->GetCallback().OnSceneAdded(scene);
    nn::os::UnlockMutex(&listeners.mutex);
}

}  // namespace tera
