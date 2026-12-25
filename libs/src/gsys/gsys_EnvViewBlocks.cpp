#include "agl/agl_OcclusionDepth.h"
#include "gsys/gsys_EnvViewBlocks.h"
#include "nn/util/util_MinMax.h"

#include "agl/agl_CubeMap.h"
#include "gsys/gsys_NamedCamera.h"

namespace gsys {

namespace {

/// The view of a camera reflected at a horizontal plane, its x axis turned (so the triangles keep their winding)
nn::util::MatrixRowMajor4x3f CalcMirroredView(const nn::util::MatrixRowMajor4x3f& view, f32 planeHeight) {
    const f32 reflection[3][4] = {
        {1.0f, 0.0f, 0.0f, 0.0f},
        {0.0f, -1.0f, 0.0f, 2.0f * planeHeight},
        {0.0f, 0.0f, 1.0f, 0.0f},
    };
    nn::util::MatrixRowMajor4x3f out;
    for (s32 i = 0; i < 3; ++i) {
        for (s32 j = 0; j < 4; ++j) {
            f32 sum = j == 3 ? view.m[i][3] : 0.0f;
            for (s32 k = 0; k < 3; ++k) sum += view.m[i][k] * reflection[k][j];
            out.m[i][j] = i == 0 ? -sum : sum;
        }
    }
    return out;
}

}  // namespace

nn::util::Float2 SmallViewSource::GetSize() const {
    const u16 depthRows = dimension == Dimension3D ? height : 1;
    return {static_cast<f32>(nn::util::Max<u16>(width, 1)), static_cast<f32>(nn::util::Max(depthRows, height))};
}

void EnvSmallViewBlock::UpdateCamera() {
    const SmallViewSource& source = *pSource;
    const nn::util::Float2 size = source.GetSize();
    sead::PerspectiveProjection perspective(source.nearZ, source.farZ, source.fovy, size.x / size.y);

    if (!NN_UTIL_HAS_ANY(source.flags, SmallViewSourceFlag::MainCamera)) {
        camera.setByMatrix(source.view);
    } else if (const NamedCamera* pMain = FindNamedCamera(*s_pCameraManager, "Main")) {
        const nn::util::MatrixRowMajor4x3f& view = pMain->pCamera->getViewMatrix();
        if (NN_UTIL_HAS_ANY(source.flags, SmallViewSourceFlag::Mirrored)) {
            nn::util::Float3 point{};
            if (source.pPlane != nullptr) source.pPlane->GetPoint(&point);
            camera.setByMatrix(CalcMirroredView(view, point.y));
        } else {
            camera.setByMatrix(view);
        }
    }
    projection.SetDirectMatrix(perspective.GetProjectionMatrix(agl::GetGraphicsDepthMode()), sead::DeviceRotation::kNone);
    camera.updateViewMatrix();
}

void EnvViewBlocks::Update(EnvView* pView, agl::ShaderStorageBlock*, agl::ShaderStorageBlock* pBoundingData) {
    const auto& self = static_cast<const EnvClusterViewBlocks&>(*this);
    auto& views = reinterpret_cast<agl::env::CubeViewArray&>(*pView);
    mutex.Lock();
    for (s32 i = 0; i < blockCount; ++i) {
        EnvSmallViewBlock& block = *ppBlocks[i];
        block.UpdateCamera();

        const u32 index = static_cast<u32>(block.slot + EnvSmallViewBlock::FirstView);
        const nn::util::MatrixRowMajor4x3f& viewMatrix = block.camera.getViewMatrix();
        views.SetViewCamera(index, viewMatrix, block.projection, viewMatrix, s_pCameraUserData);

        block.cluster.pBoundingData = pBoundingData;
        block.cluster.pClusterData = self.pClusterData;
        agl::ViewCamera& viewOrFirst = views.pViews[index < views.viewCount ? index : 0];
        viewOrFirst.pCluster = &block.cluster;
        agl::ViewCamera& view = views.pViews[static_cast<s32>(index)];
        agl::BeginViewFrustumClusterFrame(block.cluster, view.frustum);

        const nn::util::Float2 size = block.pSource->GetSize();
        reinterpret_cast<agl::env::CubeViewScreen*>(viewOrFirst.viewBlock.GetMemberData(agl::env::kCubeViewMemberScreen))
            ->SetSize(size.x, size.y);
        views.WriteViewPool(index, &view, view.frustum.projection, view.frustum, 1, 0);
        block.updated = 1;
    }
    mutex.Unlock();
}

}  // namespace gsys
