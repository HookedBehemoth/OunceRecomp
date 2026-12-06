#include "sead/sead_BoundBox.h"
#include "sead/sead_Frustum.h"
#include "sead/sead_Projection.h"
#include "test_harness.h"

namespace {

void TestProjection() {
    sead::PerspectiveProjection persp(0.1f, 100.0f, 1.0f, 16.0f / 9.0f);
    const auto& mtx = persp.GetProjectionMatrix(sead::DepthMode::kMinusOneToOne);
    NN_TEST_CHECK(mtx.m[0][0] > 0.0f);
    NN_TEST_CHECK(mtx.m[1][1] > 0.0f);
}

void TestFrustumAabb() {
    sead::CameraVolume vol{};
    vol.min = {-1.0f, -1.0f, -1.0f, 0.0f};
    vol.max = { 1.0f,  1.0f,  1.0f, 0.0f};
    vol.planes[0] = {{ 1.0f,  0.0f,  0.0f, 0.0f}, -1.0f, {}};
    vol.planes[1] = {{-1.0f,  0.0f,  0.0f, 0.0f}, -1.0f, {}};
    vol.planes[2] = {{ 0.0f,  1.0f,  0.0f, 0.0f}, -1.0f, {}};
    vol.planes[3] = {{ 0.0f, -1.0f,  0.0f, 0.0f}, -1.0f, {}};
    vol.planes[4] = {{ 0.0f,  0.0f,  1.0f, 0.0f}, -1.0f, {}};
    vol.planes[5] = {{ 0.0f,  0.0f, -1.0f, 0.0f}, -1.0f, {}};
    vol.planeCount = 6;
    vol.testBox = 1;

    sead::CullBox inside = {{-0.5f, -0.5f, -0.5f, 0.0f}, {0.5f, 0.5f, 0.5f, 0.0f}};
    sead::CullBox outside = {{4.5f, -0.5f, -0.5f, 0.0f}, {5.5f, 0.5f, 0.5f, 0.0f}};
    NN_TEST_CHECK(vol.TestAabb(inside));
    NN_TEST_CHECK(!vol.TestAabb(outside));
}

}  // namespace

int main() {
    TestProjection();
    TestFrustumAabb();
    return nn::test::g_Failures == 0 ? 0 : 1;
}
