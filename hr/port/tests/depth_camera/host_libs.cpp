// The libs side of the occlusion depth buffer's cameras: agl::DepthBufferEx::SetCamera and BeginFrame (arena.h).
#include "port/tests/arena.h"

#include "agl/agl_OcclusionDepth.h"

using namespace arena;

int main(int argc, char** argv) {
    return run(argc, argv, [](const Case& k) {
        auto& d = at<agl::DepthBufferEx>(k.a[0]);
        if (k.kind == 0) {
            d.SetCamera(bf(k.a[2]), at<sead::Frustum>(k.a[1]));
            floats(d.cameraView), floats(d.moved), floats(d.turned), floats(d.fovyChanged);
            return;
        }
        block(&d.viewBlock);
        d.BeginFrame(at<nn::util::MatrixRowMajor4x3f>(k.a[1]), at<nn::util::MatrixRowMajor4x4f>(k.a[2]));
    });
}
