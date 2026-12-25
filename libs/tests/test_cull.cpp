#include <cstring>

#include "gsys/gsys_Cull.h"
#include "agl/agl_DrawContext.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_View.h"
#include "nn/util/util_Memory.h"
#include "test_harness.h"
#include <cstdlib>
#include "gsys/gsys_Occluder.h"
#include "agl/agl_OcclusionDepth.h"
#include "agl/agl_DynamicTextureAllocator.h"
#include "engine/engine_Calls.h"
#include "settings/ModelLodParam.h"

// (the game's virtual functions the cull calls on its objects, as libs' objects here answer them: the scene's LOD rule,
// a model's own shape items, a handler that listens)
s32 gsys::SceneLodSettings::SelectLod(InstanceViewRecord& rec, const LodQuery& query) const { return CalcLod(rec, query); }
u32 gsys::ModelUnit::GetShapeItemCount() const { return GetShapeItemCountOwn(); }
gsys::ShapeListItem* gsys::ModelUnit::GetShapeItem(s32 k) const { return GetShapeItemOwn(k); }
bool gsys::ModelEventHandler::HasListeners() const { return DelegateListens(); }
// (no parameter object here has a parent)
const void* agl::utl::CastParameterObject(const void*, const ParameterTypeId&) { return nullptr; }
u32 gsys::ShapeItemOfGame::GetPassWord(s32 k) const { return GetPassWordOwn(k); }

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
    agl::UniformBlockMember entries[24] = {};
    entries[gsys::ViewBlockClockMember] = {1u, 0x40u, 4u, 0u};
    entries[gsys::ViewBlockFrameMember] = {1u, 0xb8u, 2u, 0u};
    entries[gsys::ViewBlockDepthGridMember] = {1u, 0x100u, 4u, 0u};
    agl::UniformBlockLayout layout{entries};

    alignas(16) u8 mem0[0x3000] = {};
    alignas(16) u8 mem1[0x3000] = {};

    agl::detail::MemoryPool pools[2];
    pools[0].InitializeMapped(mem0, 0);
    pools[1].InitializeMapped(mem1, 0);
    agl::GPUMemBlockBase memBlocks[2];
    gsys::RenderViewCamera views[2];
    for (s32 i = 0; i < 2; ++i) {
        memBlocks[i].SetUpMapped(pools[i].GetCpuAddress(), 0x3000, &pools[i]);
        views[i].viewBlock.SetLayout(&layout);
        views[i].viewBlock.SetMemBlock(&memBlocks[i]);
        views[i].viewBlock.SetCpuAddress(pools[i].GetCpuAddress());
        views[i].viewBlock.SetSize(0x2600);
        views[i].viewBlock.SetElementCount(1);
        views[i].viewBlock.SetCopies(2);
    }

    gsys::SceneClocks sc{};
    sc.clocks[0] = {10.0f, 1.0f};
    sc.clocks[1] = {10.0f, 2.0f};
    sc.clocks[2] = {10.0f, 3.0f};
    sc.clocks[3] = {10.0f, 4.0f};
    gsys::WriteViewBlockClocks(views[0].viewBlock, sc, 77u);

    u64 frameWord = 0;
    nn::util::CopyMemory(&frameWord, mem0 + 0xb8u, sizeof(frameWord));
    NN_TEST_CHECK(frameWord == 77u);

    gsys::UpdateViewPoolClocks(views, 2, 1);

    f32 copied[4] = {};
    nn::util::CopyMemory(copied, mem1 + 0x40u, sizeof(copied));
    NN_TEST_NEAR(copied[0], 0.1f, 1e-6f);
    NN_TEST_NEAR(copied[3], 0.4f, 1e-6f);

    // Depth grid fallback (null occluder) writes 1x1 header (1, 1, 1.0f, 1.0f) and zeros rest
    gsys::WriteViewCameraDepthGrid(views[0].viewBlock, nullptr, nullptr);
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
    gsys::WriteViewCameraDepthGrid(views[0].viewBlock, &dummyOcc, &staged);
    gsys::DepthGridStaging readback{};
    nn::util::CopyMemory(&readback, mem0 + 0x100u, sizeof(readback));
    NN_TEST_CHECK(readback.width == 4 && readback.height == 2);
    NN_TEST_NEAR(readback.cells[0], 42.0f, 1e-6f);
}

void TestLodNibbleAndVisibleList() {
    gsys::QueryBlock block{};
    gsys::InstanceViewRecord viewRecs[2] = {};
    viewRecs[1].pQueryBlock = &block;
    viewRecs[1].querySlotCount = 7u;

    gsys::ModelInstance inst{};
    inst.classBits = static_cast<gsys::InstanceClassBit>(0xbbu);
    inst.index = 10u;
    inst.ring = (2u << 2) | 3u;  // slot = 2*10 + 3 = 23
    gsys::InstanceConditionalBlock cond{};
    inst.pConditionalBlock = &cond;
    inst.flags = gsys::ModelInstanceFlag::kEntryFrom90;
    inst.pViewRecords = viewRecs;

    // view 2 at odd frame parity: bits 24..27
    gsys::StoreModelInstanceLodNibble(inst, 3u, 2u, 1u);
    NN_TEST_CHECK((inst.flags & gsys::ModelInstanceFlag::kLodChanged) != 0);
    NN_TEST_CHECK(((inst.lodNibbles >> 24) & 0xfu) == 3u);

    // Storing same value does not re-set kLodChanged
    inst.flags &= ~gsys::ModelInstanceFlag::kLodChanged;
    gsys::StoreModelInstanceLodNibble(inst, 3u, 2u, 1u);
    NN_TEST_CHECK((inst.flags & gsys::ModelInstanceFlag::kLodChanged) == 0);

    gsys::ModelVisibleEntry entries[4] = {};
    gsys::ModelVisibleList list{0, entries};
    gsys::AddModelVisibleListEntry(list, inst, 1, 0x21u, 2u);
    NN_TEST_CHECK(list.count == 1);
    NN_TEST_CHECK(entries[0].slot == 23u);
    NN_TEST_CHECK(entries[0].pConditionalBlock == &cond);
    NN_TEST_CHECK(entries[0].pQueryBlock == &block);
    NN_TEST_CHECK(entries[0].querySlotCount == 7u);
}

void TestCascadeTestsAndCubeRecord() {
    // One cascade: unit cube [-10, 10]^3
    gsys::ShadowCascadePlanes c0{};
    c0.planeCount = 6;
    c0.planes[0] = { 1.0f,  0.0f,  0.0f, 10.0f};
    c0.planes[1] = {-1.0f,  0.0f,  0.0f, 10.0f};
    c0.planes[2] = { 0.0f,  1.0f,  0.0f, 10.0f};
    c0.planes[3] = { 0.0f, -1.0f,  0.0f, 10.0f};
    c0.planes[4] = { 0.0f,  0.0f,  1.0f, 10.0f};
    c0.planes[5] = { 0.0f,  0.0f, -1.0f, 10.0f};

    static gsys::ShadowCascadeRecord s_Record{};
    s_Record.planes = c0;
    static gsys::SunShadow s_Shadow{};
    s_Shadow.boundingCalcType = gsys::ShadowBoundingCalcType::PlanesOnly;
    s_Shadow.cascadeCount = 1;
    s_Shadow.recordCount = 1;
    s_Shadow.pRecords = &s_Record;
    static gsys::SunShadowModule s_Module{};
    s_Module.shadowCount = 1;
    s_Module.pShadows = &s_Shadow;
    s_Module.cascadeLimits[0].skipLimit = 0.2f;

    const gsys::ShadowBox insideBox = {{-2.0f, -2.0f, -2.0f}, {2.0f, 2.0f, 2.0f}};
    const gsys::ShadowBox outsideBox = {{15.0f, 0.0f, 0.0f}, {20.0f, 2.0f, 2.0f}};
    NN_TEST_CHECK(s_Module.TestCascadeBox(0.5f, 0u, insideBox, 0u, 0xffu) == 1u);
    NN_TEST_CHECK(s_Module.TestCascadeBox(0.1f, 0u, insideBox, 0u, 0xffu) == 0u);  // below skip limit
    NN_TEST_CHECK(s_Module.TestCascadeBox(0.5f, 0u, outsideBox, 0u, 0xffu) == 0u);

    const sead::Sphere3f insideSph = {{0.0f, 0.0f, 0.0f}, 2.0f};
    const sead::Sphere3f outsideSph = {{15.0f, 0.0f, 0.0f}, 2.0f};
    NN_TEST_CHECK(s_Module.TestCascadeSphere(1.0f, 0u, insideSph, 0u, 0xffu) == 1u);
    NN_TEST_CHECK(s_Module.TestCascadeSphere(1.0f, 0u, outsideSph, 0u, 0xffu) == 0u);

    // Type 0: the cascades a shape is in take its box into their caster box (the arena's; past 5: 0)
    s_Shadow.boundingCalcType = gsys::ShadowBoundingCalcType::Type0;
    for (gsys::ShadowBox& box : s_Record.boxes) box = {{FLT_MAX, FLT_MAX, FLT_MAX}, {-FLT_MAX, -FLT_MAX, -FLT_MAX}};
    NN_TEST_CHECK(s_Module.TestCascadeBox(0.5f, 0u, insideBox, 2u, 0xffu) == 1u);
    NN_TEST_CHECK(s_Record.boxes[2].min.x == -2.0f && s_Record.boxes[2].max.z == 2.0f);
    NN_TEST_CHECK(s_Module.TestCascadeBox(0.5f, 0u, outsideBox, 2u, 0xffu) == 0u);
    NN_TEST_CHECK(s_Record.boxes[2].max.x == 2.0f);
    const sead::Sphere3f offsetSph = {{3.0f, 0.0f, 0.0f}, 1.0f};
    NN_TEST_CHECK(s_Module.TestCascadeSphere(1.0f, 0u, offsetSph, 9u, 0xffu) == 1u);
    NN_TEST_CHECK(s_Record.boxes[0].min.x == 2.0f && s_Record.boxes[0].max.x == 4.0f);
    const sead::Sphere3f flatSph = {{0.0f, 0.0f, 0.0f}, 0.0f};
    NN_TEST_CHECK(s_Module.TestCascadeSphere(1.0f, 0u, flatSph, 0u, 0xffu) == 0u);

    // Any other type: every cascade not skipped
    s_Shadow.boundingCalcType = static_cast<gsys::ShadowBoundingCalcType>(3);
    NN_TEST_CHECK(s_Module.TestCascadeBox(0.5f, 0u, outsideBox, 0u, 0xffu) == 1u);
    NN_TEST_CHECK(s_Module.TestCascadeBox(0.5f, 0u, outsideBox, 0u, 0xfeu) == 0u);
    s_Shadow.boundingCalcType = gsys::ShadowBoundingCalcType::PlanesOnly;

    // Cube record add routes to key list 1 when material nibble has bit 1 or 2 set
    gsys::MaterialSetEntry materials[2] = {};
    materials[0].stateClass = 0x02u;
    gsys::PassMaterialSet mparams{};
    mparams.pMaterials = materials;
    gsys::ModelUnit model{};
    model.pMaterialSet = &mparams;
    static gsys::ShapeResource s_Shape{};
    s_Shape.slots[7].passWord = 0x55;
    gsys::ShapeListItem shape{};
    shape.pShape = &s_Shape;
    shape.pModel = &model;
    shape.materialIndex = 0;
    shape.flags = 1u << 2;
    shape.keyLow = 0x11;
    shape.keyHigh = 0x22;

    s32 counter = 0;
    gsys::ShapeListRecord records[4] = {};
    gsys::ModelCubeRecordBuffer recBuf{};
    recBuf.capacity = 4;
    recBuf.pRecords = records;
    gsys::ShapeListRecord* list0Arr[4] = {};
    gsys::ShapeListRecord* list1Arr[4] = {};
    gsys::RenderQueue list0{};
    gsys::RenderQueue list1{};
    list0.ppRecords = list0Arr;
    list1.ppRecords = list1Arr;
    gsys::ModelCubeFaceSet faceSet{};
    faceSet.pRecordCounter = &counter;
    faceSet.pRecordBuffer = &recBuf;
    faceSet.pKeyLists[0] = &list0;
    faceSet.pKeyLists[1] = &list1;

    const s32 sel = gsys::AddModelCubeRecord(faceSet, shape, 0x3fu, 2u);
    NN_TEST_CHECK(sel == 1);
    NN_TEST_CHECK(list1.recordCount == 1);
    NN_TEST_CHECK(records[0].mask == 0x3fu);
    NN_TEST_CHECK(records[0].sortKey == ((0x22ull << 48) | (static_cast<u64>(0x11u | (0x55u << 8)) << 12)));
    NN_TEST_CHECK(records[0].state == ((2u << 6) | 0x10u | 0x2u));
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
    camFrustum.Set(identityView, persp, sead::DepthMode::kMinusOneToOne);

    gsys::GridProjEntry prodCols[4] = {}, prodRows[4] = {};
    gsys::GridProjEntry curCols[4] = {}, curRows[4] = {};
    f32 gridAbs[16] = {};
    u8 gridNeg[16] = {};
    gsys::GridCell outCells[16] = {};
    gsys::GridPyramidCell pyr[16] = {};
    gsys::GridPyramidLevel lvls[4] = {};
    agl::DepthGridSample samples[16] = {};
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

    static agl::DepthBufferEx dbx;
    dbx.flags10 = agl::DepthBufferExReadFlag::GridValid;
    dbx.pGridSamples = samples;
    dbx.gridView.nearZ = 1.0f;
    dbx.gridView.farZ = 100.0f;
    dbx.gridView.aspect = 1.0f;
    dbx.gridView.fovy = 1.0f;
    dbx.gridView.view = identityView;
    dbx.gridView.projection = persp.GetProjectionMatrix(sead::DepthMode::kMinusOneToOne);
    dbx.camera = camFrustum;
    dbx.gridX = 4;
    dbx.gridY = 4;

    gsys::BuildGridOccluder(dbx, fullOcc);
    NN_TEST_CHECK((fullOcc.flags & gsys::GridOccluderFlag::kGridValid) != 0u);
    NN_TEST_CHECK((fullOcc.flags & gsys::GridOccluderFlag::kRebuildLevels) == 0u);
    NN_TEST_CHECK(fullOcc.levelCount >= 1u);
    NN_TEST_CHECK(fullOcc.minDepth > 0.0f && fullOcc.maxDepth <= 100.0f);
}

void TestInstanceLodSelection() {
    gsys::LodTable table{};
    table.distance = 10.0f;
    table.stepScale = 0.05f;
    table.cascadeCut = 2u;

    // 1. Forced LOD via pLodSource
    u8 forcedVal = 2u;
    gsys::InstanceViewRecord rec{};
    rec.visibilityMask = gsys::LodViewMask::View | gsys::LodViewMask::Cascades;
    rec.pLodSource = &forcedVal;
    gsys::LodQuery q{};
    q.pLodTable = &table;
    q.lodCount = 4;
    gsys::ChooseInstanceLod(rec, q);
    NN_TEST_CHECK(rec.lod == 2u);
    NN_TEST_CHECK((rec.visibilityMask & gsys::LodViewMask::Cascades) == 0u);  // cut at LOD >= 2

    // 2. Scene screen-size rule, the model unit as the subject
    alignas(8) u8 lodParam[sizeof(game::gfx::ModelLodParam)] = {};
    const f32 maxLevelDistScale = 1.0f;
    std::memcpy(lodParam + 0x50, &maxLevelDistScale, sizeof(maxLevelDistScale));
    lodParam[0x5d] = 1;   // (it sets the value)
    gsys::LodSceneParams sceneParams{};
    sceneParams.pModelLodParam = reinterpret_cast<const game::gfx::ModelLodParam*>(lodParam);
    gsys::SceneLodSettings scene{};
    scene.pParams = &sceneParams;
    scene.renderFlags = gsys::SceneLodFlag::ScreenSizeRule;
    scene.screenHeight = 1080.0f;
    scene.screenScale = 1.0f;
    scene.kindSizeFactor[0] = 1.0f;
    gsys::ModelInfo modelLod{};
    modelLod.maxDeviation[0] = 0.01f;
    modelLod.maxDeviation[1] = 0.05f;
    modelLod.maxDeviation[2] = 0.2f;
    gsys::ModelUnitParams unitParams{};
    unitParams.pInfo = &modelLod;
    static gsys::ModelUnit unit{};
    unit.pParams = &unitParams;

    rec = {};
    rec.pLodSource = &rec.lod;
    rec.visibilityMask = gsys::LodViewMask::View | gsys::LodViewMask::Cascade0;
    rec.screenSize = 0.1f;  // s = 108; diam = 4 -> 4/0.01 = 400 >= 108, 4/0.05 = 80 < 108 -> LOD 1
    const f32 sphere[4] = {0.0f, 0.0f, 0.0f, 2.0f};
    q.pOwner = &scene;
    q.pSphere = sphere;
    q.pSubject = &unit;
    gsys::ChooseInstanceLod(rec, q);
    NN_TEST_CHECK(rec.lod == 1u);
    NN_TEST_CHECK((rec.visibilityMask & gsys::LodViewMask::Cascade0) != 0u);

    // 3. Distance rule with 6 LODs spread
    scene.renderFlags = 0u;
    scene.distanceLimit = 0.0f;
    rec = {};
    rec.pLodSource = &rec.lod;
    rec.visibilityMask = gsys::LodViewMask::View;
    rec.viewDepth = -80.0f;  // far away -> high LOD
    q.lodCount = 6;
    gsys::ChooseInstanceLod(rec, q);
    NN_TEST_CHECK(rec.lod >= 1u && rec.lod <= 5u);

    // 4. A record that keeps its LOD
    rec = {};
    rec.pLodSource = &rec.lod;
    rec.lod = 1u;
    rec.flags = gsys::LodViewRecordFlag::KeepLod;
    rec.visibilityMask = gsys::LodViewMask::View;
    gsys::ChooseInstanceLod(rec, q);
    NN_TEST_CHECK(rec.lod == 1u);
}

struct TestInstanceSet final : gsys::ModelInstanceSet {};

void TestCullInstancesView() {
    static gsys::ViewCamera cam{};
    cam.view.m[0][0] = 1.0f;
    cam.view.m[1][1] = 1.0f;
    cam.view.m[2][2] = 1.0f;
    cam.nearZ = 0.5f;
    cam.invTanHalfFovy = 1.0f;
    const f32 planes[4][4] = {{1.0f, 0.0f, 1.0f, 0.0f}, {-1.0f, 0.0f, 1.0f, 0.0f}, {0.0f, 1.0f, 1.0f, 0.0f},
                              {0.0f, -1.0f, 1.0f, 0.0f}};
    std::memcpy(cam.sidePlanes, planes, sizeof planes);

    static gsys::ModelView view{};
    view.viewIndex = 0;
    view.ppCameras[0] = &cam;

    gsys::PassMaterialSet mp{};
    gsys::InstanceViewRecord rec0{}, rec1{};
    rec0.pLodSource = &rec0.lod;
    rec1.pLodSource = &rec1.lod;

    const f32 sphereIn[4] = {0.0f, 0.0f, -10.0f, 1.0f};
    const f32 sphereBehind[4] = {0.0f, 0.0f, 5.0f, 1.0f};

    gsys::ModelInstance inst0{}, inst1{};
    inst0.flags = gsys::ModelInstanceFlag::kHasRecords | gsys::ModelInstanceFlag::kDraw;
    inst0.viewMask = 1u;
    inst0.pWorldSphere = sphereIn;
    inst0.pViewRecords = &rec0;

    inst1.flags = gsys::ModelInstanceFlag::kHasRecords | gsys::ModelInstanceFlag::kDraw;
    inst1.viewMask = 1u;
    inst1.pWorldSphere = sphereBehind;
    inst1.pViewRecords = &rec1;

    gsys::ModelInstance* insts[2] = {&inst0, &inst1};
    gsys::ModelVisibleList vl{};
    gsys::ModelVisibleEntry entries[2] = {};
    TestInstanceSet set{};
    set.ppInstances = insts;
    set.liveEnd = 2;
    set.viewCount = 1;
    set.pVisibleLists = &vl;

    gsys::ModelLodBlock lodBlock{};
    lodBlock.lodTable.cascadeCut = 16;
    gsys::ModelUnit model{};
    model.lodCount = 3;
    model.pMaterialSet = &mp;
    model.pLodBlocks = &lodBlock;
    model.pInstanceSet = &set;

    gsys::ModelViewRecord ctx{};
    ctx.pView = &view;
    ctx.pMaterialSet = &mp;
    ctx.fullMask = 1u;

    // (the pipeline's one view, with no draw lists)
    static gsys::RmViewRecord s_View{};
    static gsys::RenderPipeline s_Pipeline{};
    s_Pipeline.viewCount = 1;
    s_Pipeline.pViews = &s_View;
    // (arena 0's cursor names the entries; slots enough for any core's low-water mark)
    gsys::ArenaSlot slots[8]{};
    slots[0].cursor = reinterpret_cast<u64>(entries);
    gsys::s_pArenaSlots = slots;
    *agl::s_pFrameCounter = {};
    // entry 64: the view tests only
    const u32 any = gsys::CallModelInstancesView(64u, model, ctx, 0, s_Pipeline, 0u, 0);
    NN_TEST_CHECK(any == 1u);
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
