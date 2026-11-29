#include <cstring>

#include "tera/tera_GridMesh.h"
#include "tera/tera_Height.h"
#include "tera/tera_Node.h"
#include "tera/tera_NormalMap.h"
#include "test_harness.h"

namespace {

void TestFileTypeAndLayout() {
    NN_TEST_CHECK(tera::FileTypeKind(0x00000000u) == 0u);
    NN_TEST_CHECK(tera::FileTypeKind(0x00002000u) == 1u);
    NN_TEST_CHECK(sizeof(tera::NodeResourceSlots) >= 0x18);
}

void TestGridMeshAndRenderType() {
    u32 bit = 0;
    const tera::RenderType rt = tera::RenderTypeOption("TeraTerrain", "NormalNear", &bit);
    NN_TEST_CHECK(rt == tera::RenderType::kNormal && bit == 1u);
    NN_TEST_CHECK(std::strcmp(tera::RenderTypeValue(rt), "tera_render_normal") == 0);
    NN_TEST_CHECK(tera::RenderTypeOption("OtherModel", "NormalNear", &bit) == tera::RenderType::kNone);

    tera::GridMeshObj mesh{};
    u32 vcount = 0;
    u32 icount = 0;
    tera::GridMeshInit(&mesh, 0u, 0u, 0u, 9u, &vcount, &icount);  // 17x17 grid
    NN_TEST_CHECK(vcount == 17u * 17u);
    NN_TEST_CHECK(icount == tera::GridIndexCount(16u, 16u, mesh.flags));
    u8 verts[17u * 17u * 8u] = {};
    u16 inds[2048] = {};
    NN_TEST_CHECK(icount <= 2048u);
    tera::GridMeshFill(&mesh, verts, inds);
    NN_TEST_CHECK((mesh.flags & 0x80000000u) != 0u);
}

void TestNormalMapBlocksAndPass() {
    const tera::NormalMapBlocks b = tera::CalcNormalMapBlocks(8.0f, 256u, 260u);
    NN_TEST_NEAR(b.block[0][0], 1.0f, 1e-6f);
    NN_TEST_NEAR(b.block[1][0], 256.0f / 260.0f, 1e-5f);
    NN_TEST_NEAR(b.block[1][2], (1.0f - 256.0f / 260.0f) * 0.5f, 1e-5f);
    NN_TEST_NEAR(b.block[4][1], 260.0f, 1e-5f);
    NN_TEST_NEAR(b.block[4][2], 1.0f / (8.0f * 260.0f), 1e-7f);
    NN_TEST_NEAR(b.block[5][3], 1.0f, 1e-6f);

    NN_TEST_CHECK(tera::GetNormalMapBlockSlotOffset(6u, 4u) == 0x40u);
    NN_TEST_CHECK(tera::GetNormalMapBlockSlotOffset(2u, 4u) == 0u);

    // Temporary target pass (formatFlag == 1) with 4 mips and device bit 1 set
    s32 slotWords[6 * 4] = {};
    for (s32 i = 0; i < 6; ++i) slotWords[i * 4] = i * 16;
    slotWords[2 * 4] = -1;  // skip block 2

    tera::NormalMapPassInput in{};
    in.scale = 8.0f;
    in.outputWidth = 256u;
    in.outputLevels = 4u;
    in.formatFlag = 1u;
    in.inputWidth = 260u;
    in.blockCount = 6u;
    in.pSlotWords = slotWords;
    in.deviceFlags = 2u;

    const tera::NormalMapPassPlan plan = tera::BuildNormalMapPassPlan(in);

    NN_TEST_CHECK(plan.useTempTarget);
    NN_TEST_CHECK(plan.tempTargetDesc.width == 256u && plan.tempTargetDesc.height == 256u);
    NN_TEST_CHECK(plan.updateCount == 5u);  // 6 minus skipped block 2
    NN_TEST_CHECK(plan.updates[0].blockIndex == 3u);
    NN_TEST_CHECK(plan.updates[1].blockIndex == 4u);
    NN_TEST_CHECK(plan.buildMips);
    NN_TEST_CHECK(plan.mipBarrierBits == 0x19bu);
    NN_TEST_CHECK(plan.copyAndFreeTempTarget);

    // Mip level generation: 2D array (type 4) keeps depth constant across mips
    tera::MipLevelDesc mips[8] = {};
    const u32 n = tera::CalcMipLevels(64u, 32u, 6u, 4u, 4u, mips);
    NN_TEST_CHECK(n == 3u);
    NN_TEST_CHECK(mips[0].level == 1u && mips[0].width == 32u && mips[0].height == 16u && mips[0].layers == 6u);
    NN_TEST_CHECK(mips[2].level == 3u && mips[2].width == 8u && mips[2].height == 4u && mips[2].layers == 6u);
    NN_TEST_NEAR(mips[2].srcLod, 2.0f, 1e-6f);
}

void TestOccluderProjectPointsAndViewMask() {
    gsys::GridOccluder occ{};
    occ.currentProj.nearZ = 0.5f;
    occ.currentProj.nxMinus1 = 63;
    occ.currentProj.nyMinus1 = 31;
    occ.currentProj.scaleX = 32.0f;
    occ.currentProj.scaleY = 16.0f;
    occ.currentProj.offsetX = 32.0f;
    occ.currentProj.offsetY = 16.0f;

    const nn::util::Float3 pts[2] = {{-1.0f, -1.0f, -2.0f}, {1.0f, 1.0f, -2.0f}};
    gsys::OccluderRect rect{};
    gsys::CalcOccluderRectPoints(occ, rect, pts, 2);
    NN_TEST_CHECK(rect.x0 == 16 && rect.x1 == 48);
    NN_TEST_CHECK(rect.y0 == 7 && rect.y1 == 23);

    u64 mask[4] = {~0ull, ~0ull, ~0ull, ~0ull};
    tera::DeformableList dl{};
    dl.head.prev = dl.head.next = &dl.head;
    tera::MaskCamera cam{};
    tera::ViewMaskArgs args{};
    args.deformables = &dl;
    args.camera = &cam;
    args.mask_records = 32u;
    tera::ViewMaskBuild(mask, args);
    NN_TEST_CHECK(mask[0] == 3ull);
}

}  // namespace

int main() {
    TestFileTypeAndLayout();
    TestGridMeshAndRenderType();
    TestNormalMapBlocksAndPass();
    TestOccluderProjectPointsAndViewMask();
    return nn::test::g_Failures == 0 ? 0 : 1;
}
