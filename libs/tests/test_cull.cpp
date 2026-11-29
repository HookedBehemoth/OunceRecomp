#include <cstring>

#include "gsys/gsys_Cull.h"
#include "gsys/gsys_View.h"
#include "nn/util/util_Memory.h"
#include "test_harness.h"

namespace {

void TestSceneClocks() {
    gsys::SceneClocks sc{};
    gsys::InitSceneClocks(sc);
    for (const auto& c : sc.clocks) {
        NN_TEST_NEAR(c.period, 120.0f, 1e-6f);
        NN_TEST_NEAR(c.time, 0.0f, 1e-6f);
    }

    gsys::SetDefaultSceneClockPeriods(sc);
    NN_TEST_NEAR(sc.clocks[0].period, 600.0f, 1e-6f);
    NN_TEST_NEAR(sc.clocks[1].period, 3600.0f, 1e-6f);
    NN_TEST_NEAR(sc.clocks[2].period, 216000.0f, 1e-6f);
    NN_TEST_NEAR(sc.clocks[3].period, 120.0f, 1e-6f);

    // Gate bit 1 clear -> ignored
    NN_TEST_CHECK(!gsys::SetSceneClockScale(sc, 0u, 0u));
    // Gate bit 1 set, pause clear -> scale 1.0
    NN_TEST_CHECK(gsys::SetSceneClockScale(sc, 2u, 0u));
    NN_TEST_NEAR(sc.timeScale, 1.0f, 1e-6f);
    NN_TEST_CHECK((sc.flags & gsys::SceneClockFlag::kScaleSet) != 0);

    // Advance past clock 3 period (120) and verify wrap
    gsys::AdvanceSceneClocks(sc, 250.0f);
    NN_TEST_NEAR(sc.clocks[0].time, 250.0f, 1e-5f);
    NN_TEST_NEAR(sc.clocks[3].time, 10.0f, 1e-5f);  // 250 % 120
    NN_TEST_NEAR(sc.stepCopy1b30, 250.0f, 1e-5f);

    // Stop flag freezes step unless override bit 5 is set
    sc.flags |= gsys::SceneClockFlag::kStopStep;
    gsys::AdvanceSceneClocks(sc, 10.0f);
    NN_TEST_NEAR(sc.frameStep, 0.0f, 1e-6f);
    NN_TEST_NEAR(sc.clocks[3].time, 10.0f, 1e-5f);

    sc.flags3b18 |= (1u << gsys::SceneClockFlag::kStopStepOverrideBit);
    gsys::AdvanceSceneClocks(sc, 10.0f);
    NN_TEST_NEAR(sc.frameStep, 10.0f, 1e-5f);
    NN_TEST_NEAR(sc.clocks[3].time, 20.0f, 1e-5f);
}

void TestViewBlockCopiesAndDepthGrid() {
    gsys::ViewBlockMemberEntry entries[24] = {};
    entries[gsys::ViewBlockClockMember] = {1u, 0x40u, 4u, 0u};
    entries[gsys::ViewBlockFrameMember] = {1u, 0xb8u, 2u, 0u};
    entries[gsys::ViewBlockDepthGridMember] = {1u, 0x100u, 4u, 0u};
    gsys::ViewBlockLayout layout{entries};

    alignas(16) u8 mem0[0x3000] = {};
    alignas(16) u8 mem1[0x3000] = {};

    gsys::SceneView views[2] = {};
    views[0].block.pLayout = &layout;
    views[0].block.pCpuBase = mem0;
    views[0].block.pCurrentCpu = mem0;
    views[0].block.copySize = 0x2600u;
    views[0].block.copyState = 0x02u;

    views[1].block.pLayout = &layout;
    views[1].block.pCpuBase = mem1;
    views[1].block.pCurrentCpu = mem1;
    views[1].block.copySize = 0x2600u;
    views[1].block.copyState = 0x02u;

    gsys::SceneClocks sc{};
    sc.clocks[0] = {10.0f, 1.0f};
    sc.clocks[1] = {10.0f, 2.0f};
    sc.clocks[2] = {10.0f, 3.0f};
    sc.clocks[3] = {10.0f, 4.0f};
    gsys::WriteViewBlockClocks(views[0].block, sc, 77u);

    u64 frameWord = 0;
    nn::util::CopyMemory(&frameWord, mem0 + 0xb8u, sizeof(frameWord));
    NN_TEST_CHECK(frameWord == 77u);

    gsys::ViewArray arr{2, views};
    gsys::CopyViewPoolClockMember(arr, 1u);

    f32 copied[4] = {};
    nn::util::CopyMemory(copied, mem1 + 0x40u, sizeof(copied));
    NN_TEST_NEAR(copied[0], 0.1f, 1e-6f);
    NN_TEST_NEAR(copied[3], 0.4f, 1e-6f);

    // Depth grid fallback (null occluder) writes 1x1 header (1, 1, 1.0f, 1.0f) and zeros rest
    gsys::WriteViewCameraDepthGrid(views[0].block, nullptr, nullptr);
    u32 hdrI[2] = {};
    f32 hdrF[2] = {};
    nn::util::CopyMemory(hdrI, mem0 + 0x100u, sizeof(hdrI));
    nn::util::CopyMemory(hdrF, mem0 + 0x108u, sizeof(hdrF));
    NN_TEST_CHECK(hdrI[0] == 1u && hdrI[1] == 1u);
    NN_TEST_NEAR(hdrF[0], 1.0f, 1e-6f);
    NN_TEST_NEAR(hdrF[1], 1.0f, 1e-6f);

    // Depth grid copy from staged buffer
    gsys::DepthGridStaging staged{};
    staged.width = 4;
    staged.height = 2;
    staged.invWidth = 0.25f;
    staged.invHeight = 0.5f;
    staged.cells[0] = 42.0f;
    gsys::GridOccluder dummyOcc{};
    gsys::WriteViewCameraDepthGrid(views[0].block, &dummyOcc, &staged);
    gsys::DepthGridStaging readback{};
    nn::util::CopyMemory(&readback, mem0 + 0x100u, sizeof(readback));
    NN_TEST_CHECK(readback.width == 4 && readback.height == 2);
    NN_TEST_NEAR(readback.cells[0], 42.0f, 1e-6f);
}

void TestLodNibbleAndVisibleList() {
    gsys::InstanceViewRecord viewRecs[2] = {};
    viewRecs[1].queryBlock = 0x12345u;
    viewRecs[1].querySlotCount = 7u;

    gsys::CullInstance inst{};
    inst.unk10 = 0xaau;
    inst.unk80 = 0xbbu;
    inst.unk84 = 10u;
    inst.unk88 = (2u << 2) | 3u;  // slot = 2*10 + 3 = 23
    inst.unk90 = 0xccu;
    inst.flags = gsys::CullInstanceFlag::kEntryFrom90;
    inst.pViewRecords = viewRecs;

    gsys::StoreInstanceLodNibble(inst, 3u, 2u, 1u);
    NN_TEST_CHECK((inst.flags & gsys::CullInstanceFlag::kLodChanged) != 0);
    NN_TEST_CHECK(((inst.lodNibbles >> 24) & 0xfu) == 3u);

    // Storing same value does not re-set kLodChanged
    inst.flags &= ~gsys::CullInstanceFlag::kLodChanged;
    gsys::StoreInstanceLodNibble(inst, 3u, 2u, 1u);
    NN_TEST_CHECK((inst.flags & gsys::CullInstanceFlag::kLodChanged) == 0);

    gsys::VisibleEntry entries[4] = {};
    gsys::VisibleList list{0, entries};
    gsys::AddVisibleListEntry(list, inst, 1, 0x21u, 2u);
    NN_TEST_CHECK(list.count == 1);
    NN_TEST_CHECK(entries[0].slot == 23u);
    NN_TEST_CHECK(entries[0].unk08 == 0xccu);
    NN_TEST_CHECK(entries[0].queryBlock == 0x12345u);
    NN_TEST_CHECK(entries[0].querySlotCount == 7u);
}

void TestCascadeTestsAndCubeRecord() {
    // One cascade: unit cube [-10, 10]^3
    gsys::ShadowCascadePlanes c0{};
    c0.planeCount = 6;
    c0.planes[0][0] =  1.0f; c0.planes[0][3] = 10.0f;
    c0.planes[1][0] = -1.0f; c0.planes[1][3] = 10.0f;
    c0.planes[2][1] =  1.0f; c0.planes[2][3] = 10.0f;
    c0.planes[3][1] = -1.0f; c0.planes[3][3] = 10.0f;
    c0.planes[4][2] =  1.0f; c0.planes[4][3] = 10.0f;
    c0.planes[5][2] = -1.0f; c0.planes[5][3] = 10.0f;

    gsys::SunShadowCullSet shadowSet{1, 1u, &c0};
    const f32 skipLimits[1] = {0.2f};
    gsys::ShadowCullContext ctx{1u, &shadowSet, skipLimits};

    const f32 insideBox[6] = {-2.0f, -2.0f, -2.0f, 2.0f, 2.0f, 2.0f};
    const f32 outsideBox[6] = {15.0f, 0.0f, 0.0f, 20.0f, 2.0f, 2.0f};
    NN_TEST_CHECK(gsys::TestCascadeBox(ctx, 0.5f, 0u, insideBox, 0xffu) == 1u);
    NN_TEST_CHECK(gsys::TestCascadeBox(ctx, 0.1f, 0u, insideBox, 0xffu) == 0u);  // below skip limit
    NN_TEST_CHECK(gsys::TestCascadeBox(ctx, 0.5f, 0u, outsideBox, 0xffu) == 0u);

    const f32 insideSph[4] = {0.0f, 0.0f, 0.0f, 2.0f};
    const f32 outsideSph[4] = {15.0f, 0.0f, 0.0f, 2.0f};
    NN_TEST_CHECK(gsys::TestCascadeSphere(ctx, 0u, 0xffu, insideSph) == 1u);
    NN_TEST_CHECK(gsys::TestCascadeSphere(ctx, 0u, 0xffu, outsideSph) == 0u);

    // Cube record add routes to key list 1 when material nibble has bit 1 or 2 set
    gsys::CubeMaterialEntry materials[2] = {};
    materials[0].stateClass = 0x02u;
    gsys::CubeModelParams mparams{materials, 0u};
    gsys::CubeModelRef mref{&mparams};
    gsys::CubeShape shape{};
    shape.pModel = &mref;
    shape.materialIndex = 0;
    shape.keyMiddle = 0x55;
    shape.sortSubKey = 0x11;
    shape.sortGroup = 0x22;

    s32 counter = 0;
    gsys::CubeShadowRecord records[4] = {};
    gsys::CubeRecordBuffer recBuf{4, records};
    gsys::CubeShadowRecord* list0Arr[4] = {};
    gsys::CubeShadowRecord* list1Arr[4] = {};
    gsys::CubeKeyList list0{0, list0Arr};
    gsys::CubeKeyList list1{0, list1Arr};
    gsys::CubeFaceSet faceSet{};
    faceSet.pRecordCounter = &counter;
    faceSet.pRecordBuffer = &recBuf;
    faceSet.pKeyLists[0] = &list0;
    faceSet.pKeyLists[1] = &list1;

    const s32 sel = gsys::AddCubeRecord(faceSet, shape, 0x3fu, 2u);
    NN_TEST_CHECK(sel == 1);
    NN_TEST_CHECK(list1.count == 1);
    NN_TEST_CHECK(records[0].faceMask == 0x3fu);
}

void TestDepthGridAndViewSetup() {
    gsys::GridCell cells[4] = {
        {10.0f, 0u, 0u, 0u},
        {20.0f, 0u, 0u, 1u},  // flagged -> replaced with farZ
        {30.0f, 0u, 0u, 0u},
        {40.0f, 0u, 0u, 2u},  // flagged -> replaced with farZ
    };
    gsys::GridOccluder occ{};
    occ.flags = gsys::GridOccluderFlag::kGridValid;
    occ.current.farZ = 500.0f;
    occ.currentProj.nx = 2;
    occ.currentProj.ny = 2;
    occ.pCells = cells;
    gsys::DepthGridStaging staging{};
    gsys::StageDepthGrid(occ, staging);
    NN_TEST_CHECK(staging.width == 2 && staging.height == 2);
    NN_TEST_NEAR(staging.invWidth, 0.5f, 1e-6f);
    NN_TEST_NEAR(staging.cells[0], 10.0f, 1e-5f);
    NN_TEST_NEAR(staging.cells[1], 500.0f, 1e-5f);
    NN_TEST_NEAR(staging.cells[2], 30.0f, 1e-5f);
    NN_TEST_NEAR(staging.cells[3], 500.0f, 1e-5f);

    // Disabled occluder falls back to 1x1 grid with farZ
    occ.flags = gsys::GridOccluderFlag::kDisabled;
    gsys::StageDepthGrid(occ, staging);
    NN_TEST_CHECK(staging.width == 1 && staging.height == 1);
    NN_TEST_NEAR(staging.cells[0], 500.0f, 1e-5f);

    // End-to-end BuildGridOccluder with a 4x4 perspective depth grid
    sead::PerspectiveProjection persp(1.0f, 100.0f, 1.0f, 1.0f);
    nn::util::MatrixRowMajor4x3f identityView{};
    identityView.m[0][0] = 1.0f;
    identityView.m[1][1] = 1.0f;
    identityView.m[2][2] = 1.0f;
    sead::Frustum camFrustum{};
    camFrustum.Set(identityView, persp, 0);

    gsys::GridProjEntry prodCols[4] = {}, prodRows[4] = {};
    gsys::GridProjEntry curCols[4] = {}, curRows[4] = {};
    f32 gridAbs[16] = {};
    u8 gridNeg[16] = {};
    gsys::GridCell outCells[16] = {};
    gsys::GridPyramidCell pyr[16] = {};
    gsys::GridPyramidLevel lvls[4] = {};
    gsys::GridDepthSample samples[16] = {};
    for (auto& s : samples) s.depth = 0.5f;

    gsys::GridOccluder fullOcc{};
    fullOcc.flags = gsys::GridOccluderFlag::kRebuildLevels;
    fullOcc.producerProj.columnCount = 4;
    fullOcc.producerProj.pColumns = prodCols;
    fullOcc.producerProj.rowCount = 4;
    fullOcc.producerProj.pRows = prodRows;
    fullOcc.currentProj.columnCount = 4;
    fullOcc.currentProj.pColumns = curCols;
    fullOcc.currentProj.rowCount = 4;
    fullOcc.currentProj.pRows = curRows;
    fullOcc.currentProj.nx = 4;
    fullOcc.currentProj.ny = 4;
    fullOcc.pGridAbs = gridAbs;
    fullOcc.pGridNegative = gridNeg;
    fullOcc.pCells = outCells;
    fullOcc.pyramidCount = 16;
    fullOcc.pPyramid = pyr;
    fullOcc.levelCapacity = 4;
    fullOcc.pLevels = lvls;
    fullOcc.maxLevels = 4;
    fullOcc.sub = 1;
    fullOcc.thickness = 1.0f;

    gsys::GridDepthBuffer dbx{};
    dbx.state = gsys::GridStateValid;
    dbx.pGrid = samples;
    dbx.nearZ = 1.0f;
    dbx.farZ = 100.0f;
    dbx.aspect = 1.0f;
    dbx.fovy = 1.0f;
    dbx.view = identityView;
    dbx.projection = persp.GetProjectionMatrix(0);
    dbx.pCamera = &camFrustum;
    dbx.gridWidth = 4;
    dbx.gridHeight = 4;

    gsys::BuildGridOccluder(dbx, fullOcc);
    NN_TEST_CHECK((fullOcc.flags & gsys::GridOccluderFlag::kGridValid) != 0u);
    NN_TEST_CHECK((fullOcc.flags & gsys::GridOccluderFlag::kRebuildLevels) == 0u);
    NN_TEST_CHECK(fullOcc.levelCount >= 1u);
    NN_TEST_CHECK(fullOcc.minDepth > 0.0f && fullOcc.maxDepth <= 100.0f);

    // Cull view setup
    gsys::CullViewSlot slots[2] = {};
    gsys::CullViewList list{0u, 2u, slots};
    gsys::ViewSetupSettings settings{1u, 1u, 1u, 0u};
    gsys::ViewSetupScene scene{};
    scene.pSettings = &settings;
    scene.sceneStateFlags = 1u;
    scene.staticShadowBits = 1u;
    scene.activeViewMask = 1u << 1;
    scene.primaryViewMask = 1u << 1;

    gsys::ViewSetupViewData vd{};
    vd.viewIndex = 1u;
    vd.cameraRecords = 0x10000u;
    gsys::ViewSetupRecords vr{};
    vr.occluder = 0x20000u;

    gsys::CullViewSlot& v = gsys::SetupCullView(list, scene, vd, vr);
    NN_TEST_CHECK(v.viewIndex == 1u);
    NN_TEST_CHECK(v.cullBits == (0x10u | 0x2fu));
    NN_TEST_CHECK((v.flags & 1u) == 1u);
    NN_TEST_CHECK(v.frustums[0] == 0x10060u);
    NN_TEST_CHECK(v.passFrustums[1] == 0x10000u + 0x480u + 0x2f0u);
    NN_TEST_CHECK(v.passes[0].sortKeyMask == 0xffffffffull);
}

void TestInstanceLodSelection() {
    gsys::LodRuleConfig cfg{};
    gsys::LodTable table{};
    table.distance = 10.0f;
    table.stepScale = 0.05f;
    table.cascadeCut = 2u;

    // 1. Forced LOD via pLodSource
    u8 forcedVal = 2u;
    gsys::InstanceViewRecord rec{};
    rec.visibilityMask = gsys::CullViewMask::kView | gsys::CullViewMask::kCascades;
    rec.pLodSource = &forcedVal;
    gsys::LodQuery q{};
    q.pLodTable = &table;
    q.lodCount = 4;
    gsys::ChooseInstanceLod(rec, q, cfg);
    NN_TEST_CHECK(rec.lod == 2u);
    NN_TEST_CHECK((rec.visibilityMask & gsys::CullViewMask::kCascades) == 0u);  // cut at LOD >= 2

    // 2. Scene screen-size rule
    gsys::SceneLodSettings scene{};
    scene.renderFlags = gsys::SceneLodFlag::kScreenSizeRule;
    scene.screenHeight = 1080.0f;
    scene.screenScale = 1.0f;
    gsys::ModelLodParams modelLod{};
    modelLod.maxDeviation[0] = 0.01f;
    modelLod.maxDeviation[1] = 0.05f;
    modelLod.maxDeviation[2] = 0.2f;

    rec = {};
    rec.visibilityMask = gsys::CullViewMask::kView | gsys::CullViewMask::kCascade0;
    rec.screenSize = 0.1f;  // s = 108; diam = 4 -> 4/0.01 = 400 >= 108, 4/0.05 = 80 < 108 -> LOD 1
    q.pOwner = &scene;
    q.pModelLod = &modelLod;
    q.sphere[3] = 2.0f;
    gsys::ChooseInstanceLod(rec, q, cfg);
    NN_TEST_CHECK(rec.lod == 1u);
    NN_TEST_CHECK((rec.visibilityMask & gsys::CullViewMask::kCascade0) != 0u);

    // 3. Distance rule with 6 LODs spread
    scene.renderFlags = 0u;
    scene.distanceLimit = 0.0f;
    agl::utl::ParameterNode paramNode{};
    paramNode.maxLevelDistScale = 1.0f;
    paramNode.ownMaxLevelDistScale = agl::utl::kOwnParameterValue;
    scene.pModelLodParam = &paramNode;

    rec = {};
    rec.visibilityMask = gsys::CullViewMask::kView;
    rec.viewDepth = -80.0f;  // far away -> high LOD
    q.lodCount = 6;
    gsys::ChooseInstanceLod(rec, q, cfg);
    NN_TEST_CHECK(rec.lod >= 1u && rec.lod <= 5u);
}

void TestCullInstancesView() {
    sead::Frustum cam{};
    cam.view.m[0][0] = 1.0f;
    cam.view.m[1][1] = 1.0f;
    cam.view.m[2][2] = 1.0f;
    cam.nearZ = 0.5f;
    cam.invTanHalfFovy = 1.0f;
    cam.sidePlanes[0] = {1.0f, 0.0f, 1.0f, 0.0f};
    cam.sidePlanes[1] = {-1.0f, 0.0f, 1.0f, 0.0f};
    cam.sidePlanes[2] = {0.0f, 1.0f, 1.0f, 0.0f};
    cam.sidePlanes[3] = {0.0f, -1.0f, 1.0f, 0.0f};
    const sead::Frustum* pCams[1] = {&cam};

    gsys::CullView view{};
    view.viewIndex = 0;
    view.ppCameras = pCams;

    gsys::ModelCullParams mp{};
    gsys::InstanceViewRecord rec0{}, rec1{};
    rec0.pLodSource = &rec0.lod;
    rec1.pLodSource = &rec1.lod;

    const f32 sphereIn[4] = {0.0f, 0.0f, -10.0f, 1.0f};
    const f32 sphereBehind[4] = {0.0f, 0.0f, 5.0f, 1.0f};

    gsys::CullInstance inst0{}, inst1{};
    inst0.flags = gsys::CullInstanceFlag::kHasRecords | gsys::CullInstanceFlag::kDraw;
    inst0.viewMask = 1u;
    inst0.pWorldSphere = sphereIn;
    inst0.pViewRecords = &rec0;

    inst1.flags = gsys::CullInstanceFlag::kHasRecords | gsys::CullInstanceFlag::kDraw;
    inst1.viewMask = 1u;
    inst1.pWorldSphere = sphereBehind;
    inst1.pViewRecords = &rec1;

    gsys::CullInstance* insts[2] = {&inst0, &inst1};
    gsys::VisibleList vl{};
    gsys::VisibleEntry entries[2] = {};
    gsys::InstanceSet set{insts, 2, 1, &vl};

    gsys::InstanceCullModel model{};
    model.lodCount = 3;
    model.pParams = &mp;
    model.pInstanceSet = &set;

    gsys::InstanceCullContext ctx{};
    ctx.pView = &view;
    ctx.pModelParams = &mp;
    ctx.fullMask = 1u;
    ctx.pArenaCursor = entries;

    gsys::LodRuleConfig cfg{};
    const bool any = gsys::CullInstancesView(model, ctx, gsys::CullFlag::kLodCount, 0u, cfg);
    NN_TEST_CHECK(any);
    NN_TEST_CHECK(vl.count == 1);
    NN_TEST_CHECK((rec0.visibilityMask & 1u) != 0u);
    NN_TEST_CHECK((rec1.visibilityMask & 1u) == 0u);
}

}  // namespace

int main() {
    TestSceneClocks();
    TestViewBlockCopiesAndDepthGrid();
    TestLodNibbleAndVisibleList();
    TestCascadeTestsAndCubeRecord();
    TestDepthGridAndViewSetup();
    TestInstanceLodSelection();
    TestCullInstancesView();
    return nn::test::g_Failures == 0 ? 0 : 1;
}
