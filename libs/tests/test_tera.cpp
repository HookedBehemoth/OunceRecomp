#include <cstring>

#include "tera/tera_GridMesh.h"
#include "tera/tera_GroundDraw.h"
#include "tera/tera_GroundSelect.h"
#include "tera/tera_Height.h"
#include "tera/tera_Node.h"
#include "tera/tera_NormalMap.h"
#include "test_harness.h"
#include <cstdlib>
#include "gsys/gsys_Occluder.h"

// The occluder's projection modes 1 / 2 (declared, not ported): the tests' occluders project in perspective
namespace gsys {
void CalcOccluderRectMode1(const GridProjSetup&, OccluderRect&, const f32[3]) { std::abort(); }
void CalcOccluderRectMode2(const GridProjSetup&, OccluderRect&, const f32[3], const f32[3]) { std::abort(); }
}  // namespace gsys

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

    tera::GridMesh mesh{};
    u32 vcount = 0;
    u32 icount = 0;
    tera::GridMeshInit(&mesh, 0u, nullptr, 9u, &vcount, &icount);  // 17x17 grid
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
    const u32 n = tera::CalcMipLevels(64u, 32u, 6u, 4u, nvn::TextureTarget::Target2dArray, mips);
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
    dl.init(0);
    tera::MaskCamera cam{};
    tera::ViewMaskArgs args{};
    args.deformables = &dl;
    args.camera = &cam;
    args.mask_records = 32u;
    tera::ViewMaskBuild(mask, args);
    NN_TEST_CHECK(mask[0] == 3ull);
}

void TestGroundSelectAndDraw() {
    // ShapeParse & ShapeGate
    tera::ShapeInfo info{};
    NN_TEST_CHECK(tera::ShapeParse("\x00\x0aNormalNear", 0, &info));
    NN_TEST_CHECK(info.kind == tera::ShapeKind::kNormalNear && info.class_mask == 1u && info.blend_kind);
    NN_TEST_CHECK(tera::ShapeGate(info, 0, static_cast<u8>(tera::TerrainSceneFlag::kPlain), false));
    NN_TEST_CHECK(!tera::ShapeGate(info, 0, 0, false));

    NN_TEST_CHECK(tera::ShapeParse("\x00\x14NormalNearDeformable", 0, &info));
    NN_TEST_CHECK(!tera::ShapeGate(info, 0, static_cast<u8>(tera::TerrainSceneFlag::kPlain), false));
    NN_TEST_CHECK(tera::ShapeGate(info, 0, 0, false));

    NN_TEST_CHECK(!tera::ShapeParse("\x00\x05ZOnly", 0, &info));
    NN_TEST_CHECK(tera::ShapeParse("\x00\x05ZOnly", static_cast<u8>(tera::TerrainPass::kDepth), &info));
    NN_TEST_CHECK(info.kind == tera::ShapeKind::kZOnly);

    NN_TEST_CHECK(tera::ShapeParse("\x00\x0b" "DegeneracyX", 0, &info));
    NN_TEST_CHECK(info.kind == tera::ShapeKind::kSeamX);
    NN_TEST_CHECK(tera::ShapeParse("\x00\x0b" "DegeneracyY", 0, &info));
    NN_TEST_CHECK(info.kind == tera::ShapeKind::kSeamZ);

    // the placements' binary16 round trip
    NN_TEST_NEAR(static_cast<f32>(tera::Float16(0.5f)), 0.5f, 1e-6f);
    NN_TEST_NEAR(static_cast<f32>(tera::Float16(0.25f)), 0.25f, 1e-6f);

    // SeamListSort descending by (record, neighbour)
    tera::Record r0{}, r1{};
    tera::Seam s0{}, s1{}, s2{};
    s0.record = &r0;
    s0.neighbour = &r0;
    s1.record = &r1;
    s1.neighbour = &r0;
    s2.record = &r0;
    s2.neighbour = &r1;
    tera::Seam* items[3] = {&s0, &s1, &s2};
    tera::SeamListSort(3, items);
    NN_TEST_CHECK(items[0]->record >= items[1]->record);
    NN_TEST_CHECK(items[1]->record >= items[2]->record);

    // Minimal GroundSelect + BuildGroundDraws on a single resident root node
    tera::Descriptor desc{0, 0, 64, 2, 0, 0};
    tera::Descriptor* descPtr = &desc;
    tera::Resource rootRes{};
    rootRes.flags = static_cast<u32>(tera::ResourceFlag::kReady);
    rootRes.height_lo = 0;
    rootRes.height_hi = 16384;
    tera::Resource* rootResPtr = &rootRes;

    tera::Node root{};
    root.bits = static_cast<u8>(tera::NodeBits::kHasData);
    root.id = 0;
    root.resource_mask = 1u;
    root.resources = &rootResPtr;

    u64 bitset[4] = {1ull, 1ull, 0ull, 0ull};
    tera::Residency resid{};
    resid.bitsets[0] = resid.bitsets[1] = bitset;

    tera::Scene scene{};
    scene.flags = static_cast<u32>(tera::SceneFlag::kClassify);
    scene.max_level = 0;
    scene.root = &root;
    scene.root_size = 64.0f;
    scene.world_scale = 1.0f;
    scene.descriptors.setBuffer(1, &descPtr);

    tera::ViewParams view{};
    view.cull_distance = 1000.0f;
    view.class_ranges[0] = {0.0f, 100.0f};
    view.class_ranges[1] = {100.0f, 300.0f};
    view.class_ranges[2] = {300.0f, 1000.0f};
    view.height_lo = 0.0f;
    view.height_hi = 10.0f;
    view.min_level_cap = 0;
    view.max_level_cap = 0;

    tera::ViewContext ctx{};
    ctx.view = &view;
    ctx.eye[0] = 0.0f;
    ctx.eye[1] = 5.0f;
    ctx.eye[2] = 0.0f;
    ctx.resolution = 64;

    tera::GroundStage stage{};
    stage.flags = static_cast<u8>(tera::StageFlag::kActive) | static_cast<u8>(tera::StageFlag::kHeapWork);
    stage.lod_ranges.leaf_size = 128.0f;
    stage.lod_ranges.levels[0] = {10.0f, 100.0f};
    stage.residency = &resid;
    stage.descriptor_id = 0;

    tera::Record poolRecs[4]{};
    tera::Record* recPtrs[4]{};
    stage.record_pool.setBuffer(4, poolRecs);
    stage.records.setBuffer(4, recPtrs);

    tera::Seam poolSeams[4]{};
    tera::Seam* szPtrs[4]{};
    tera::Seam* sxPtrs[4]{};
    stage.seam_pool.setBuffer(4, poolSeams);
    stage.seams_z.setBuffer(4, szPtrs);
    stage.seams_x.setBuffer(4, sxPtrs);

    u8 recBlocks[0x400]{};
    u8 seamBlocks[0x400]{};
    stage.buffers[0].SetSize(0x100);
    stage.buffers[0].SetMemoryPoolOffset(reinterpret_cast<u64>(recBlocks));
    stage.buffers[1].SetSize(0x100);
    stage.buffers[1].SetMemoryPoolOffset(reinterpret_cast<u64>(seamBlocks));

    tera::TextureEntry entries[4]{};
    tera::SeamPair pairs[4]{};
    stage.entries.setBuffer(4, entries);
    stage.pairs.setBuffer(4, pairs);

    tera::Descriptor::SetDefault(&desc);
    const u8 active = tera::GroundSelect(&stage, &scene, &ctx, 0, 0);
    tera::Descriptor::SetDefault(nullptr);

    NN_TEST_CHECK(active == 1u);
    NN_TEST_CHECK(stage.records.size() == 1);
    NN_TEST_CHECK(stage.records[0]->texture.node == &root);

    tera::IndexBuffer ib{};
    ib.index_size = 2;
    tera::GridMesh meshes[6]{};
    tera::GridMesh* meshPtrs[6]{};
    for (int k = 0; k < 6; k++) {
        meshes[k].indices = &ib;
        meshes[k].index_count = 100;
        meshPtrs[k] = &meshes[k];
    }

    NN_TEST_CHECK(tera::ShapeParse("\x00\x0aNormalNear", 0, &info));
    u64 mask[4] = {1ull, 0ull, 0ull, 0ull};
    tera::PatchDraw outDraws[4]{};
    const tera::GroundDrawsResult res =
        tera::BuildGroundDraws(&stage, info, 0, mask, 16u, meshPtrs, outDraws, 4u);
    NN_TEST_CHECK(res.blend);
    NN_TEST_CHECK(res.draw_count == 1u);
    NN_TEST_CHECK(res.vertex_total == 98);
    NN_TEST_CHECK(outDraws[0].kind == tera::PatchKind::kRecord);
    NN_TEST_CHECK(outDraws[0].record == stage.records[0]);
}

}  // namespace

int main() {
    TestFileTypeAndLayout();
    TestGridMeshAndRenderType();
    TestNormalMapBlocksAndPass();
    TestOccluderProjectPointsAndViewMask();
    TestGroundSelectAndDraw();
    return nn::test::g_Failures == 0 ? 0 : 1;
}
