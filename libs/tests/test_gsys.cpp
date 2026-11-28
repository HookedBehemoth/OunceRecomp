#include "gsys/gsys_DrawList.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_ModelUnit.h"
#include "gsys/gsys_VfxCallback.h"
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

}  // namespace

int main() {
    TestRunListAndParamSize();
    return nn::test::g_Failures == 0 ? 0 : 1;
}
