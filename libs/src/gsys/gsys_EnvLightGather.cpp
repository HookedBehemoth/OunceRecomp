#include "gsys/gsys_EnvLightGather.h"

#include "engine/engine_Calls.h"

namespace gsys {

namespace {
constexpr usize kVirtual_ForEach = 4;
constexpr usize kVirtual_GetBlockData = 12;
constexpr usize kVirtual_IsGathered = 21;
}  // namespace

bool SceneLight::IsGathered() const {
    return (engine::GetCalls().scene_light_is_gathered(engine::GetVirtual(this, kVirtual_IsGathered), this) & 1) != 0;
}

s32 SceneLight::GetBlockData(EnvObjectBlockData& data) {
    return engine::GetCalls().env_object_block_data(engine::GetVirtual(this, kVirtual_GetBlockData), this, &data);
}

void SceneLightList::ForEach(const SceneLightCallback& callback) {
    engine::GetCalls().scene_light_for_each(engine::GetVirtual(this, kVirtual_ForEach), this, &callback);
}

void GatherEnvLights(EnvBa0* pBa0) { reinterpret_cast<EnvLightScene*>(pBa0)->Gather(0); }

void EnvLightScene::GatherLight(SceneLight& light) {
    if (!IsInUse(light) || !light.IsOn() || !light.IsGathered()) return;
    if ((light.viewsOn & 1) == 0 || (light.viewsSeen & 1) == 0) return;

    EnvObjectElement element;
    EnvObjectBounds bounds;
    EnvObjectBlockData data{&element, &bounds};
    const s32 count = light.GetBlockData(data);
    if (count < 1) return;
    const s32 index = elementCount;
    elementCount += count;
    if (index >= pElements->capacity) return;
    pElements->elements[index] = *data.pElement;
    pBounds[index] = *data.pBounds;

    const nn::util::Float4 sphere = pBounds[index].sphere;
    if ((light.flags & SceneLight::Flag_AllClusters) == 0) {
        pMainCluster->AddObject(0, static_cast<u32>(index), sphere, true);
        return;
    }
    for (s32 i = 0; i < clusters.size(); ++i) clusters[i]->AddObject(0, static_cast<u32>(index), sphere, true);
}

void EnvLightScene::Gather(u32 viewIndex) {
    const EnvBa0::View& view = pViews[viewIndex < viewCount ? viewIndex : 0];
    if (view.pCamera == nullptr || viewIndex != 0 || view.pProjection == nullptr) return;

    currentCopy = 1 - currentCopy;
    const s32 copy = currentCopy;
    const engine::Addresses& addresses = engine::GetAddresses();
    for (s32 i = 0; i < ListCount; ++i) {
        if (((updatedLists >> i) & 1) != 0) pLists[i]->ForEach({addresses.pLightSelectCopy, &copy, this});
    }

    elementBlock.FlipCopy();
    boundsBlock.FlipCopy();
    pElements = reinterpret_cast<EnvObjectElementBlock*>(elementBlock.GetMemberData(0));
    pBounds = reinterpret_cast<EnvObjectBounds*>(boundsBlock.GetMemberData(0));
    elementCount = 0;
    for (s32 i = 0; i < ListCount; ++i) {
        if (((updatedLists >> i) & 1) == 0) continue;
        pLists[i]->ForEach({addresses.pLightUpdateView, &view, this});
        if (((gatheredLists >> i) & 1) == 0 || (flags & Flag_NoGather) != 0) continue;
        pLists[i]->ForEach({addresses.pLightGather, this, nullptr});   // (GatherLight for each)
    }
}

}  // namespace gsys
