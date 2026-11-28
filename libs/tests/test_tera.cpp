#include "tera/tera_GridMesh.h"
#include "tera/tera_Height.h"
#include "tera/tera_Node.h"
#include "test_harness.h"

namespace {

void TestFileTypeAndLayout() {
    NN_TEST_CHECK(tera::FileTypeKind(0x00000000u) == 0u);
    NN_TEST_CHECK(tera::FileTypeKind(0x00002000u) == 1u);
    NN_TEST_CHECK(sizeof(tera::NodeResourceSlots) >= 0x18);
}

}  // namespace

int main() {
    TestFileTypeAndLayout();
    return nn::test::g_Failures == 0 ? 0 : 1;
}
