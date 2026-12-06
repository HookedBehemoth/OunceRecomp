// A view's camera
#include "agl/agl_ViewCamera.h"

#include "nn/util/util_Matrix.h"

namespace agl {

namespace {

bool IsSame(const nn::util::MatrixRowMajor4x3f& a, const nn::util::MatrixRowMajor4x3f& b) {
    for (s32 row = 0; row < 3; ++row) {
        for (s32 column = 0; column < 4; ++column) {
            if (!(a.m[row][column] == b.m[row][column])) return false;
        }
    }
    return true;
}

}  // namespace

void UpdateViewCamera(ViewCamera& camera, const nn::util::MatrixRowMajor4x3f& viewMatrix, sead::Projection& projection,
                      const nn::util::MatrixRowMajor4x3f& frustumCamera, u64 userData, sead::DepthMode globalDepthMode) {
    camera.viewMatrix = viewMatrix;
    camera.frustum.Set(frustumCamera, projection, globalDepthMode);
    camera.userData = userData;

    u8 flags = static_cast<u8>(camera.flags46a & ~(ViewCamera::Flag46a_InverseFromFrustum | ViewCamera::Flag46a_ProjectionSign));
    if (IsSame(camera.viewMatrix, camera.frustum.view)) {
        camera.inverseView = camera.frustum.inverseView;
        flags |= ViewCamera::Flag46a_InverseFromFrustum;
    } else {
        (void)nn::util::MatrixInverse(&camera.inverseView, camera.viewMatrix);
    }
    if ((camera.frustum.flags & sead::Frustum::Flag_ProjectionSign) != 0) flags |= ViewCamera::Flag46a_ProjectionSign;
    camera.flags46a = flags;
    camera.volume.SetFromFrustum(camera.frustum, camera.flags468);
}

}  // namespace agl
