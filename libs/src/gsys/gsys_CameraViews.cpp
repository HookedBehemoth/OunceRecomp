// The pipeline's camera views
#include "agl/agl_ViewFrustumCluster.h"
#include "agl/agl_OcclusionDepth.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_SunShadow.h"
#include "gsys/gsys_View.h"
#include "sead/sead_Frustum.h"

namespace gsys {

const sead::Camera& GetDefaultCamera() { return *reinterpret_cast<const sead::Camera*>(engine::pDefaultCamera); }
sead::ProjectionRoot& GetDefaultProjection() { return *reinterpret_cast<sead::ProjectionRoot*>(engine::pDefaultProjection); }

void SetCameraView(RmViewRecord& element, u32 index, const nn::util::MatrixRowMajor4x3f& view,
                   sead::ProjectionRoot& projection, const nn::util::MatrixRowMajor4x3f& cullView, const u64* pUserData) {
    agl::ViewCamera& record = element.GetCamera(index);
    agl::UpdateViewCamera(record, view, projection, cullView, *pUserData);
}

void UpdateMainCameraViews(RmViewRecord& element, bool cullWithMainCamera) {
    const u64* pUserData = reinterpret_cast<const u64*>(element.cameraUserData);
    const agl::lyr::Layer& holder = *element.pCameraHolder;
    const sead::Camera& camera = holder.pCamera != nullptr ? *holder.pCamera : GetDefaultCamera();

    const agl::lyr::LayerAttachment* pCullAttachment = cullWithMainCamera ? nullptr : holder.GetUsedAttachment();
    const nn::util::MatrixRowMajor4x3f& cullView =
        pCullAttachment != nullptr ? pCullAttachment->view : camera.getViewMatrix();

    for (u32 i = 0; i < kMainCameraViewCount; ++i) {
        if (const agl::lyr::LayerAttachment* pAttachment = holder.GetUsedAttachment()) {
            SetCameraView(element, i, pAttachment->view, *pAttachment->pProjection, cullView, pUserData);
        } else {
            sead::ProjectionRoot& projection = holder.pProjection != nullptr ? *holder.pProjection : GetDefaultProjection();
            SetCameraView(element, i, camera.getViewMatrix(), projection, cullView, pUserData);
        }
    }
    element.smallBlock.BeginFrame(element.pCameras[0].frustum);
}

}  // namespace gsys
