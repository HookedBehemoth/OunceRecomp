// The pipeline's camera views (view_camera_set, view_main_records_set).
#include "agl/agl_ViewFrustumCluster.h"
#include "agl/agl_OcclusionDepth.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_SunShadow.h"
#include "gsys/gsys_View.h"
#include "sead/sead_Frustum.h"

namespace gsys {

void SetCameraView(RmViewRecord& element, u32 index, const nn::util::MatrixRowMajor4x3f& view,
                   sead::Projection& projection, const nn::util::MatrixRowMajor4x3f& cullView, const u64* pUserData) {
    agl::ViewCamera& record = element.GetCamera(index);
    agl::UpdateViewCamera(record, view, projection, cullView, *pUserData, static_cast<s32>(agl::s_GraphicsDepthMode));
}

void UpdateMainCameraViews(RmViewRecord& element, bool cullWithMainCamera, agl::ViewFrustumCluster& cluster,
                           const u64* pUserData) {
    const ViewCameraHolder& holder = *element.pCameraHolder;
    const sead::Camera& camera = holder.pCamera != nullptr ? *holder.pCamera : GetDefaultCamera();

    const ViewCameraAttachment* pCullAttachment = cullWithMainCamera ? nullptr : holder.GetUsedAttachment();
    const nn::util::MatrixRowMajor4x3f& cullView =
        pCullAttachment != nullptr ? pCullAttachment->view : camera.getViewMatrix();

    for (u32 i = 0; i < kMainCameraViewCount; ++i) {
        if (const ViewCameraAttachment* pAttachment = holder.GetUsedAttachment()) {
            SetCameraView(element, i, pAttachment->view, *pAttachment->pProjection, cullView, pUserData);
        } else {
            sead::Projection& projection = holder.pProjection != nullptr ? *holder.pProjection : GetDefaultProjection();
            SetCameraView(element, i, camera.getViewMatrix(), projection, cullView, pUserData);
        }
    }
    agl::BeginViewFrustumClusterFrame(cluster, element.pCameras[0].frustum);
}

}  // namespace gsys
