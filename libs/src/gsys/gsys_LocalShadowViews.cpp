// The local depth shadows' views
#include "gsys/gsys_Env.h"
#include "gsys/gsys_LocalShadow.h"
#include "gsys/gsys_View.h"

namespace gsys {
namespace {

constexpr u64 kNoUserData = 0;
constexpr bool kAlways = true;
constexpr bool kNoCameraCut = false;

void WriteCameraBlock(RmViewRecord& view, u32 camera) {
    RenderViewCamera& record = view.pCameras[camera];
    view.WriteViewPool(camera, record.viewMatrix, record.frustum.projection, record.frustum, kAlways, kNoCameraCut);
}

}  // namespace

void LocalShadowManager::UpdateLightViews(s32 first, s32 step) {
    if ((modeA & 1) != 0 || (modeB & 1) != 0) return;
    const s32 count = casterLightCount;
    for (s64 i = first; i < count; i += step) {
        const LocalShadowLightSlot& slot = *ppCasterLights[i];
        LocalShadowLight& light = *slot.pLight;
        if ((light.flags & LocalLightFlag::kBoxUpdated) == 0) continue;
        const s32 lightsPerList = kLocalShadowLightsPerList[lightsPerListIndex];
        const u32 list = static_cast<u32>(slot.lightIndex / lightsPerList);
        const u32 camera = static_cast<u32>(slot.lightIndex % lightsPerList);
        RmViewRecord& view = *pPassList[list < passListCount ? list : 0].pView;
        SetCameraView(view, camera, light.camera.view, sead::ProjectionRoot::Of(light.projection), light.camera.view, &kNoUserData);
        WriteCameraBlock(view, camera);
    }
}

void LocalShadowManager::UpdateCasterView(RmViewRecord& mainView, bool isFirstView,
                                          const nn::util::Float3& sunDirection) {
    constexpr u32 kSetupFlag4 = 1u << 4;
    constexpr u32 kSetupFlags78 = 3u << 7;
    flags = flags & ~LocalManagerFlag::kOff;
    if (isFirstView && ((modeA & 1) != 0 || (modeB & 1) != 0)) {
        CollectCasterBox(mainView);
        modeA = 0;
        depthMap.cameraBox = NN_UTIL_HAS_ANY(flags, LocalManagerFlag::kOwnCasterBox) ? casterBox : fixedCasterBox;
        depthMap.direction = sunDirection;
        depthMap.UpdateCamera();
        flags = flags | LocalManagerFlag::kCasterCameraSet;
    }
    RmViewRecord& view = *pCasterView;
    SetCameraView(view, 0, depthMap.camera.view, sead::ProjectionRoot::Of(depthMap.projection), depthMap.camera.view, &kNoUserData);
    WriteCameraBlock(view, 0);
    view.setupFlags = (view.setupFlags & ~kSetupFlag4) | kSetupFlags78;
    view.WriteSetup(0, 0, 0, 0, sead::Frustum::kIdentity43, {});
}

}  // namespace gsys
