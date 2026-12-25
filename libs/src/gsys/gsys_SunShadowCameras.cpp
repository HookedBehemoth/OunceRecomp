// The sun shadow's cascade cameras: the shadow module's bind of each cascade's camera, projection and pipeline
// camera view (the engine's view-slot unit, apart from the sun shadow's).

#include "gsys/gsys_Env.h"
#include "gsys/gsys_SunShadow.h"
#include "gsys/gsys_View.h"
#include "nn/util/util_Math.h"

namespace gsys {

namespace {

/// The slot of cascade k for the view: view + stride * k, or slot 0 past the count or when the stride is at most
/// the view
s64 GetCascadeSlot(u32 view, s32 stride, u32 count, u32 k) {
    if (k >= count || static_cast<u32>(stride) <= view) return 0;
    return static_cast<s64>(view) + static_cast<s32>(static_cast<u32>(stride) * k);
}

bool HasNaN(const nn::util::MatrixRowMajor4x4f& m) {
    for (const auto& row : m.m)
        for (const f32 x : row)
            if (nn::util::math::isnan(x)) return true;
    return false;
}

}  // namespace

void SunShadowModule::BindCascadeCameras(RmViewRecord& element) {
    const DepthShadowParam& param = *pParam;
    if (param.createDepthShadow != 1 || param.depthShadow != 1 || (param.maskedLightShadowOnly & 1) != 0) return;
    const u32 view = element.viewSlot;
    if ((viewEnable & (1u << (view & 31))) == 0) return;

    SunShadow& shadow = pShadows[view < shadowCount ? view : 0];
    shadow.FitCascades();
    const s32 count = shadow.cascadeCount;
    for (s32 k = 0; k < count; ++k) {
        sead::DirectCamera& camera = pCameras[GetCascadeSlot(view, cameraStride, cameraCount, static_cast<u32>(k))];
        camera.setByMatrix(shadow.GetRecord(k).planesView);
        camera.updateViewMatrix();

        sead::DirectProjection& projection =
            pProjections[GetCascadeSlot(view, projectionStride, projectionCount, static_cast<u32>(k))];
        const ShadowCascadeRecord& record = shadow.GetRecord(k);
        if (!HasNaN(record.planesProj)) projection.SetDirectMatrix(record.planesProj, sead::DeviceRotation::kNone);

        SetCameraView(element, kCascadeCameraViewBase + static_cast<u32>(k), camera.getViewMatrix(), projection,
                      camera.getViewMatrix(), GetCameraViewUserData());
    }
}

}  // namespace gsys
