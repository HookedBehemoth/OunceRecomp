// Compares LocalShadowManager::UpdateLightViews and UpdateCasterView (libs/src/gsys/gsys_LocalShadowViews.cpp) with the
// engine's 0x803546f0 and 0x80352060 from emu.py, in place. Every word is compared exactly: nothing here is computed.
// The engine's 0x803546f0 has the camera's set-up inlined: here it is the port's SetCameraView (gsys_CameraViews.cpp).
// Stand-ins, logged: the frustum's set-up, the matrix inverse, the view's blocks (WriteViewPool, WriteSetup: they have
// their own tests), the casters' box and the map's camera (not ported), and SetCameraView where the engine calls it.
// Coverage 330 / 332 (the rest: a slot past the list, which the loop rules out). All 70 planted bugs noticed.
// Build and run: LIBS=1 hr/port/tests/run.sh local_shadow_views [seed]
#include "port/tests/arena.h"

#include "agl/agl_ViewFrustumCluster.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_LocalShadow.h"
#include "gsys/gsys_SunShadow.h"
#include "gsys/gsys_View.h"
#include "nn/util/util_Matrix.h"

using namespace arena;
using nn::util::MatrixRowMajor4x3f;

enum Tag : uint32_t { T_FRUSTUM = 1, T_INVERSE, T_VIEW, T_POOL, T_SETUP, T_BOX, T_CAMERA };
static bool g_logSetView;

// the linker sends the calls of these three here (--wrap)
extern "C" {
void __wrap__ZN4sead7Frustum3SetERKN2nn4util18MatrixRowMajor4x3fERNS_10ProjectionEi(sead::Frustum* p, const MatrixRowMajor4x3f& view, sead::Projection& projection, int) {
    next(T_FRUSTUM, {u(p), u(&view), u(&projection)});
}
bool __wrap__ZN2nn4util13MatrixInverseEPNS0_18MatrixRowMajor4x3fERKS1_(MatrixRowMajor4x3f* pOut, const MatrixRowMajor4x3f& value) {
    next(T_INVERSE, {u(pOut), u(&value)});
    return true;
}
void __real__ZN4gsys13SetCameraViewERNS_12RmViewRecordEjRKN2nn4util18MatrixRowMajor4x3fERN4sead10ProjectionES6_PKm(gsys::RmViewRecord&, unsigned, const MatrixRowMajor4x3f&, sead::Projection&, const MatrixRowMajor4x3f&, const u64*);
void __wrap__ZN4gsys13SetCameraViewERNS_12RmViewRecordEjRKN2nn4util18MatrixRowMajor4x3fERN4sead10ProjectionES6_PKm(
    gsys::RmViewRecord& view, unsigned index, const MatrixRowMajor4x3f& matrix, sead::Projection& projection, const MatrixRowMajor4x3f& cull, const u64* pUserData) {
    if (g_logSetView) {
        next(T_VIEW, {u(&view), index, u(&matrix), u(&projection), u(&cull), *pUserData});
        return;
    }
    __real__ZN4gsys13SetCameraViewERNS_12RmViewRecordEjRKN2nn4util18MatrixRowMajor4x3fERN4sead10ProjectionES6_PKm(view, index, matrix, projection, cull, pUserData);
}
}

namespace gsys {
void RmViewRecord::WriteViewPool(u32 index, const MatrixRowMajor4x3f& view, const nn::util::MatrixRowMajor4x4f& projection, const sead::Frustum& frustum, bool always, bool cut) {
    next(T_POOL, {u(this), index, u(&view), u(&projection), u(&frustum), always, cut});
}
void RmViewRecord::WriteSetup(s32 a, s32 b, s32 c, s32 d, const MatrixRowMajor4x3f& m, const nn::util::Float2& point) {
    const auto f = [&m](int i) { return std::bit_cast<uint32_t>(m.m[i / 4][i % 4]); };
    next(T_SETUP, {u(this), uint32_t(a), uint32_t(b), uint32_t(c), uint32_t(d), f(0), f(1), f(2), f(3), f(4), f(5), f(6), f(7), f(8), f(9), f(10), f(11), std::bit_cast<uint64_t>(point)});
}
void LocalShadowManager::CollectCasterBox(RmViewRecord& mainView) { next(T_BOX, {u(this), u(&mainView)}); }
void LocalShadowMap::UpdateCamera() { next(T_CAMERA, {u(this)}); }
u32 GetGraphicsDepthMode() { return 0; }
const sead::Camera& GetDefaultCamera() { std::abort(); }       // never called, like the next two
sead::Projection& GetDefaultProjection() { std::abort(); }
}  // namespace gsys
namespace agl {
void BeginViewFrustumClusterFrame(ViewFrustumCluster&, const sead::Frustum&) { std::abort(); }
}  // namespace agl

int main(int argc, char** argv) {
    g_exact = true;
    return run(argc, argv, [](const Case& k) {
        auto& manager = at<gsys::LocalShadowManager>(k.a[0]);
        g_logSetView = k.kind == 1;
        if (k.kind == 0) manager.UpdateLightViews(static_cast<s32>(k.a[3]), static_cast<s32>(k.a[4]));
        else manager.UpdateCasterView(at<gsys::RmViewRecord>(k.a[1]), k.a[2] == 0, at<nn::util::Float3>(k.a[3]));
    });
}
