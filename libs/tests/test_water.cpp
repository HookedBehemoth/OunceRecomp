#include <cmath>
#include <cstring>

#include "gsys/gsys_Water.h"
#include "nn/util/util_Memory.h"
#include "test_harness.h"

namespace {

sead::Frustum MakeUnitViewFrustum() {
    sead::Frustum f{};
    // Identity view44 (camera at origin looking down -Z)
    f.view44.m[0][0] = 1.0f;
    f.view44.m[1][1] = 1.0f;
    f.view44.m[2][2] = 1.0f;
    f.view44.m[3][3] = 1.0f;
    f.nearZ = 0.5f;
    f.farZ = 100.0f;
    // 4 side planes: +/-x - z <= 0, +/-y - z <= 0 (45-deg half-FOV)
    const f32 invSqrt2 = 0.70710678f;
    f.sidePlanes[0] = { invSqrt2,  0.0f,  invSqrt2, 0.0f};
    f.sidePlanes[1] = {-invSqrt2,  0.0f,  invSqrt2, 0.0f};
    f.sidePlanes[2] = { 0.0f,  invSqrt2,  invSqrt2, 0.0f};
    f.sidePlanes[3] = { 0.0f, -invSqrt2,  invSqrt2, 0.0f};
    return f;
}

s32 g_FlushCalls = 0;
u64 g_LastFlushOffset = 0;
u64 g_LastFlushSize = 0;

void MockFlushPool(gsys::WaterMemoryPool*, u64 offset, u64 size) {
    ++g_FlushCalls;
    g_LastFlushOffset = offset;
    g_LastFlushSize = size;
}

void MockModelWorldMatrix(gsys::WaterVolumeModel&, gsys::WaterVolumeBlock& out) {
    out.world[0][0] = 1.0f;
    out.world[1][1] = 1.0f;
    out.world[2][2] = 1.0f;
    out.world[0][3] = 10.0f;
    out.world[1][3] = 20.0f;
    out.world[2][3] = 30.0f;
}

void TestScaledInstanceMatrix() {
    gsys::WaterVolumeInstance inst{};
    inst.matrix[0][0] = 1.0f;
    inst.matrix[0][3] = 5.0f;
    inst.matrix[1][1] = 1.0f;
    inst.matrix[1][3] = 6.0f;
    inst.matrix[2][2] = 1.0f;
    inst.matrix[2][3] = 7.0f;
    inst.scale[0] = 2.0f;
    inst.scale[1] = 3.0f;
    inst.scale[2] = 4.0f;

    f32 out[3][4] = {};
    gsys::CalcScaledInstanceMatrix(inst, out, nullptr);
    NN_TEST_NEAR(out[0][0], 2.0f, 1e-6f);
    NN_TEST_NEAR(out[1][1], 3.0f, 1e-6f);
    NN_TEST_NEAR(out[2][2], 4.0f, 1e-6f);
    NN_TEST_NEAR(out[0][3], 5.0f, 1e-6f);
    NN_TEST_NEAR(out[1][3], 6.0f, 1e-6f);
    NN_TEST_NEAR(out[2][3], 7.0f, 1e-6f);

    // Post-multiply with a 90-degree rotation around Z + translation (1, 0, 0)
    const f32 post[3][4] = {
        {0.0f, -1.0f, 0.0f, 1.0f},
        {1.0f,  0.0f, 0.0f, 0.0f},
        {0.0f,  0.0f, 1.0f, 0.0f},
    };
    gsys::CalcScaledInstanceMatrix(inst, out, post);
    NN_TEST_NEAR(out[0][1], -2.0f, 1e-5f);
    NN_TEST_NEAR(out[0][3], 7.0f, 1e-5f);  // 5 + 2*1
    NN_TEST_NEAR(out[1][0], 3.0f, 1e-5f);
    NN_TEST_NEAR(out[2][2], 4.0f, 1e-5f);
}

void TestWaterVolumeViewList() {
    g_FlushCalls = 0;
    const sead::Frustum frustum = MakeUnitViewFrustum();

    gsys::WaterBlockMemberEntry member0 = {1u, 0u};
    gsys::WaterBlockLayout layout = {&member0};
    gsys::WaterMemoryPool pool = {gsys::WaterPoolFlag::kCpuCached, &MockFlushPool};

    alignas(16) u8 tableBuf[0x1000] = {};
    alignas(16) u8 blk0Buf[0x400] = {};
    alignas(16) u8 blk64Buf[0x400] = {};

    gsys::WaterGpuBlock volBlk0{};
    volBlk0.pLayout = &layout;
    volBlk0.pCpuBase = blk0Buf;
    volBlk0.pMemoryPool = &pool;
    volBlk0.copySize = gsys::WaterVolumeBlockSize;
    volBlk0.copyStride = 1;
    volBlk0.copyState = 0x02u;  // 2 copies, current = 0 -> flips to 1

    gsys::WaterGpuBlock volBlk64{};
    volBlk64.pLayout = &layout;
    volBlk64.pCpuBase = blk64Buf;
    volBlk64.pMemoryPool = &pool;
    volBlk64.copySize = gsys::WaterVolumeBlockSize;
    volBlk64.copyStride = 1;
    volBlk64.copyState = 0x02u;

    gsys::WaterGpuBlock* ppBlocks[0x60] = {};
    ppBlocks[0] = &volBlk0;
    ppBlocks[gsys::WaterModelIndexBase + 0] = &volBlk64;

    // Plain visible item
    gsys::WaterVolumeItem plainVisible{};
    plainVisible.slot = 0;
    plainVisible.world[0][0] = 1.0f;
    plainVisible.world[1][1] = 2.0f;
    plainVisible.world[2][2] = 1.0f;
    plainVisible.world[1][3] = 3.0f;
    plainVisible.sphere[0] = 0.0f;
    plainVisible.sphere[1] = 0.0f;
    plainVisible.sphere[2] = -10.0f;
    plainVisible.sphere[3] = 2.0f;
    plainVisible.fogType = 3;
    plainVisible.causticsRatio = 0.75f;
    plainVisible.flags = gsys::WaterVolumeItemFlag::kIsMainVolume;

    // Plain culled item (behind camera)
    gsys::WaterVolumeItem plainCulled{};
    plainCulled.slot = 1;
    plainCulled.sphere[2] = 15.0f;
    plainCulled.sphere[3] = 1.0f;

    // Model-backed visible item
    f32 modelSphere[4] = {0.0f, 0.0f, -20.0f, 3.0f};
    gsys::WaterVolumeModel model{};
    model.pGetWorldMatrix = &MockModelWorldMatrix;
    model.viewMask = 1u << 0;
    model.viewResult = 1u << 0;
    model.pSphere = modelSphere;

    gsys::WaterVolumeItem modelVisible{};
    modelVisible.slot = 0;
    modelVisible.isModelItem = true;
    modelVisible.pModel = &model;
    modelVisible.fogType = 5;
    modelVisible.causticsRatio = 0.5f;
    modelVisible.flags = gsys::WaterVolumeItemFlag::kFromModel;

    gsys::WaterVolumeItem* items[3] = {&plainVisible, &plainCulled, &modelVisible};
    gsys::WaterVolumeItem* listed[8] = {};

    gsys::ViewVolumeList viewList{};
    viewList.capacity = 8;
    viewList.ppItems = listed;
    viewList.ppVolumeBlocks = ppBlocks;
    viewList.table.pLayout = &layout;
    viewList.table.pCpuBase = tableBuf;
    viewList.table.pMemoryPool = &pool;
    viewList.table.copySize = 0x60 * 0x10;
    viewList.table.copyStride = 1;
    viewList.table.copyState = 0x02u;
    viewList.table.alignment = 0x100u;

    gsys::WaterVolumeObject obj{};
    obj.viewCount = 1;
    obj.pViewLists = &viewList;
    obj.itemCount = 3;
    obj.ppItems = items;
    obj.flags = gsys::WaterObjectFlag::kEnabled;

    gsys::BuildWaterVolumeViewList(obj, 0u, frustum);

    NN_TEST_CHECK(viewList.count == 2);
    NN_TEST_CHECK(viewList.plainListed == 1);
    NN_TEST_CHECK(viewList.modelListed == 1);
    NN_TEST_CHECK(listed[0] == &plainVisible);
    NN_TEST_CHECK(listed[1] == &modelVisible);
    NN_TEST_CHECK(g_FlushCalls == 3);  // 2 item blocks + 1 table

    // Verify plain item's surface row 1 w = world[1][3] + 0.5 * world[1][1] = 3.0 + 1.0 = 4.0
    gsys::WaterVolumeBlock outPlain{};
    nn::util::CopyMemory(&outPlain, volBlk0.pCurrentCpu, sizeof(outPlain));
    NN_TEST_NEAR(outPlain.surface[1][3], 4.0f, 1e-5f);
    NN_TEST_NEAR(outPlain.index[0], 0.0f, 1e-6f);

    // Verify table entry 0
    f32 entry0[4] = {};
    nn::util::CopyMemory(entry0, viewList.table.pCurrentCpu, sizeof(entry0));
    NN_TEST_NEAR(entry0[0], 3.0f, 1e-5f);     // fogType
    NN_TEST_NEAR(entry0[1], 0.75f, 1e-5f);    // causticsRatio
    NN_TEST_NEAR(entry0[2], 1.0f, 1e-5f);     // kIsMainVolume
    NN_TEST_NEAR(entry0[3], 4.0f, 1e-5f);     // surface row 1 w

    // Verify model item's block (idx = 0x40)
    gsys::WaterVolumeBlock outModel{};
    nn::util::CopyMemory(&outModel, volBlk64.pCurrentCpu, sizeof(outModel));
    NN_TEST_NEAR(outModel.world[1][3], 20.0f, 1e-5f);
    NN_TEST_NEAR(outModel.surface[1][3], 20.0f, 1e-5f);
    NN_TEST_NEAR(outModel.index[0], 64.0f, 1e-5f);
}

void TestViewSystemSlotsEnv() {
    gsys::SlotSky sky{};
    sky.lut = 0x1000u;
    sky.flags = 4u | 0x20u;

    u64 bd0Entries[4] = {0x2000u, 0u, 0u, 0u};
    gsys::SlotObjectBd0 bd0{};
    bd0.count = 2u;
    bd0.entries = reinterpret_cast<u64>(bd0Entries);

    u8 bd8Entries[0x40] = {};
    const u64 bd8Ptr = 0x3000u;
    nn::util::CopyMemory(bd8Entries + 0x10, &bd8Ptr, sizeof(bd8Ptr));
    gsys::SlotObjectBd8 bd8{};
    bd8.count = 1u;
    bd8.entries = reinterpret_cast<u64>(bd8Entries);

    gsys::SlotObjectBf0 bf0{};
    bf0.texture = 0x4000u;
    bf0.flags = 1u;

    gsys::SlotScene scene{};
    scene.pSky = &sky;
    scene.pBd0 = &bd0;
    scene.pBd8 = &bd8;
    scene.pBf0 = &bf0;

    gsys::SlotSource src{};
    src.flags = gsys::SlotSourceFlag::kOwnSlot26;

    gsys::SlotCtx ctx{};
    gsys::SystemTextureSet sysTex{};
    sysTex.waterSimDefault = 0x5000u;
    sysTex.slot16 = 0x6000u;
    sysTex.slot26Default = 0x7000u;

    gsys::SlotWaterSim sim{};
    sim.viewCount = 2u;
    sim.records = 0x10000u;
    sim.timer = 1.5f;  // running

    gsys::ViewSystemSlots slots{};
    slots.view = 1u;
    for (auto& st : slots.state) st.bits = gsys::SlotStateFlag::kDefault;

    gsys::WriteViewSystemSlotsEnv(&src, &scene, &ctx, &slots, &sim, &sysTex);
    NN_TEST_CHECK(slots.texture[gsys::SystemTextureSlot::kUser0] == 0x1008u);
    NN_TEST_CHECK(slots.texture[gsys::SystemTextureSlot::kUser1] == reinterpret_cast<u64>(bd0Entries) + 0x1e0u + 0xc8u);
    NN_TEST_CHECK(slots.texture[gsys::SystemTextureSlot::kUnk12] == 0x20f8u);
    NN_TEST_CHECK(slots.texture[gsys::SystemTextureSlot::kGbufferShadow] ==
                  0x10000u + gsys::WaterSimRecordSize + gsys::WaterSimRecordOutputView);
    NN_TEST_CHECK(slots.texture[gsys::SystemTextureSlot::kUnk16] == 0x6000u);
    NN_TEST_CHECK(slots.texture[gsys::SystemTextureSlot::kUnk22] == 0x4000u);
    NN_TEST_CHECK(slots.texture[gsys::SystemTextureSlot::kUnk14] == 0x3200u);
    NN_TEST_CHECK(slots.texture[gsys::SystemTextureSlot::kUnk26] == reinterpret_cast<u64>(&src) + 0x10u);
    NN_TEST_CHECK((slots.state[gsys::SystemTextureSlot::kGbufferShadow].bits & gsys::SlotStateFlag::kDefault) == 0);

    // Timer expired falls back to waterSimDefault
    sim.timer = 0.0f;
    gsys::WriteViewSystemSlotsEnv(&src, &scene, &ctx, &slots, &sim, &sysTex);
    NN_TEST_CHECK(slots.texture[gsys::SystemTextureSlot::kGbufferShadow] == 0x5000u);

    // Locked flag prevents all writes
    slots.flags = gsys::ViewSlotsFlag::kLocked;
    slots.texture[gsys::SystemTextureSlot::kUser0] = 0xdeadbeefu;
    gsys::WriteViewSystemSlotsEnv(&src, &scene, &ctx, &slots, &sim, &sysTex);
    NN_TEST_CHECK(slots.texture[gsys::SystemTextureSlot::kUser0] == 0xdeadbeefu);
}

const gsys::WaterNamedCamera* FindMainCam(const void* pMgr, const char* pName) {
    if (std::strcmp(pName, "Main") != 0) return nullptr;
    return static_cast<const gsys::WaterNamedCamera*>(pMgr);
}

void MockHeightMapParams(f32 out0[4], f32 out1[4], const gsys::WaterEnvNode*, f32 height) {
    out0[0] = height;
    out0[1] = 1.0f;
    out0[2] = 2.0f;
    out0[3] = 3.0f;
    out1[0] = 4.0f;
    out1[1] = 5.0f;
    out1[2] = 6.0f;
    out1[3] = 7.0f;
}

void TestWaterSurfaceSimUpdate() {
    // Parent/child WaterSimParam inheritance
    gsys::WaterSimParam parentParam{};
    parentParam.heightDamping = 0.9f;
    parentParam.heightDiff = 0.25f;
    parentParam.normalHeight = 0.5f;
    parentParam.normalOffset = 2u;
    parentParam.simulationSpeed = 2.0f;
    parentParam.subStep = 4;
    parentParam.velocityDamping = 0.8f;
    parentParam.velocityDiff = 0.3f;
    parentParam.waterDepth = 5.0f;
    for (u8& b : parentParam.own) b = 1u;

    gsys::WaterParamLinkBlock link{&parentParam, {}, 7u};
    gsys::WaterSimParam childParam{};
    childParam.header.hasParent = 1u;
    childParam.header.pLink = &link;
    childParam.header.generation = 7u;
    childParam.waterDepth = 12.0f;
    childParam.own[gsys::WaterSimParamOwn::kWaterDepth - 0x6cu] = 1u;

    gsys::WaterSimParamHolder holder{};
    holder.pParam = &childParam;

    gsys::WaterBlockMemberEntry m0 = {1u, 0u};
    gsys::WaterBlockLayout layout = {&m0};
    alignas(16) u8 cuboGpuBuf[0x400] = {};

    gsys::WaterSimRecord rec{};
    rec.originX = 10;
    rec.originZ = -4;
    rec.cubo.pLayout = &layout;
    rec.cubo.pCpuBase = cuboGpuBuf;
    rec.cubo.copySize = sizeof(gsys::WaterSimCubo);
    rec.cubo.copyStride = 1;
    rec.cubo.copyState = 0x02u;

    gsys::WaterSurfaceSim sim{};
    sim.state = 1u;
    sim.viewCount = 1u;
    sim.pRecords = &rec;
    sim.time = 3.0f;
    sim.pParamHolder = &holder;

    gsys::WaterHeightSource heightSrc{};
    heightSrc.heightDefault = 2.5f;

    gsys::WaterCameraRecord camRec{};
    camRec.eye[0] = 10.0f;
    camRec.eye[1] = 5.0f;
    camRec.eye[2] = 0.0f;
    camRec.look[0] = 10.0f;
    camRec.look[1] = 5.0f;
    camRec.look[2] = 10.0f;  // +Z direction -> lookAhead gives (10, 8)
    gsys::WaterNamedCamera namedCam{&camRec};

    gsys::WaterEnvNode envNode{};
    envNode.pString38 = "custom";
    envNode.own88 = 1u;
    envNode.own86 = 1u;
    envNode.int40.value = 6;

    gsys::WaterStageNode stageNode{};
    stageNode.pName = "HyruleField_Adult";
    stageNode.pEnv = &envNode;
    stageNode.word2c4 = 0xfu;
    stageNode.own371 = 1u;
    stageNode.own3b9 = 1u;
    stageNode.own3c5 = 1u;

    gsys::WaterStageHandle stageHandle{};
    stageHandle.pNode = &stageNode;
    stageHandle.refcount = 2;

    gsys::WaterStageHolder stageHolder{};
    stageHolder.pStage = &stageHandle;

    gsys::WaterSimGlobals globals{};
    globals.pHeightSource = &heightSrc;
    globals.pCameraManager = &namedCam;
    globals.pStageHolder = &stageHolder;
    globals.pFindCameraByName = &FindMainCam;
    globals.pHeightMapParams = &MockHeightMapParams;

    gsys::WaterSimFrame frame{1.0f / 30.0f};
    gsys::WaterSimView view{0u};
    gsys::WaterSimCubo cubo{};

    gsys::UpdateWaterSurfaceSim(&sim, &frame, &view, globals, cubo);

    NN_TEST_CHECK((sim.flags & gsys::WaterSimFlag::kRun) != 0);
    NN_TEST_CHECK((sim.flags & gsys::WaterSimFlag::kVariation3) != 0);
    NN_TEST_CHECK(stageHandle.refcount == 2);  // balanced acquire/release
    NN_TEST_NEAR(rec.centreX, 10.0f, 1e-5f);
    NN_TEST_NEAR(rec.centreZ, 8.0f, 1e-5f);
    NN_TEST_CHECK(rec.originX == 2);   // floor(10) - 8
    NN_TEST_CHECK(rec.originZ == 0);   // floor(8) - 8
    NN_TEST_NEAR(cubo.step, 0.5f, 1e-5f);  // 2.0 / 4
    NN_TEST_NEAR(cubo.time, 3.0f, 1e-5f);
    NN_TEST_NEAR(sim.time, 3.5f, 1e-5f);
    NN_TEST_NEAR(cubo.scale, 1.0f, 1e-5f);       // HyruleField_Adult -> 1.0
    NN_TEST_NEAR(cubo.waterDepth, 12.0f, 1e-5f); // child override
    NN_TEST_NEAR(cubo.normalHeight8, 4.0f, 1e-5f); // inherited 0.5 * 8
    NN_TEST_NEAR(cubo.velocityDamping, 0.9f, 1e-5f);  // (0.8 - 1) * 0.5 + 1
    NN_TEST_NEAR(cubo.heightMap[0][0], 2.5f, 1e-5f);

    // Paused frame step sets kPaused and does not advance sim.time
    gsys::WaterSimFrame pausedFrame{0.0f};
    gsys::UpdateWaterSurfaceSim(&sim, &pausedFrame, &view, globals, cubo);
    NN_TEST_CHECK((sim.flags & gsys::WaterSimFlag::kPaused) != 0);
    NN_TEST_NEAR(sim.time, 3.5f, 1e-5f);
}

}  // namespace

int main() {
    TestScaledInstanceMatrix();
    TestWaterVolumeViewList();
    TestViewSystemSlotsEnv();
    TestWaterSurfaceSimUpdate();
    return nn::test::g_Failures == 0 ? 0 : 1;
}
