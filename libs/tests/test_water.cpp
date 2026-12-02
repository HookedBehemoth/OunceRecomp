#include <cmath>
#include <cstring>

#include "gsys/gsys_Water.h"
#include "nn/util/util_Memory.h"
#include "nvn/nvn_Enum.h"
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

}  // namespace

namespace agl::detail {

void FlushMappedRange(MemoryPool*, s64 offset, s64 size) {
    ++g_FlushCalls;
    g_LastFlushOffset = static_cast<u64>(offset);
    g_LastFlushSize = static_cast<u64>(size);
}

}  // namespace agl::detail

namespace {

struct TestModel final : gsys::WaterVolumeModel {
    void GetWorldMatrix(nn::util::MatrixRowMajor4x3f* pOut, const nn::util::MatrixRowMajor4x3f*) const override {
        *pOut = {{{1.0f, 0.0f, 0.0f, 10.0f}, {0.0f, 1.0f, 0.0f, 20.0f}, {0.0f, 0.0f, 1.0f, 30.0f}}};
    }
};

/// A block's memory: a CPU-cached pool, two copies of which the first is current
template <usize Size>
struct TestBlockMemory {
    agl::UniformBlockMember member;
    agl::UniformBlockLayout layout{&member};
    alignas(16) u8 bytes[Size] = {};
    agl::detail::MemoryPool pool;
    agl::GPUMemBlockBase memBlock;

    void SetUp(agl::UniformBlock& block, u32 size) {
        pool.InitializeMapped(bytes, nvn::MemoryPoolFlags_CpuCached);
        memBlock.SetUp(bytes, &pool, Size);
        block.SetLayout(&layout);
        block.SetMemBlock(&memBlock);
        block.SetMemoryPool(&pool);
        block.SetSize(size);
        block.SetElementCount(1);
        block.SetCopies(2);
    }
};

void TestScaledInstanceMatrix() {
    gsys::ModelInstance inst;
    inst.matrix = {{{1.0f, 0.0f, 0.0f, 5.0f}, {0.0f, 1.0f, 0.0f, 6.0f}, {0.0f, 0.0f, 1.0f, 7.0f}}};
    inst.scale = {2.0f, 3.0f, 4.0f};

    nn::util::MatrixRowMajor4x3f out;
    gsys::CalcScaledInstanceMatrix(&out, inst, nullptr);
    NN_TEST_NEAR(out.m[0][0], 2.0f, 1e-6f);
    NN_TEST_NEAR(out.m[1][1], 3.0f, 1e-6f);
    NN_TEST_NEAR(out.m[2][2], 4.0f, 1e-6f);
    NN_TEST_NEAR(out.m[0][3], 5.0f, 1e-6f);
    NN_TEST_NEAR(out.m[1][3], 6.0f, 1e-6f);
    NN_TEST_NEAR(out.m[2][3], 7.0f, 1e-6f);

    // Times a 90-degree rotation around z with a translation (1, 0, 0)
    const nn::util::MatrixRowMajor4x3f post = {
        {{0.0f, -1.0f, 0.0f, 1.0f}, {1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f, 0.0f}}};
    gsys::CalcScaledInstanceMatrix(&out, inst, &post);
    NN_TEST_NEAR(out.m[0][1], -2.0f, 1e-5f);
    NN_TEST_NEAR(out.m[0][3], 7.0f, 1e-5f);  // 5 + 2*1
    NN_TEST_NEAR(out.m[1][0], 3.0f, 1e-5f);
    NN_TEST_NEAR(out.m[2][2], 4.0f, 1e-5f);
}

void TestWaterVolumeViewList() {
    g_FlushCalls = 0;
    const sead::Frustum frustum = MakeUnitViewFrustum();

    static TestBlockMemory<0x200> memory0, memory64;
    static TestBlockMemory<0x1000> tableMemory;
    agl::UniformBlock block0, block64;
    memory0.SetUp(block0, sizeof(gsys::WaterVolumeBlock));
    memory64.SetUp(block64, sizeof(gsys::WaterVolumeBlock));
    agl::UniformBlock* ppBlocks[0x60] = {};
    ppBlocks[0] = &block0;
    ppBlocks[gsys::WaterVolumeItem::ModelIndexBase] = &block64;

    // An actor's volume in view
    gsys::WaterVolumeItem visible;
    visible.world = {{{1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 2.0f, 0.0f, 3.0f}, {0.0f, 0.0f, 1.0f, 0.0f}}};
    visible.sphere = {0.0f, 0.0f, -10.0f, 2.0f};
    visible.fogType = 3;
    visible.causticsRatio = 0.75f;
    visible.flags = gsys::WaterVolumeItem::Flag_MainVolume;

    // One behind the camera
    gsys::WaterVolumeItem culled;
    culled.slot = 1;
    culled.sphere = {0.0f, 0.0f, 15.0f, 1.0f};

    // A model's volume in view
    const nn::util::Float4 modelSphere = {0.0f, 0.0f, -20.0f, 3.0f};
    TestModel model;
    model.viewMask = 1u << 0;
    model.viewResult = 1u << 0;
    model.pSphere = &modelSphere;
    gsys::WaterVolumeItem modelVisible;
    modelVisible.pModelUnit = &model;
    modelVisible.pModel = &model;
    modelVisible.flags = gsys::WaterVolumeItem::Flag_FromModel;

    gsys::WaterVolumeItem* items[3] = {&visible, &culled, &modelVisible};
    gsys::WaterVolumeItem* listed[8] = {};
    gsys::WaterVolumeViewList list;
    list.capacity = 8;
    list.ppItems = listed;
    list.ppBlocks = ppBlocks;
    tableMemory.SetUp(list.table, 0x60 * sizeof(gsys::WaterVolumeTableEntry));
    list.table.SetAlignment(0x100);
    static gsys::WaterVolumeObject object;
    object.viewCount = 1;
    object.pViewLists = &list;
    object.itemCount = 3;
    object.ppItems = items;
    object.flags = gsys::WaterVolumeObject::Flag_Enabled;

    gsys::BuildWaterVolumeViewList(object, 0, frustum);

    NN_TEST_CHECK(list.count == 2);
    NN_TEST_CHECK(list.hasActorVolume == 1);
    NN_TEST_CHECK(list.hasModelVolume == 1);
    NN_TEST_CHECK(listed[0] == &visible);
    NN_TEST_CHECK(listed[1] == &modelVisible);
    NN_TEST_CHECK(g_FlushCalls == 3);  // the two blocks and the table

    // The actor's surface: half the volume's height (2) above its centre (3)
    gsys::WaterVolumeBlock out;
    nn::util::CopyMemory(&out, block0.GetCpuAddress(), sizeof(out));
    NN_TEST_NEAR(out.surface.m[1][3], 4.0f, 1e-5f);
    NN_TEST_NEAR(out.index.x, 0.0f, 1e-6f);

    const auto* pEntries = reinterpret_cast<const gsys::WaterVolumeTableEntry*>(list.table.GetCpuAddress());
    NN_TEST_NEAR(pEntries[0].fogType, 3.0f, 1e-5f);
    NN_TEST_NEAR(pEntries[0].causticsRatio, 0.75f, 1e-5f);
    NN_TEST_NEAR(pEntries[0].mainVolume, 1.0f, 1e-5f);
    NN_TEST_NEAR(pEntries[0].surfaceHeight, 4.0f, 1e-5f);

    nn::util::CopyMemory(&out, block64.GetCpuAddress(), sizeof(out));
    NN_TEST_NEAR(out.world.m[1][3], 20.0f, 1e-5f);
    NN_TEST_NEAR(out.surface.m[1][3], 20.0f, 1e-5f);
    NN_TEST_NEAR(out.index.x, 64.0f, 1e-5f);
}

void TestViewSystemSlotsEnv() {
    static gsys::SlotSkyTexture skyTexture;
    static gsys::SlotSky sky;
    sky.pTexture = &skyTexture;
    sky.flags = gsys::SlotSky::Flag_Unk2 | gsys::SlotSky::Flag_Unk5;
    static gsys::SlotBd0Texture bd0Texture;
    static gsys::SlotBd0Entry bd0Entries[2];
    bd0Entries[0].pTexture = &bd0Texture;
    gsys::SlotObjectBd0 bd0;
    bd0.count = 2;
    bd0.pEntries = bd0Entries;
    static gsys::SlotBd8Texture bd8Texture;
    gsys::SlotBd8Entry bd8Entries[1];
    bd8Entries[0].pTexture = &bd8Texture;
    gsys::SlotObjectBd8 bd8;
    bd8.count = 1;
    bd8.pEntries = bd8Entries;
    gsys::SlotTextureView own22, simDefault, default16;
    gsys::SlotObjectBf0 bf0;
    bf0.pTexture = &own22;
    bf0.flags = gsys::SlotObjectBf0::Flag_HasTexture;
    static gsys::SlotScene scene;
    scene.pBd0 = &bd0;
    scene.pBd8 = &bd8;
    scene.pBf0 = &bf0;
    scene.pSky = &sky;
    gsys::SlotSource source;
    source.flags = gsys::SlotSource::Flag_OwnTexture;
    static gsys::SlotContext context;
    gsys::SystemTextureSet system;
    system.pWaterSim = &simDefault;
    system.pSlot16 = &default16;
    static gsys::SlotWaterSimRecord records[2];
    gsys::SlotWaterSim sim;
    sim.viewCount = 2;
    sim.pRecords = records;
    sim.timer = 1.5f;
    static gsys::RmViewRecord view;
    view.viewSlot = 1;

    gsys::WriteViewSystemSlotsEnv(source, scene, context, view, sim, system);
    NN_TEST_CHECK(view.pTextures[gsys::SystemTextureSlot::kUser0] == &skyTexture.view);
    NN_TEST_CHECK(view.pTextures[gsys::SystemTextureSlot::kUser1] == &bd0Entries[1].view);
    NN_TEST_CHECK(view.pTextures[gsys::SystemTextureSlot::kUnk12] == &bd0Texture.view);
    NN_TEST_CHECK(view.pTextures[gsys::SystemTextureSlot::kGbufferShadow] == &records[1].output);
    NN_TEST_CHECK(view.pTextures[gsys::SystemTextureSlot::kUnk16] == &default16);
    NN_TEST_CHECK(view.pTextures[gsys::SystemTextureSlot::kUnk22] == &own22);
    NN_TEST_CHECK(view.pTextures[gsys::SystemTextureSlot::kUnk14] == &bd8Texture.view);
    NN_TEST_CHECK(view.pTextures[gsys::SystemTextureSlot::kUnk26] == &source.texture);

    // The simulation stopped: its default texture
    sim.timer = 0.0f;
    gsys::WriteViewSystemSlotsEnv(source, scene, context, view, sim, system);
    NN_TEST_CHECK(view.pTextures[gsys::SystemTextureSlot::kGbufferShadow] == &simDefault);

    // A view that keeps its textures
    view.viewFlags = gsys::RmViewRecord::ViewFlag_KeepTextures;
    view.pTextures[gsys::SystemTextureSlot::kUser0] = nullptr;
    gsys::WriteViewSystemSlotsEnv(source, scene, context, view, sim, system);
    NN_TEST_CHECK(view.pTextures[gsys::SystemTextureSlot::kUser0] == nullptr);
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

    gsys::WaterSimParam childParam{};
    childParam.pParent = &parentParam;
    childParam.waterDepth = 12.0f;
    childParam.own[static_cast<u32>(gsys::WaterSimParamField::WaterDepth)] = 1u;

    gsys::WaterSimParamHolder holder{};
    holder.pParam = &childParam;

    static TestBlockMemory<0x200> cuboMemory;
    gsys::WaterSimRecord rec{};
    rec.originX = 10;
    rec.originZ = -4;
    cuboMemory.SetUp(rec.cubo, sizeof(gsys::WaterSimCubo));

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

    gsys::WaterSimGlobals globals{};
    globals.pHeightSource = &heightSrc;
    globals.pMainCamera = &camRec;
    globals.pStageName = "HyruleField_Adult";
    globals.envScale = 6.0f;
    globals.stageVariation = 0xfu;
    globals.hasHeightMap = true;
    globals.heightMap[0][0] = 2.5f;
    globals.heightMap[0][1] = 1.0f;
    globals.heightMap[0][2] = 2.0f;
    globals.heightMap[0][3] = 3.0f;
    globals.heightMap[1][0] = 4.0f;
    globals.heightMap[1][1] = 5.0f;
    globals.heightMap[1][2] = 6.0f;
    globals.heightMap[1][3] = 7.0f;

    gsys::WaterSimFrame frame{1.0f / 30.0f};
    gsys::WaterSimView view{0u};
    gsys::WaterSimCubo cubo{};

    gsys::UpdateWaterSurfaceSim(&sim, &frame, &view, globals, cubo);

    NN_TEST_CHECK((sim.flags & gsys::WaterSimFlag::kRun) != 0);
    NN_TEST_CHECK((sim.flags & gsys::WaterSimFlag::kVariation3) != 0);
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
