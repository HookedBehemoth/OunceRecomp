// Compares gsys::EnvLightScene::Gather (libs/src/gsys/gsys_EnvLightGather.cpp, with the clusters' AddObject) with the
// engine's env_light_gather from emu.py, in place: every integer exactly (a record's and a cluster's words are copies).
// Coverage 520 / 540 (unreached: the retries when two threads meet). Twenty-two planted bugs noticed.
// Limits: the lights' virtual functions and their update are stand-ins; one thread.
// Build and run: LIBS=1 hr/port/tests/run.sh env_light_gather [seed]
#include "port/tests/arena.h"

#include "gsys/gsys_EnvLightGather.h"

using namespace arena;

enum Tag : uint32_t { T_SELECT = 1, T_UPDATE, T_GATHERED, T_DATA };

namespace gsys {
void SceneLight::SelectCopy(s32 copy) { next(T_SELECT, {u(this), static_cast<uint32_t>(copy)}); }
void SceneLight::UpdateView(const EnvBa0::View& view) { next(T_UPDATE, {u(this), u(&view)}); }
bool SceneLight::IsGathered() const {
    // (the engine knows three functions that return true)
    if (at<uint64_t>(at<uint64_t>(u(this)) + 0xa8) >= 0x80000000) return true;
    return next(T_GATHERED, {u(this)})[1] & 1;
}
s32 SceneLight::GetBlockData(EnvObjectBlockData& data) {
    const uint64_t* e = next(T_DATA, {u(this)});
    if (e[1]) data.pElement = reinterpret_cast<const EnvObjectElement*>(e[1]);
    if (e[2]) data.pBounds = reinterpret_cast<const EnvObjectBounds*>(e[2]);
    return static_cast<s32>(e[3]);
}
void SceneLightList::ForEach(const Callback& callback) {
    const uint64_t list = u(this);
    for (uint32_t i = 0; i < at<uint32_t>(list + 8); i++) callback(*at<SceneLight**>(list + 0x10)[i]);
}
}  // namespace gsys

int main(int argc, char** argv) {
    g_exact = true;
    return run(argc, argv, [](const Case& k) {
        auto& scene = at<gsys::EnvLightScene>(k.a[0]);
        block(&scene.elementBlock), block(&scene.boundsBlock);
        block(&scene.pMainCluster->indexBlock);
        for (int i = 0; i < scene.clusters.size(); i++) block(&scene.clusters[i]->indexBlock);
        scene.Gather(static_cast<u32>(k.a[1]));
    });
}
