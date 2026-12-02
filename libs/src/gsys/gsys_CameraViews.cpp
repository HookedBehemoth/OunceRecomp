// The pipeline's camera views (view_camera_set, view_main_records_set).
#include "agl/agl_ViewFrustumCluster.h"
#include "gsys/gsys_SunShadow.h"
#include "gsys/gsys_View.h"
#include "sead/sead_Frustum.h"

namespace gsys {

void SetCameraView(SunShadowViewElement& element, u32 index, const nn::util::MatrixRowMajor4x3f& view,
                   sead::Projection& projection, const nn::util::MatrixRowMajor4x3f& cullView, const u64* pUserData) {
    sead::CameraView& record = element.pCameraViews[index < element.cameraViewCount ? index : 0];
    sead::UpdateCameraView(record, view, projection, cullView, *pUserData, static_cast<s32>(GetGraphicsDepthMode()));
}

namespace {

/// The holder's attachment when it is in use
const ShadowCameraAttachment* GetUsedAttachment(const ShadowCameraHolder& holder) {
    const bool used = (holder.flags & 0x21) != 0 && (holder.flags & 2) != 0;
    return used ? holder.pAttachment : nullptr;
}

}  // namespace

void UpdateMainCameraViews(SunShadowViewElement& element, bool cullWithMainCamera, agl::ViewFrustumCluster& cluster,
                           const u64* pUserData) {
    const ShadowCameraHolder& holder = *element.pHolder;
    const sead::Camera& camera = holder.pCamera != nullptr ? *holder.pCamera : GetDefaultCamera();

    const ShadowCameraAttachment* pCullAttachment = cullWithMainCamera ? nullptr : GetUsedAttachment(holder);
    const nn::util::MatrixRowMajor4x3f& cullView =
        pCullAttachment != nullptr ? pCullAttachment->view : camera.getViewMatrix();

    for (u32 i = 0; i < kMainCameraViewCount; ++i) {
        if (const ShadowCameraAttachment* pAttachment = GetUsedAttachment(holder)) {
            SetCameraView(element, i, pAttachment->view, *pAttachment->pProjection, cullView, pUserData);
        } else {
            sead::Projection& projection = holder.pProjection != nullptr ? *holder.pProjection : GetDefaultProjection();
            SetCameraView(element, i, camera.getViewMatrix(), projection, cullView, pUserData);
        }
    }
    agl::BeginViewFrustumClusterFrame(cluster, element.pCameraViews[0].frustum);
}

}  // namespace gsys
