#include <cmath>
#include <cstring>

#include "agl/agl_CubeMap.h"
#include "agl/agl_ViewFrustumCluster.h"
#include "gsys/gsys_SunShadow.h"
#include "gsys/gsys_Water.h"
#include "nn/util/util_Memory.h"
#include "nn/gfx/gfx_Enum.h"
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

// (the NVN stand-in's: every pool CPU-cached, its flushes counted)
extern "C" uint32_t hr_nvn_MemoryPoolGetFlags(void*) { return nn::util::ToUnderlying(nn::gfx::NvnMemoryPoolFlags::CpuCached); }
extern "C" void hr_nvn_MemoryPoolFlushMappedRange(void*, int64_t offset, uint64_t size) {
    ++g_FlushCalls;
    g_LastFlushOffset = static_cast<u64>(offset);
    g_LastFlushSize = size;
}

// (the environment update's, which the test does not run)
void agl::BeginViewFrustumClusterFrame(ViewFrustumCluster&, const sead::Frustum&) {}
void agl::ViewFrustumCluster::WriteBlock() {}
void agl::env::CubeViewArray::SetViewCamera(u32, const nn::util::MatrixRowMajor4x3f&, sead::Projection&,
                                            const nn::util::MatrixRowMajor4x3f&, const u64*) {}
void agl::env::CubeViewArray::WriteViewPool(u32, ViewCamera*, const nn::util::MatrixRowMajor4x4f&, const sead::Frustum&, u32, u32) {}
bool gsys::ResourceReleaseFilter::Accepts(const GameBancParamResource*) const { return false; }
u64 agl::utl::ParameterObjHeader::GetNameHashSeed() const { return 0; }
u64 gsys::CalcMurmurHash64A(const char*, u64) { return 0; }
s32 gsys::NamedFlagObject::GetReadyCount() const { return 0; }
s32 gsys::RegisterView(agl::RenderManager&, const ShadowViewDescriptor&, const void*, const NvnTextureViewObject*, const char*, u32) { return -1; }
const gsys::ShadowViewSource& gsys::GetSampledViewSource() {
    static const ShadowViewSource source;
    return source;
}

const gsys::NamedCamera* gsys::FindNamedCamera(const CameraManager&, const char*) {
    static const sead::LookAtCamera kCamera({1.5f, 2.0f, 1.5f}, {1.5f, 2.0f, -10.0f}, {0.0f, 1.0f, 0.0f});
    static const NamedCamera kNamed = {{}, &kCamera};
    return &kNamed;
}
const void* agl::utl::CastParameterObject(const void* pObject, const ParameterTypeId&) { return pObject; }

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
        pool.InitializeMapped(bytes, nn::gfx::MemoryPoolProperty_CpuCached);
        memBlock.SetUpMapped(bytes, Size, &pool);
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
    out = gsys::CalcScaledInstanceMatrix(inst, nullptr);
    NN_TEST_NEAR(out.m[0][0], 2.0f, 1e-6f);
    NN_TEST_NEAR(out.m[1][1], 3.0f, 1e-6f);
    NN_TEST_NEAR(out.m[2][2], 4.0f, 1e-6f);
    NN_TEST_NEAR(out.m[0][3], 5.0f, 1e-6f);
    NN_TEST_NEAR(out.m[1][3], 6.0f, 1e-6f);
    NN_TEST_NEAR(out.m[2][3], 7.0f, 1e-6f);

    // Times a 90-degree rotation around z with a translation (1, 0, 0)
    const nn::util::MatrixRowMajor4x3f post = {
        {{0.0f, -1.0f, 0.0f, 1.0f}, {1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f, 0.0f}}};
    out = gsys::CalcScaledInstanceMatrix(inst, &post);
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
    visible.flags = gsys::WaterVolumeItemFlag::MainVolume;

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
    modelVisible.flags = gsys::WaterVolumeItemFlag::FromModel;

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
    object.flags = gsys::WaterVolumeObjectFlag::Enabled;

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
    static gsys::EnvSkyFogSettings skyTexture;
    static gsys::RmSkyGround sky;
    sky.pFogSettings = &skyTexture;
    sky.flags = gsys::RmSkyGroundFlag::Copy | gsys::RmSkyGroundFlag::Unk5;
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
    agl::env::CubeProbeCopy bf0;
    bf0.pTexture = &own22;
    bf0.flags = agl::env::CubeCopyFlag::kEnabled;
    static gsys::RmScene scene;
    scene.pBd0 = &bd0;
    scene.pBd8 = &bd8;
    scene.pCubeProbe = &bf0;
    scene.pSkySource = &sky;
    gsys::SlotSource source;
    source.flags = gsys::WaterSlotSourceFlag::OwnTexture;
    agl::PrimitiveTextures system;
    system.pTextures[static_cast<s32>(agl::PrimitiveTexture::Black2D)] = &simDefault;
    system.pTextures[static_cast<s32>(agl::PrimitiveTexture::White2D)] = &default16;
    static gsys::WaterSurfaceRecord records[2];
    static gsys::EnvWaterSurface sim;
    sim.viewCount = 2;
    sim.pRecords = records;
    sim.timer = 1.5f;
    static gsys::RmViewRecord view;
    view.viewSlot = 1;

    gsys::WriteViewSystemSlotsEnv(source, scene, nullptr, view, sim, system);
    NN_TEST_CHECK(view.pTextures[gsys::SystemTextureSlot::kUser0] == &skyTexture.texture);
    NN_TEST_CHECK(view.pTextures[gsys::SystemTextureSlot::kUser1] == &bd0Entries[1].view);
    NN_TEST_CHECK(view.pTextures[gsys::SystemTextureSlot::kUnk12] == &bd0Texture.view);
    NN_TEST_CHECK(view.pTextures[gsys::SystemTextureSlot::kGbufferShadow] == &records[1].output);
    NN_TEST_CHECK(view.pTextures[gsys::SystemTextureSlot::kUnk16] == &default16);
    NN_TEST_CHECK(view.pTextures[gsys::SystemTextureSlot::kUnk22] == &own22);
    NN_TEST_CHECK(view.pTextures[gsys::SystemTextureSlot::kUnk14] == &bd8Texture.view);
    NN_TEST_CHECK(view.pTextures[gsys::SystemTextureSlot::kUnk26] == &source.texture);

    // The simulation stopped: its default texture
    sim.timer = 0.0f;
    gsys::WriteViewSystemSlotsEnv(source, scene, nullptr, view, sim, system);
    NN_TEST_CHECK(view.pTextures[gsys::SystemTextureSlot::kGbufferShadow] == &simDefault);

    // A view that keeps its textures
    view.viewFlags = gsys::RmViewRecord::ViewFlag_KeepTextures;
    view.pTextures[gsys::SystemTextureSlot::kUser0] = nullptr;
    gsys::WriteViewSystemSlotsEnv(source, scene, nullptr, view, sim, system);
    NN_TEST_CHECK(view.pTextures[gsys::SystemTextureSlot::kUser0] == nullptr);
}

/// A parameter object, by the places of its values
template <typename T>
struct ParamBytes {
    alignas(8) u8 bytes[sizeof(T)] = {};
    agl::utl::ParameterNodeLink link;

    template <typename V>
    void Write(usize at, V value) { std::memcpy(bytes + at, &value, sizeof(value)); }
    void SetParent(const ParamBytes& parent) {
        link.pObject = &parent;
        Write<u64>(NN_OFFSETOF(agl::utl::ParameterObjHeader, hasParent), 1);
        Write(NN_OFFSETOF(agl::utl::ParameterObjHeader, pParentLink), &link);
    }
    const T& Get() const { return *reinterpret_cast<const T*>(bytes); }
};

void TestWaterSurface() {
    // A parameter object and its $parent
    static ParamBytes<gsys::WaterSurfaceSimulationParam> parent, child;
    parent.Write(0x48, 0.5f);    // SimulationSpeed
    parent.Write<s32>(0x4c, 2);  // SubStep
    parent.Write(0x58, 5.0f);    // WaterDepth
    child.Write(0x58, 12.0f);
    child.Write<u8>(0x72, 1);    // (it sets WaterDepth)
    child.SetParent(parent);
    static gsys::WaterSurfaceParamHolder holder;
    holder.pParam = &child.Get();

    static TestBlockMemory<0x200> memory;
    static gsys::WaterSurfaceRecord record;
    memory.SetUp(record.block, sizeof(gsys::WaterSurfaceBlock));
    record.originX = 10;
    record.originZ = -4;
    static gsys::EnvWaterSurface surface;
    surface.state = 1;
    surface.viewCount = 1;
    surface.pRecords = &record;
    surface.pParamHolder = &holder;

    gsys::s_pWaterHeightSource->defaultHeight = 3.0f;
    static gsys::RmModelScene scene;
    scene.waterTimeStep = 1.0f / 30.0f;
    static gsys::EnvView view;

    gsys::UpdateWaterSurface(surface, scene, view);
    NN_TEST_CHECK((surface.flags & gsys::EnvWaterSurface::Flag_Run) != 0);
    NN_TEST_CHECK(record.hasHeight == 0);
    NN_TEST_CHECK(record.cellX == 1 && record.cellZ == -7);   // (the camera at (1.5, 2, 1.5) looks along -z)
    gsys::WaterSurfaceBlock block;
    nn::util::CopyMemory(&block, record.block.GetCpuAddress(), sizeof(block));
    NN_TEST_NEAR(block.step, 0.25f, 1e-6f);
    NN_TEST_NEAR(block.waterDepth, 12.0f, 1e-5f);   // the child's
    NN_TEST_NEAR(block.scale, 4.0f, 1e-6f);
    NN_TEST_NEAR(block.centre.y, 3.0f, 1e-6f);
    NN_TEST_NEAR(block.delta.x, (-7.0f - 10.0f) * 16.0f, 1e-4f);

    scene.waterTimeStep = 0.0f;
    gsys::UpdateWaterSurface(surface, scene, view);
    NN_TEST_CHECK((surface.flags & gsys::EnvWaterSurface::Flag_Paused) != 0);
}

}  // namespace

int main() {
    TestScaledInstanceMatrix();
    TestWaterVolumeViewList();
    TestViewSystemSlotsEnv();
    TestWaterSurface();
    return nn::test::g_Failures == 0 ? 0 : 1;
}
