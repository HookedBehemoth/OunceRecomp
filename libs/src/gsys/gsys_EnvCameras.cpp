#include <cmath>

#include "gsys/gsys_Env.h"
#include "gsys/gsys_SunShadow.h"
#include "sead/sead_Camera.h"
#include "sead/sead_Projection.h"

namespace gsys {

namespace {

/// The camera a view is drawn with: the holder's attachment when it is in use, else its camera, else the default
const sead::Camera& GetViewCamera(const ShadowCameraHolder& holder, const sead::Camera& defaultCamera) {
    const bool used = (holder.flags & 0x21) != 0 && (holder.flags & 2) != 0;
    if (used && holder.pAttachment != nullptr) return holder.pAttachment->GetCamera();
    return holder.pCamera != nullptr ? *holder.pCamera : defaultCamera;
}

/// projection x view
nn::util::MatrixRowMajor4x4f MultiplyProjectionView(const nn::util::MatrixRowMajor4x4f& projection,
                                                    const nn::util::MatrixRowMajor4x3f& view) {
    nn::util::MatrixRowMajor4x4f out;
    for (s32 i = 0; i < 4; ++i) {
        for (s32 j = 0; j < 4; ++j) {
            out.m[i][j] = projection.m[i][0] * view.m[0][j] + projection.m[i][1] * view.m[1][j] +
                          projection.m[i][2] * view.m[2][j] + (j == 3 ? projection.m[i][3] : 0.0f);
        }
    }
    return out;
}

}  // namespace

void UpdateBa0(EnvBa0* pBa0, EnvView* pView, const RmItem::LightAnchor* pLightAnchor, const void* pUnk10,
               const EnvUpdateGlobals& globals) {
    if (pLightAnchor == nullptr || pUnk10 == nullptr) return;
    const RmModelScene& modelScene = *pBa0->pModelScene;
    const u32 index = pView->index;
    const RmViewRecord& viewRecord = modelScene.pViewRecords[index < modelScene.viewRecordCount ? index : 0];
    const auto* pHolder = reinterpret_cast<const ShadowCameraHolder*>(viewRecord.pCasterRecord);
    if (pHolder == nullptr) return;

    EnvBa0::View& view = pBa0->pViews[index < pBa0->viewCount ? index : 0];
    view.pCamera = &GetViewCamera(*pHolder, *globals.pDefaultCamera);
    view.pProjection = nullptr;
    if (pHolder->pProjection == nullptr) return;
    // (only a perspective projection passes the cast)
    view.pProjection = const_cast<sead::PerspectiveProjection*>(static_cast<const sead::PerspectiveProjection*>(
        agl::utl::CastParameterObject(pHolder->pProjection, ShadowCasterTypeId)));
    if (view.pProjection == nullptr) return;

    view.pCamera->getWorldPosByMatrix(&view.position);
    view.viewProjection = MultiplyProjectionView(view.pProjection->GetProjectionMatrix(globals.graphicsDepthMode),
                                                 view.pCamera->getViewMatrix());
    view.halfHeight = std::tan(view.pProjection->GetFovy() * 0.5f);
    view.halfWidth = view.halfHeight * view.pProjection->GetAspect();
    const nn::util::Float2 offset = view.pProjection->GetOffset();
    view.offsetX = view.halfWidth * (offset.x * 2.0f);
    view.offsetY = view.halfHeight * (offset.y * 2.0f);
    view.index = index;
    view.pFrustum = &pView->pCameras[0].camera;
    view.pSplitDepthRange = &reinterpret_cast<const RmViewRecord*>(pView)->splitDepthRange;
    view.deltaTime = modelScene.deltaTime;
}

}  // namespace gsys
