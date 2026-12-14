#include "gsys/gsys_EnvLightGather.h"

#include "engine/engine_Calls.h"
#include "agl/agl_DrawRecord.h"

namespace gsys {

void GatherEnvLights(EnvBa0* pBa0) { reinterpret_cast<EnvLightScene*>(pBa0)->Gather(0); }

void EnvLightGatherCall::Invoke(SceneLight& light) const { pScene->GatherLight(light); }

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
    for (s32 i = 0; i < ListCount; ++i) {
        if (((updatedLists >> i) & 1) != 0) pLists[i]->ForEach({engine::pLightSelectCopy, &copy, this});
    }

    elementBlock.FlipCopy();
    boundsBlock.FlipCopy();
    pElements = reinterpret_cast<EnvObjectElementBlock*>(elementBlock.GetMemberData(0));
    pBounds = reinterpret_cast<EnvObjectBounds*>(boundsBlock.GetMemberData(0));
    elementCount = 0;
    for (s32 i = 0; i < ListCount; ++i) {
        if (((updatedLists >> i) & 1) == 0) continue;
        pLists[i]->ForEach({engine::pLightUpdateView, &view, this});
        if (((gatheredLists >> i) & 1) == 0 || (flags & Flag_NoGather) != 0) continue;
        pLists[i]->ForEach({engine::pLightGather, this, nullptr});   // (GatherLight for each)
    }
}

void SceneLight::DrawDebugShapeIfSeen(agl::DrawHolder& holder, const agl::ViewCamera& camera,
                                      const nn::util::MatrixRowMajor4x4f& projection, u32 viewSlot) {
    if (!IsOn() || !IsGathered() || !IsSeen(viewSlot)) return;
    DrawDebugShape(holder, camera, projection, viewSlot);
}

void SceneLight::DrawDebugSecondIfSeen(agl::DrawHolder& holder, const agl::ViewCamera& camera,
                                       const nn::util::MatrixRowMajor4x4f& projection, u32 viewSlot) {
    if (!IsOn() || !IsGathered() || !IsSeen(viewSlot)) return;
    DrawDebugSecond(holder, camera, projection, viewSlot);
}

void EnvLightScene::DrawDebug(agl::DrawHolder& holder, const RmViewRecord& view) {
    constexpr u32 kGroupSixDebug = 1u << 20;   // (flags) group 6's lights' debug draws
    constexpr u32 kDebugGroup = 6;
    if (pDebugLights != nullptr) DrawEnvDebugLights(pDebugLights, holder, view);
    if (debugLists == 0 && (flags & kGroupSixDebug) == 0) return;
    const RmModelScene& scene = *pModelScene;
    const u8 viewSlot = view.viewSlot;
    const RmViewRecord& sceneView = scene.pViewRecords[viewSlot < scene.viewRecordCount ? viewSlot : 0u];
    if (sceneView.pCameraHolder == nullptr) return;

    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = !NN_UTIL_HAS_ANY(debugFlags, EnvLightDebugFlag::NoDepthTest);
    state.depthWrite = 0;
    state.flags &= ~1u;
    state.cullMode = 0;
    agl::record::Apply(state, holder);

    const agl::ViewCamera& camera = *view.pCameras;
    const nn::util::MatrixRowMajor4x4f& projection = camera.frustum.projection;
    const auto forLists = [&](u32 lists, auto&& draw) {
        for (s32 i = 0; i < ListCount; i++) {
            if (((updatedLists & lists) >> i & 1) != 0) pLists[i]->ForEachInUse(draw);
        }
    };
    if (NN_UTIL_HAS_ANY(debugFlags, EnvLightDebugFlag::Shapes)) {
        forLists(debugLists, [&](SceneLight& light) { light.DrawDebugShapeIfSeen(holder, camera, projection, viewSlot); });
        if (NN_UTIL_HAS_ANY(debugFlags, EnvLightDebugFlag::Seconds)) {
            forLists(debugLists, [&](SceneLight& light) { light.DrawDebugSecondIfSeen(holder, camera, projection, viewSlot); });
        }
    }
    // (EnvLightDebugFlag::Kinds: the game walks the lights of the groups in use, asks each its kind and draws nothing)
    if ((flags & kGroupSixDebug) != 0) {
        forLists(~0u, [&](SceneLight& light) {
            if (light.group == kDebugGroup) DrawSceneLightDebug(light, holder, camera, projection, viewSlot);
        });
    }
}

}  // namespace gsys
