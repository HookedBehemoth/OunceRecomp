// Compares gsys::EnvViewBlocks::Update (libs/src/gsys/gsys_EnvViewBlocks.cpp) with the engine's f_80499c70 from emu.py, in
// place.
// Rounding: the mirrored view's last column is a sum that can cancel; compared within 2^-21 of its terms.
// Build and run: LIBS=1 hr/port/tests/run.sh small_views [seed]
#include "port/tests/arena.h"

#include "agl/agl_CubeMap.h"
#include "gsys/gsys_EnvViewBlocks.h"
#include "gsys/gsys_NamedCamera.h"

using namespace arena;

namespace agl {
void BeginViewFrustumClusterFrame(ViewFrustumCluster& cluster, const sead::Frustum& frustum) { next(4, {u(&cluster), u(&frustum)}); }
}  // namespace agl
namespace agl::env {
void CubeViewArray::SetViewCamera(u32 index, const nn::util::MatrixRowMajor4x3f& view, sead::Projection& projection,
                                  const nn::util::MatrixRowMajor4x3f& frustum, const u64* pUserData) {
    next(5, {u(this), index, u(&view), u(&projection), u(&frustum), u(pUserData)});
}
void CubeViewArray::WriteViewPool(u32 index, ViewCamera* pView, const nn::util::MatrixRowMajor4x4f& projection,
                                  const sead::Frustum& frustum, u32 a, u32 b) {
    next(6, {u(this), index, u(pView), u(&projection), u(&frustum), a, b});
}
}  // namespace agl::env
namespace gsys {
void RmMutex::Lock() { next(1, {u(this)}); }
void RmMutex::Unlock() { next(2, {u(this)}); }
const NamedCamera* FindNamedCamera(const CameraManager& manager, const char* pName) {
    if (std::strcmp(pName, "Main") != 0) fail("the camera's name");
    next(3, {u(&manager), 0x1b6ce343});
    return at<const NamedCamera*>(kData + 0x10);
}
}  // namespace gsys

namespace {
struct Plane final : gsys::SmallViewPlane {
    void GetPoint(nn::util::Float3* pOut) const override {
        next(7, {u(this)});
        *pOut = at<nn::util::Float3>(u(this) + 8);
    }
};

bool rounded(const Case& k, uint32_t off) {
    const auto& owner = at<gsys::EnvViewBlocks>(k.a[0]);
    for (int i = 0; i < owner.blockCount; i++) {
        const auto& block = *owner.ppBlocks[i];
        const uint64_t word = kData + off, start = u(&block) + 8;
        for (int r = 0; r < 3; r++)
            if (word == start + 8 + 16 * r + 12 || word == start + 0x38 + 16 * r + 12)
                return std::fabs(at<float>(word) - bf(g_want_word)) <= 0x1p-21f * 500.0f;
    }
    return false;
}
}  // namespace

int main(int argc, char** argv) {
    static const sead::DirectCamera camera;
    static const sead::DirectProjection projection;
    static const Plane plane;
    return run(argc, argv, [](const Case& k) {
        auto& owner = at<gsys::EnvViewBlocks>(k.a[0]);
        for (int i = 0; i < owner.blockCount; i++) {
            const uint64_t b = u(owner.ppBlocks[i]), p = at<uint64_t>(at<uint64_t>(b + 0x168) + 0x2f8);
            put_vtable(b + 8, &camera);
            put_vtable(b + 0x70, &projection);
            if (p) put_vtable(p, &plane);
        }
        gsys::EnvUpdateGlobals globals;
        globals.graphicsDepthMode = at<int>(kData + 0x18);
        globals.pCameraManager = at<const gsys::CameraManager*>(kData + 0x20);
        globals.pCameraUserData = at<const uint64_t*>(kData + 0x28);
        owner.Update(&at<gsys::EnvView>(k.a[1]), &at<agl::ShaderStorageBlock>(k.a[2]), &at<agl::ShaderStorageBlock>(k.a[3]), globals);
        // (the matrices and the projection's attributes; the flags around them exactly)
        for (int i = 0; i < owner.blockCount; i++) {
            const uint64_t b = u(owner.ppBlocks[i]);
            floats(&at<float>(b + 8 + 8), 24);
            floats(&at<float>(b + 0x70 + 0x0c), 32), floats(&at<float>(b + 0x70 + 0x98), 22);
        }
    }, rounded);
}
