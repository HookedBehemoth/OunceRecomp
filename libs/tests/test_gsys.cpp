#include "gsys/gsys_DrawList.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_ModelUnit.h"
#include "gsys/gsys_VfxCallback.h"
#include "gsys/gsys_View.h"
#include "test_harness.h"

namespace {

void TestRunListAndParamSize() {
    NN_TEST_CHECK(gsys::TrianglesFromIndices(9) == 3);
    NN_TEST_CHECK(gsys::GetParamTypeSize(0x0cu) == 4u);
    NN_TEST_CHECK(gsys::GetParamTypeSize(0x0fu) == 16u);

    const gsys::SubmeshRun a[2] = {{0, 4, 0}, {0, 0, 0}};
    const gsys::SubmeshRun b[2] = {{2, 4, 0}, {0, 0, 0}};
    gsys::SubmeshRun out[4] = {};
    const s32 n = gsys::IntersectSubmeshRunLists(out, a, b);
    NN_TEST_CHECK(n == 1);
    NN_TEST_CHECK(out[0].first == 2 && out[0].count == 2);
}

void TestSmoothViewFocus() {
    gsys::FocusView views[2]{};
    views[0].direct = 10.0f;
    views[0].target = 20.0f;
    views[0].smoothed = 4.0f;
    gsys::FocusSet set{};
    set.viewCount = 2;
    set.pViews = views;
    set.smoothing = 0.5f;
    set.mode = static_cast<u8>(gsys::FocusMode::kSmoothed);

    // Identity camera translated to eye = (1, 2, 3), forward -Z = (0, 0, -1)
    nn::util::MatrixRowMajor4x3f camView{};
    camView.m[0][0] = 1.0f;
    camView.m[1][1] = 1.0f;
    camView.m[2][2] = 1.0f;
    camView.m[0][3] = -1.0f;
    camView.m[1][3] = -2.0f;
    camView.m[2][3] = -3.0f;

    gsys::SmoothViewFocus(set, 0, camView, 1.0f);
    // w = 1 - (1 - 0.5)^1 = 0.5 -> smoothed = 4 + (20 - 4) * 0.5 = 12
    NN_TEST_NEAR(views[0].smoothed, 12.0f, 1e-5f);
    NN_TEST_NEAR(views[0].focus, 12.0f, 1e-5f);
    // inv has eye = (1, 2, 3), z-axis = (0, 0, 1) -> focusPoint = (1, 2, 3 - 12) = (1, 2, -9)
    NN_TEST_NEAR(views[0].focusPoint.x, 1.0f, 1e-5f);
    NN_TEST_NEAR(views[0].focusPoint.y, 2.0f, 1e-5f);
    NN_TEST_NEAR(views[0].focusPoint.z, -9.0f, 1e-5f);
    NN_TEST_NEAR(views[0].directPoint.z, -7.0f, 1e-5f);
}

}  // namespace

int main() {
    TestRunListAndParamSize();
    TestSmoothViewFocus();
    return nn::test::g_Failures == 0 ? 0 : 1;
}
