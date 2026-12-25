#include "agl/agl_Layer.h"
#include <cstring>

#include "agl/agl_OcclusionDepth.h"
#include <bit>
#include "gsys/gsys_LensFlare.h"
#include "nn/util/util_Hash.h"
#include "gsys/gsys_CameraAlpha.h"
#include "gsys/gsys_DrawList.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_InstanceDraw.h"
#include "gsys/gsys_JobRecord.h"
#include "gsys/gsys_LocalShadow.h"
#include "gsys/gsys_ModelUnit.h"
#include "gsys/gsys_ModelViews.h"
#include "gsys/gsys_Shadow.h"
#include "gsys/gsys_ShapeCull.h"
#include "nn/g3d/g3d_SkeletonObj.h"
#include "gsys/gsys_SunShadow.h"
#include "gsys/gsys_VfxCallback.h"
#include "gsys/gsys_View.h"
#include "gpu_recorder.h"
#include "test_harness.h"
#include <cstdlib>
#include "gsys/gsys_Occluder.h"

// Fakes of the engine functions the cull calls: the query blocks' report buffers (counted).
const nn::util::MatrixRowMajor4x4f& gsys::GetShadowTextureBias() {
    static const nn::util::MatrixRowMajor4x4f kIdentity = {{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}};
    return kIdentity;
}
// The run-time cast of an object whose table is not the class's: it is another class's
const void* agl::utl::CastParameterObject(const void*, const ParameterTypeId&) { return nullptr; }
// The engine functions the sun shadow's update calls: fakes
gsys::SunLight* gsys::GetSunLight(gsys::ShadowLightSource*) { return nullptr; }
void gsys::UpdateSunLightView(gsys::SunLight*, gsys::SunLightViewArgs*, u32) {}
void gsys::AllocateSunShadowTarget(gsys::SunShadowTarget*, agl::JobHolder*, s32, u32) {}
void gsys::SunShadowTarget::RefreshDescription() {}
s32 gsys::RegisterView(agl::RenderManager&, const ShadowViewDescriptor&, const void*, const NvnTextureViewObject*, const char*, u32) { return -1; }
const gsys::ShadowViewSource& gsys::GetShadowViewSource() {
    static const ShadowViewSource source;
    return source;
}
const gsys::ShadowViewSource& gsys::GetSampledViewSource() { return GetShadowViewSource(); }
const void* gsys::GetDefaultShadowView() { return nullptr; }
void gsys::RefreshDepthView(agl::TextureData*, const void*) {}
void gsys::SetShadowViewport(const ShadowViewport&, agl::JobHolder*, agl::RenderBuffer&) {}
void gsys::SetShadowScissor(const ShadowViewport&, agl::JobHolder*, agl::RenderBuffer&) {}
void gsys::SetupShadowRenderTarget(agl::RenderBuffer&, agl::JobHolder*, const ShadowViewport&, u32, u32, const f32[33]) {}
void gsys::FreeShadowBlock(agl::DynamicTexture*) {}
s32 gsys::SunShadowTarget::GetNeededLayerCount() { return 0; }
void gsys::SunShadowTarget::Release() {}
void gsys::PopShadowRenderTarget(agl::RenderTarget*, agl::JobHolder*) {}
u32 gsys::GetGraphicsSystemFlags() { return 0; }
void gsys::ShadowCascadeCallback::Invoke(ShadowCascadeArg*) const {}
void gsys::CalcCameraFrustumBounds(sead::BoundBox3f*, const LocalShadowCameraRecord&, f32, f32, f32, f32) {}
void gsys::WritePassSystemTextureTable(RmViewRecord*, u32) {}
gsys::LocalShadowTargetWords gsys::SetupLocalShadowTargets(LocalShadowTargets*, const LocalShadowEntryInputs&) { return {}; }
void gsys::SetupLocalShadowFrameBuffer(LocalShadowTargets*, const LocalShadowEntryInputs&, const LocalShadowFrameRect&) {}
void gsys::PushLocalShadowFrameBuffer(LocalShadowTargets*, agl::JobHolder*) {}
void gsys::SetLocalShadowRenderTargets(LocalShadowTargets*, agl::JobHolder*) {}
bool gsys::IsLocalShadowVfxPending() { return false; }
void gsys::DrawLocalShadowVfx(LocalShadowTargets*, agl::JobHolder*, const LocalShadowEntryInputs&, const LocalShadowFrameRect&) {}
void gsys::PopLocalShadowFrameBuffer(LocalShadowTargets*, agl::JobHolder*) {}
void gsys::DrawLocalShadowPostPass(LocalShadowManager&, agl::JobHolder*, LocalShadowTargets*, const LocalShadowEntryInputs&) {}
void gsys::ReleaseLocalShadowTargets(LocalShadowTargets*) {}
void gsys::ShadowCommandBufferSetScissor(nn::gfx::CommandBuffer&, s32, s32, u32, u32) {}
void gsys::ShadowCommandBufferSetViewport(nn::gfx::CommandBuffer&, s32, s32, u32, u32) {}
void gsys::ShadowCommandBufferSetDepthRange(nn::gfx::CommandBuffer&, f32, f32) {}
void gsys::BeginLocalShadowMap(LocalShadowLight*, agl::JobHolder*, s32) {}
void gsys::PopLocalShadowMapTarget(LocalShadowDepthTarget*, agl::JobHolder*) {}
void gsys::PublishLocalShadowMapHandle(LocalShadowLight*) {}
gsys::ResolveTargetSize gsys::BeginLocalShadowResolve(LocalShadowTargets*, agl::JobHolder*) { return {}; }
void gsys::SetLocalShadowBlendState(const agl::DrawState&, agl::JobHolder*, f32) {}
void gsys::BindLocalShadowResolveProgram(const LocalShadowResolveProgram*, agl::JobHolder*) {}
void gsys::BindLocalShadowResolveTextures(const LocalShadowResolveProgram*, LocalShadowLight*, agl::JobHolder*) {}
gsys::LocalShadowBlock* gsys::AllocLocalShadowBlock() { return nullptr; }
void gsys::DrawLocalShadowResolve(const LocalShadowResolveProgram*, LocalShadowBlock*, agl::JobHolder*) {}
void gsys::EndLocalShadowResolve(LocalShadowTargets*, agl::JobHolder*) {}
const u64* gsys::GetCameraViewUserData() { return nullptr; }
const sead::Camera& gsys::GetDefaultCamera() {
    static const sead::DirectCamera kCamera;
    return kCamera;
}
sead::Projection& gsys::GetDefaultProjection() {
    static sead::DirectProjection projection;
    return projection;
}

// agl's engine functions the linked units declare (not called here)
void agl::ShaderProgram::Activate(agl::JobHolder&) const {}
agl::TextureData* agl::AllocDynamicTexture(DynamicTextureAllocator*, agl::JobHolder&, const DynamicTextureDesc&, u32) {
    return nullptr;
}
void agl::FreeDynamicTexture(DynamicTextureAllocator*, TextureData*) {}
void agl::RenderTargetDepth::ApplyTextureData(const TextureData*, u32, u32) {}
void agl::RenderTargetColor::ApplyTextureData(const TextureData*, u32, u32) {}
void agl::ApplyViewportScissor(const Viewport&, agl::JobHolder&, const RenderBuffer&) {}
void agl::SetupRenderBuffer(const RenderBuffer&, agl::JobHolder&, const Viewport&, u32, u32, const RenderBufferClearValues&) {}
void agl::RenderBuffer::End(agl::JobHolder&) const {}
void agl::VertexArray::Bind(agl::JobHolder&) const {}
void agl::IndexStream::Draw(agl::JobHolder&) const {}
void agl::IndexStream::DrawInstanced(agl::JobHolder&, s32, s32, u32) const {}

namespace sead {
// (no heap manager in the tests: detail::AllocHeapMemory asks AlignedAlloc)
extern HeapMgr* const s_pHeapMgr;
HeapMgr* const s_pHeapMgr = nullptr;
void* AlignedAlloc(s64 alignment, usize size) { return std::aligned_alloc(static_cast<usize>(alignment), (size + 15) / 16 * 16); }
}  // namespace sead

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

void TestSmoothViewFocus() {
    gsys::FocusView views[2]{};
    views[0].direct = 10.0f;
    views[0].target = 20.0f;
    views[0].smoothed = 4.0f;
    gsys::FocusSet set{};
    set.viewCount = 2;
    set.pViews = views;
    set.smoothing = 0.5f;
    set.mode = gsys::FocusMode::kSmoothed;

    // Identity camera translated to eye = (1, 2, 3), forward -Z = (0, 0, -1)
    nn::util::MatrixRowMajor4x3f camView{};
    camView.m[0][0] = 1.0f;
    camView.m[1][1] = 1.0f;
    camView.m[2][2] = 1.0f;
    camView.m[0][3] = -1.0f;
    camView.m[1][3] = -2.0f;
    camView.m[2][3] = -3.0f;

    sead::DirectCamera camera;
    camera.setByMatrix(camView);
    camera.updateViewMatrix();
    agl::lyr::Layer owner;
    owner.pCamera = &camera;
    gsys::SmoothViewFocus(set, 0, &owner, 1.0f);
    // w = 1 - (1 - 0.5)^1 = 0.5 -> smoothed = 4 + (20 - 4) * 0.5 = 12
    NN_TEST_NEAR(views[0].smoothed, 12.0f, 1e-5f);
    NN_TEST_NEAR(views[0].focus, 12.0f, 1e-5f);
    // inv has eye = (1, 2, 3), z-axis = (0, 0, 1) -> focusPoint = (1, 2, 3 - 12) = (1, 2, -9)
    NN_TEST_NEAR(views[0].focusPoint.x, 1.0f, 1e-5f);
    NN_TEST_NEAR(views[0].focusPoint.y, 2.0f, 1e-5f);
    NN_TEST_NEAR(views[0].focusPoint.z, -9.0f, 1e-5f);
    NN_TEST_NEAR(views[0].directPoint.z, -7.0f, 1e-5f);
}

void TestSunShadowSliceAndPlanes() {
    // An orthographic camera looking down -z over x, y in -1..1 and the slice z in -1..-3 (identity view)
    nn::util::MatrixRowMajor4x3f view = {{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}}};
    nn::util::MatrixRowMajor4x4f proj = {{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, -1, -2}, {0, 0, 0, 1}}};
    nn::util::Float3 storage[12][4] = {};
    gsys::ShadowBodyPolygon polygons[12];
    gsys::ShadowBodyPolygon* items[2][6];
    for (s32 i = 0; i < 12; ++i) {
        polygons[i] = {4, 0, storage[i], 0};
        items[i / 6][i % 6] = &polygons[i];
    }
    gsys::ShadowBody body{};
    body.lists[0] = {6, 0, items[0], 0};
    body.lists[1] = {6, 0, items[1], 0};
    gsys::CalcShadowSliceBody(body, view, proj, 1.0f, 3.0f);
    NN_TEST_CHECK(body.current == 1u);
    NN_TEST_CHECK(body.lists[1].count == 6);
    NN_TEST_NEAR(body.corners[0].z, -1.0f, 1e-5f);
    NN_TEST_NEAR(body.corners[6].z, -3.0f, 1e-5f);
    NN_TEST_NEAR(body.diameter, std::sqrt(12.0f), 1e-4f);

    // The same box's cull planes (no light): six, every corner inside
    gsys::ShadowCascadePlanes planes{};
    gsys::BuildCascadePlanes(planes, view, proj, nullptr, false, -1.0f, 1.0f);
    NN_TEST_CHECK(planes.planeCount == 6);
    for (const nn::util::Float3& c : body.corners) {
        for (s32 k = 0; k < planes.planeCount; ++k) {
            const nn::util::Float4& p = planes.planes[k];
            NN_TEST_CHECK(p.x * c.x + p.y * c.y + p.z * c.z <= p.w + 1e-4f);
        }
    }
}

void TestShadowCascadeWordsAndClip() {
    nn::util::MatrixRowMajor4x4f texMtx{};
    texMtx.m[0][0] = 2.0f;
    texMtx.m[1][1] = 2.0f;
    texMtx.m[2][2] = 1.0f;
    texMtx.m[3][3] = 1.0f;
    const f32 nearSplits[5] = {0.1f, 10.0f, 30.0f, 80.0f, 200.0f};
    gsys::ShadowCascadeWordsInput win{};
    win.enabled = true;
    win.cascadeCount = 2;
    win.recordCount = 1;
    win.pTexMatrices = &texMtx;
    win.pCascadeNear = nearSplits;
    win.splitOffset = 1.0f;
    win.mapWidth = 2048;
    win.mapHeight = 1024;
    win.shadowBias = 2.0f;
    win.defaultIdentity.m[3][3] = 1.0f;
    gsys::ShadowCascadeWords words{};
    gsys::CalcShadowCascadeWords(win, words);
    NN_TEST_NEAR(words.matrices[0].m[0][0], 2.0f, 1e-6f);
    NN_TEST_NEAR(words.matrices[2].m[0][0], 0.0f, 1e-6f);
    NN_TEST_NEAR(words.splits.x, 9.0f, 1e-5f);
    NN_TEST_NEAR(words.splits.y, 29.0f, 1e-5f);
    NN_TEST_NEAR(words.texel.x, 2048.0f, 1e-5f);
    NN_TEST_NEAR(words.texel.z, 1.0f / 2048.0f, 1e-7f);
    NN_TEST_NEAR(words.bias.x, 2.0f / 2048.0f, 1e-7f);

    // Clip a unit square in z=0 against x <= 0.5
    nn::util::Float3 inVerts[4] = {{0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 0.0f}, {0.0f, 1.0f, 0.0f}};
    nn::util::Float3 outVerts[8]{}, cutVerts[4]{};
    gsys::ShadowBodyPolygon inPoly{4, 0, inVerts, 4};
    gsys::ShadowBodyPolygon outPoly{8, 0, outVerts, 0};
    gsys::ShadowBodyPolygon cutPoly{4, 0, cutVerts, 0};
    gsys::ClipShadowPolygon(outPoly, cutPoly, inPoly, {1.0f, 0.0f, 0.0f, 0.5f});
    NN_TEST_CHECK(outPoly.count == 4);
    NN_TEST_CHECK(cutPoly.count == 2);
    NN_TEST_NEAR(cutVerts[0].x, 0.5f, 1e-5f);
    NN_TEST_NEAR(cutVerts[1].x, 0.5f, 1e-5f);
}

void TestSubmeshRunsAndWorldBoxes() {
    // 1 LOD with 3 submeshes (local boxes: 3 submesh boxes + 1 trailing/LOD box)
    gsys::LodMesh lods[1];
    lods[0].submeshCount = 3;
    const gsys::ShapeLocalBox localBoxes[4] = {
        {{0.0f, 0.0f, -10.0f}, {0.5f, 0.5f, 0.5f}},
        {{20.0f, 0.0f, -10.0f}, {0.5f, 0.5f, 0.5f}},
        {{0.0f, 0.0f, -3.0f}, {0.5f, 0.5f, 0.5f}},
        {{0.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 1.0f}},
    };
    nn::g3d::ResShape desc{};
    desc.pMeshArray = lods;
    desc.pSubMeshBounds = localBoxes;
    desc.meshCount = 1;

    // Column-major identity with +1.0 X translation
    const f32 mtx[16] = {
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        1.0f, 0.0f, 0.0f, 1.0f,
    };
    sead::CullBox worldBoxes[3] = {};
    gsys::UpdateSubmeshWorldBoxes(worldBoxes, desc, mtx, 0);
    NN_TEST_NEAR(worldBoxes[0].min.x, 0.5f, 1e-5f);
    NN_TEST_NEAR(worldBoxes[0].max.x, 1.5f, 1e-5f);
    NN_TEST_NEAR(worldBoxes[1].min.x, 20.5f, 1e-5f);

    const gsys::MeshSubmesh subs[3] = {
        {0u, 6},
        {12u, 6},
        {24u, 9},
    };
    gsys::LodMesh mesh{};
    mesh.pSubmeshes = subs;
    mesh.indexFormat = nn::gfx::IndexFormat_Uint16;
    mesh.submeshCount = 3;

    nn::g3d::ResShape fshp{};
    fshp.pMeshArray = &mesh;
    fshp.meshCount = 1;

    nn::g3d::ShapeObj entry{};
    entry.SetResource(&fshp);
    entry.SetWorldBoxes(worldBoxes);

    // Volume containing x in [-5, 5], y in [-5, 5], z in [-15, 0]
    sead::CameraVolume vol{};
    vol.min = {-5.0f, -5.0f, -15.0f, 0.0f};
    vol.max = {5.0f, 5.0f, 0.0f, 1.0f};
    vol.testBox = 1;
    vol.planeCount = 0;

    // Submesh 0 and 2 visible, submesh 1 outside -> 2 runs: [0,1) and [2,3)
    gsys::SubmeshRun runs[4] = {};
    NN_TEST_CHECK(gsys::BuildSubmeshRuns(runs, entry, 0, 0, nullptr, vol));
    NN_TEST_CHECK(runs[0].first == 0 && runs[0].count == 1 && runs[0].lod == 0);
    NN_TEST_CHECK(runs[1].first == 2 && runs[1].count == 1 && runs[1].lod == 0);
    NN_TEST_CHECK(runs[2].count == 0);

    // DrawVisibleSubmeshRuns sums triangles of submesh 0 (6 indices = 2 tris) and submesh 2 (9 indices = 3 tris)
    const s32 tris = gsys::DrawVisibleSubmeshRuns(nullptr, vol, entry, 0);
    NN_TEST_CHECK(tris == 5);

    // With occluder at depth 5.0: submesh 0 (z ~ -10) is occluded, submesh 2 (z ~ -3) remains visible
    gsys::GridCell cells[4] = {};
    for (auto& c : cells) c.depth = 5.0f;
    gsys::GridOccluder occ{};
    occ.currentProj.nx = 2;
    occ.currentProj.ny = 2;
    occ.currentProj.nearZ = 0.1f;
    occ.currentProj.nxMinus1 = 1;
    occ.currentProj.nyMinus1 = 1;
    occ.currentProj.scaleX = 1.0f;
    occ.currentProj.scaleY = 1.0f;
    occ.currentProj.offsetX = 1.0f;
    occ.currentProj.offsetY = 1.0f;
    occ.pCells = cells;
    occ.minDepth = 0.5f;
    occ.topLevel = 0xffu;
    occ.current.view.m[0][0] = 1.0f;
    occ.current.view.m[1][1] = 1.0f;
    occ.current.view.m[2][2] = 1.0f;

    NN_TEST_CHECK(gsys::BuildSubmeshRuns(runs, entry, 0, gsys::SubmeshPathFlag::kOccluder, &occ, vol));
    NN_TEST_CHECK(runs[0].first == 2 && runs[0].count == 1 && runs[0].lod == 0);
    NN_TEST_CHECK(runs[1].count == 0);

    // Direct IsOccluderBoxOccluded check for both inline and 8-corner paths
    sead::CullBox behind = {{-0.5f, -0.5f, -12.0f, 0.0f}, {0.5f, 0.5f, -10.0f, 0.0f}};
    sead::CullBox inFront = {{-0.5f, -0.5f, -4.0f, 0.0f}, {0.5f, 0.5f, -2.0f, 0.0f}};
    sead::CullBox nearSkip = {{-0.5f, -0.5f, -0.4f, 0.0f}, {0.5f, 0.5f, -0.2f, 0.0f}};
    occ.cornerPoints = 0;
    NN_TEST_CHECK(gsys::IsOccluderBoxOccluded(occ, behind));
    NN_TEST_CHECK(!gsys::IsOccluderBoxOccluded(occ, inFront));
    NN_TEST_CHECK(!gsys::IsOccluderBoxOccluded(occ, nearSkip));
    occ.cornerPoints = 1;
    NN_TEST_CHECK(gsys::IsOccluderBoxOccluded(occ, behind));
    NN_TEST_CHECK(!gsys::IsOccluderBoxOccluded(occ, inFront));
    NN_TEST_CHECK(!gsys::IsOccluderBoxOccluded(occ, nearSkip));
}

void TestJobRecordHelpers() {
    auto fbits = [](f32 v) {
        u32 u = 0;
        std::memcpy(&u, &v, sizeof(u));
        return u;
    };
    gsys::JobContext ctx{};
    gsys::JobPassView pview{};
    pview.occluderIndexThreshold = 12;
    gsys::JobPass pass{};
    pass.viewSlot = 1;
    pass.cameraCount = 1;
    pass.pCameras = &pview;
    gsys::RenderPassKey key;
    key.viewIndex = 0;
    key.passByte = 4;
    key.tableIndex = -1;
    key.slotOverride = -1;
    key.scissor[2] = 1280.0f;
    key.scissor[3] = 720.0f;
    gsys::ArenaSlot slots[2]{};
    gsys::JobContextInputs in{};
    in.job = reinterpret_cast<agl::DrawHolder*>(0xdeadbeefu);
    in.pSlots = slots;
    in.coreIndex = 0;

    (void)gsys::SetupJobContext(ctx, pass, key, in);
    NN_TEST_CHECK(ctx.job == reinterpret_cast<agl::DrawHolder*>(0xdeadbeefu));
    NN_TEST_CHECK(ctx.viewIndex == 0u);
    NN_TEST_CHECK(ctx.passByte == 4u);
    NN_TEST_CHECK(ctx.rectArea == 1280u * 720u);
    NN_TEST_CHECK(ctx.occluderIndexThreshold == 12);

    gsys::JobDrawContext dctx{};
    gsys::CopyDrawContextValues(dctx, ctx);
    NN_TEST_CHECK(dctx.viewIndex == 0u);
    NN_TEST_CHECK(dctx.passByte == 4u);
    NN_TEST_CHECK(dctx.occluderIndexThreshold == 12);

    // SelectMaterialBindEntry returns nullptr when item has no entry for pass slot
    u32 viewBases[2] = {0, 0};
    gsys::JobViewBlockList* blockLists[2] = {nullptr, nullptr};
    gsys::JobDrawModel model{};
    model.pViewBlockBases = viewBases;
    model.ppViewBlockLists = blockLists;
    struct CountingItem final : gsys::JobShapeItem {
        mutable int drawCalls = 0;
        void Draw(gsys::JobDrawContext&, u32, u32) const override { drawCalls += 1; }
    } item{};
    item.pModel = &model;
    item.slotEntry[4] = -1;
    NN_TEST_CHECK(gsys::SelectMaterialBindEntry(dctx, item) == nullptr);

    // RunInlineRecordLoop filters by itemMask and draws the matching records' items
    gsys::JobQueueRecord r0{};
    r0.passMask = 0x2u;
    r0.pItem = &item;
    gsys::JobQueueRecord r1{};
    r1.passMask = 0x4u;
    r1.pItem = &item;
    const gsys::JobQueueRecord* recs[2] = {&r0, &r1};
    gsys::RunInlineRecordLoop(dctx, recs, 0, 2, 0x4u, 0u);
    NN_TEST_CHECK(item.drawCalls == 1);
}

void TestInstanceDrawHelpers() {
    gsys::JobShapeItem item{};
    item.pathFlags = 0x3u;
    gsys::JobRenderPass rpass{};
    gsys::JobDrawContext dctx{};
    dctx.pPass = &rpass;
    dctx.viewIndex = 0;
    const u32 idx0 = gsys::ComputeDrawerIndex(item, dctx, 0u);
    const u32 idx1 = gsys::ComputeDrawerIndex(item, dctx, 0x100u);
    NN_TEST_CHECK(idx0 < 512u);
    NN_TEST_CHECK(idx1 < 512u);

    // an instance's uniform block binds its element: SetConstantBuffer with the expected address and size
    struct TestBlock final : agl::UniformBlock {};
    TestBlock ubo{};
    ubo.SetSize(0x80u);
    ubo.SetElementCount(4);
    ubo.SetCopies(0x01u);
    ubo.SetBaseAddress(0x10000u);
    NvnCommandBufferObject nvnCommandBuffer{};
    nn::gfx::CommandBuffer cmd(&nvnCommandBuffer);
    nn::test::gpu::Reset();
    ubo.Bind(&cmd, 0xffffff05u, 2);
    NN_TEST_CHECK(nn::test::gpu::Count("bind_uniform_buffer") == 1);
    const nn::test::gpu::Call& bind = nn::test::gpu::Last("bind_uniform_buffer");   // (stage, slot, address, size)
    NN_TEST_CHECK(bind.args[1] == 5 && bind.args[2] == 0x10200u && bind.args[3] == 0x80u);
}

void TestModelViewsHelpers() {
    // the world planes and box: unit cube [-1, 1]^3 bounded by 6 outward-pointing planes (dot(n, p) + d <= 0 inside)
    static sead::Frustum c{};
    c.worldPlanes[0] = { 1.0f, 0.0f, 0.0f, -1.0f};  // x - 1 <= 0
    c.worldPlanes[1] = {-1.0f, 0.0f, 0.0f, -1.0f};  // -x - 1 <= 0
    c.worldPlanes[2] = {0.0f,  1.0f, 0.0f, -1.0f};  // y - 1 <= 0
    c.worldPlanes[3] = {0.0f, -1.0f, 0.0f, -1.0f};  // -y - 1 <= 0
    c.worldPlanes[4] = {0.0f, 0.0f,  1.0f, -1.0f};  // z - 1 <= 0
    c.worldPlanes[5] = {0.0f, 0.0f, -1.0f, -1.0f};  // -z - 1 <= 0
    c.worldBox.min = {-1.0f, -1.0f, -1.0f};
    c.worldBox.max = { 1.0f,  1.0f,  1.0f};

    const f32 insideMin[3] = {-0.5f, -0.5f, -0.5f};
    const f32 insideMax[3] = {0.5f, 0.5f, 0.5f};
    const f32 outsideMin[3] = {2.0f, 2.0f, 2.0f};
    const f32 outsideMax[3] = {3.0f, 3.0f, 3.0f};
    NN_TEST_CHECK(gsys::TestCameraAabb(c, insideMin, insideMax));
    NN_TEST_CHECK(!gsys::TestCameraAabb(c, outsideMin, outsideMax));
    NN_TEST_CHECK(gsys::TestCameraAabb5(c, insideMin, insideMax) != 0u);
    NN_TEST_CHECK(gsys::TestCameraAabb5(c, outsideMin, outsideMax) == 0u);

    // CubeFaceCamera sphere test (outward-pointing 90-deg frustum side planes around -Z)
    gsys::CubeFaceCamera face{};
    face.nearZ = 1.0f;
    face.farZ = 10.0f;
    face.view44.m[0][0] = 1.0f;
    face.view44.m[1][1] = 1.0f;
    face.view44.m[2][2] = 1.0f;
    face.sidePlanes[0].x =  1.0f; face.sidePlanes[0].z = 1.0f;
    face.sidePlanes[1].x = -1.0f; face.sidePlanes[1].z = 1.0f;
    face.sidePlanes[2].y =  1.0f; face.sidePlanes[2].z = 1.0f;
    face.sidePlanes[3].y = -1.0f; face.sidePlanes[3].z = 1.0f;
    const f32 spIn[4] = {0.0f, 0.0f, -5.0f, 0.5f};
    const f32 spFar[4] = {0.0f, 0.0f, -20.0f, 0.5f};
    NN_TEST_CHECK(gsys::TestCubeFaceSphere(face, spIn));
    NN_TEST_CHECK(!gsys::TestCubeFaceSphere(face, spFar));
}

void TestShapeCullHelpers() {
    // MergeShapeSphere
    gsys::ShapeSphere a{{0.0f, 0.0f, 0.0f, 0.0f}, 1.0f, {}};
    gsys::ShapeSphere b{{4.0f, 0.0f, 0.0f, 0.0f}, 1.0f, {}};
    gsys::ShapeSphere m{};
    gsys::MergeShapeSphere(m, a, b);
    NN_TEST_NEAR(m.center[0], 2.0f, 1e-5f);
    NN_TEST_NEAR(m.radius, 3.0f, 1e-5f);

    // UpdateShapeWorldSphere (4x4 column-major rigid identity + translation (3, 4, 5))
    const nn::util::Float4 localSphere{1.0f, 0.0f, 0.0f, 2.0f};
    nn::g3d::ResShape res{};
    res.pSphereArray = &localSphere;
    res.skinBoneIndexCount = 1;
    gsys::ShapeSphere worldSphere{};
    nn::g3d::ShapeObj entry{};
    entry.SetResource(&res);
    entry.SetWorldSphere(&worldSphere);
    const nn::util::MatrixColumnMajor4x3f mtx{{{1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f, 0.0f}, {3.0f, 4.0f, 5.0f, 1.0f}}};
    nn::g3d::SkeletonObj skeleton;
    skeleton.Initialize(nullptr, &mtx);
    gsys::UpdateShapeWorldSphere(entry, skeleton);
    NN_TEST_NEAR(worldSphere.center[0], 4.0f, 1e-5f);
    NN_TEST_NEAR(worldSphere.center[1], 4.0f, 1e-5f);
    NN_TEST_NEAR(worldSphere.center[2], 5.0f, 1e-5f);
    NN_TEST_NEAR(worldSphere.radius, 2.0f, 1e-5f);

    // ShapeItemOfGame::GetPassWordOwn (the default reads the program slot k's pass word)
    static gsys::ShapeResource s_Shape{};
    s_Shape.slots[2].passWord = 0x12345678u;
    gsys::ShapeListItem si{};
    si.pShape = &s_Shape;
    NN_TEST_CHECK(si.GetPassWordOwn(2) == 0x12345678u);
}

void TestDegree() {
    using agl::utl::Degree;
    static_assert(!__is_convertible_to(f32, Degree));
    const f32 radians = Degree(1.0f);
    NN_TEST_CHECK(__builtin_bit_cast(u32, radians) == 0x3c8efa36u);   // the game's factor
    NN_TEST_CHECK(Degree(-37.5f).GetDegrees() == -37.5f);
    NN_TEST_CHECK(f32(Degree{}) == 0.0f);
}

/// A WaterFogParam as the game's loader leaves it: its values and own bytes written at their places
struct FogBytes {
    alignas(8) u8 bytes[sizeof(game::gfx::WaterFogParam)] = {};
    agl::utl::ParameterNodeLink link;

    template <typename T>
    void Write(usize at, T value) { std::memcpy(bytes + at, &value, sizeof(value)); }
    void SetParent(const FogBytes& parent) {
        link = {.pObject = &parent, .generation = 7};
        Write<u64>(0x10, 1);
        Write(0x18, &link);
        Write<u32>(0x20, 7);
    }
    void SetsFarDensity(u8 own) { Write(0x98, own); }
    const game::gfx::WaterFogParam& Fog() const { return *reinterpret_cast<const game::gfx::WaterFogParam*>(bytes); }
};

/// A settings value is that of the first object of the chain that sets it, else the last's: what the game's getter
/// (f_831d9500) gives for the same objects under `re emu`.
void TestSettingsParents() {
    FogBytes own, parent, root;
    f32 density = 1.0f;
    for (FogBytes* pObject : {&own, &parent, &root}) {
        pObject->Write<const void*>(0x00, &density);   // (one class: one table of virtual functions)
        pObject->Write(0x5c, density++);
    }
    NN_TEST_CHECK(own.Fog().FarDensity() == 1.0f);   // no parent, set nowhere
    own.SetParent(parent);
    parent.SetParent(root);
    NN_TEST_CHECK(own.Fog().FarDensity() == 3.0f);   // set nowhere: the last's
    root.SetsFarDensity(1);
    NN_TEST_CHECK(own.Fog().FarDensity() == 3.0f);
    parent.SetsFarDensity(1);
    NN_TEST_CHECK(own.Fog().FarDensity() == 2.0f);
    NN_TEST_CHECK(own.Fog().NearDensity() == 0.0f);
    own.SetsFarDensity(2);   // (another bit)
    NN_TEST_CHECK(own.Fog().FarDensity() == 2.0f);
    own.SetsFarDensity(1);
    NN_TEST_CHECK(own.Fog().FarDensity() == 1.0f);
    own.SetsFarDensity(0);
    NN_TEST_CHECK(own.Fog().FarDensity() == 2.0f);
    own.link.generation = 6;   // an old link is none
    NN_TEST_CHECK(own.Fog().FarDensity() == 1.0f);
    own.link.generation = 7;
    parent.Write<const void*>(0x00, &parent);   // nor is an object of another class
    NN_TEST_CHECK(own.Fog().FarDensity() == 1.0f);
}

/// The points of the lens flares' occlusion, and a uniform block's layout of every member type: the bytes the game's
/// functions (lens_flare_points_write, ubo_object_init, ubo_object_add_member) write under `re emu`
void TestLensFlarePoints() {
    using Points = gsys::LensFlareOcclusion::Points;
    struct Case {
        f32 angle;
        s32 count, turns;
        u32 scaleBits, hash;
    };
    constexpr Case kCases[] = {{2.35619449f, 0x100, 8, 0x3b53f0f8, 0x9332d06d}, {0.1f, 16, 4, 0x3db7e9e3, 0x5780a852},
                               {2.399963f, 0x100, 8, 0x3b49326e, 0x78d6b1fb}};
    for (const Case& test : kCases) {
        Points::Vertex points[0x100];
        for (s32 i = 0; i < test.count; ++i) points[i] = Points::MakePoint(test.angle, i, test.count, test.turns);
        NN_TEST_CHECK(nn::util::CalculateCrc32(points, static_cast<usize>(test.count) * sizeof(points[0])) == test.hash);
        const f32 scale = 1.0f / Points::SumWeights(test.angle, test.count * test.turns);
        NN_TEST_CHECK(std::bit_cast<u32>(scale) == test.scaleBits);
    }
}

void TestUniformBlockLayout() {
    using MemberType = agl::UniformBlockMemberType;
    for (const bool isPacked : {false, true}) {
        agl::UniformBlock block;
        block.SetLayoutFlags(isPacked ? agl::UniformBlock::LayoutFlag_Std430 : 0);
        block.Declare(44, nullptr);
        auto* pMembers = const_cast<agl::UniformBlockMember*>(block.GetLayout()->pMembers);
        std::memset(static_cast<void*>(pMembers), 0, 44 * sizeof(agl::UniformBlockMember));
        for (u8 type = 0; type < 20; ++type) {
            block.AddMember(static_cast<MemberType>(type), 1);
            block.AddMember(static_cast<MemberType>(type), 3);
        }
        block.AddMember(MemberType::Raw, 1, 0x30, 4);
        block.AddMember(MemberType::Raw, 5, 0x24, 0x10);
        block.AddMember(MemberType::Raw, 2, 0x1c, 0x100);
        block.AddMember(MemberType::Raw, 1, 8, 2);
        NN_TEST_CHECK(block.GetLayout()->memberCount == 44 && block.GetSize() == 0x40);
        NN_TEST_CHECK(nn::util::CalculateCrc32(pMembers, 44 * sizeof(agl::UniformBlockMember)) == (isPacked ? 0x43c2b75du : 0xc9da8e8eu));
    }
}

}  // namespace

int main() {
    TestLensFlarePoints();
    TestUniformBlockLayout();
    TestDegree();
    TestSettingsParents();
    TestRunListAndParamSize();
    TestSmoothViewFocus();
    TestShadowCascadeWordsAndClip();
    TestSunShadowSliceAndPlanes();
    TestSubmeshRunsAndWorldBoxes();
    TestJobRecordHelpers();
    TestInstanceDrawHelpers();
    TestModelViewsHelpers();
    TestShapeCullHelpers();
    return nn::test::g_Failures == 0 ? 0 : 1;
}
