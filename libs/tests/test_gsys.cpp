#include <cstring>

#include "agl/agl_OcclusionDepth.h"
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
#include "gsys/gsys_SunShadow.h"
#include "gsys/gsys_VfxCallback.h"
#include "gsys/gsys_View.h"
#include "test_harness.h"
#include <cstdlib>
#include "gsys/gsys_Occluder.h"

// The occluder's projection modes 1 / 2 (declared, not ported): the tests' occluders project in perspective
namespace gsys {
void CalcOccluderRectMode1(const GridProjSetup&, OccluderRect&, const f32[3]) { std::abort(); }
void CalcOccluderRectMode2(const GridProjSetup&, OccluderRect&, const f32[3], const f32[3]) { std::abort(); }
}  // namespace gsys

// Fakes of the engine functions the cull calls: the query blocks' report buffers (counted).
// The engine global gsys_SunShadow.cpp reads (the -1..1 depth range)
u32 gsys::GetGraphicsDepthMode() {
    return 0;
}
const nn::util::MatrixRowMajor4x4f& gsys::GetShadowTextureBias() {
    static const nn::util::MatrixRowMajor4x4f kIdentity = {{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}};
    return kIdentity;
}
// The engine functions the sun shadow's update calls: fakes
gsys::SunLight* gsys::GetSunLight(gsys::ShadowLightSource*) { return nullptr; }
void gsys::UpdateSunLightView(gsys::SunLight*, gsys::SunLightViewArgs*, u32) {}
void gsys::AllocateSunShadowTarget(gsys::SunShadowTarget*, const void*, s32, u32) {}
void gsys::SunShadowTarget::RefreshDescription() {}
void nn::os::LockMutex(MutexType*) {}
void nn::os::UnlockMutex(MutexType*) {}
s32 gsys::TextureViewManager::RegisterView(const ShadowViewDescriptor&, const void*, const void*, const char*, u32) { return -1; }
gsys::TextureViewManager& gsys::GetTextureViewManager() {
    static TextureViewManager manager;
    return manager;
}
const gsys::ShadowViewSource& gsys::GetShadowViewSource() {
    static const ShadowViewSource source;
    return source;
}
const void* gsys::GetDefaultShadowView() { return nullptr; }
void gsys::RefreshDepthView(ShadowDepthViewInfo*, const void*) {}
s32 gsys::GetDeviceRotation() { return 0; }
void gsys::SetShadowViewport(const ShadowViewport&, agl::JobHolder*, void*) {}
void gsys::SetShadowScissor(const ShadowViewport&, agl::JobHolder*, void*) {}
void gsys::SetupShadowRenderTarget(void*, agl::JobHolder*, const ShadowViewport&, u32, u32, const f32[33]) {}
void gsys::FreeShadowBlock(void*) {}
s32 gsys::SunShadowTarget::GetNeededLayerCount() { return 0; }
void gsys::SunShadowTarget::Release() {}
void gsys::PopShadowRenderTarget(agl::RenderTarget*, agl::JobHolder*) {}
u32 gsys::GetGraphicsSystemFlags() { return 0; }
void gsys::ShadowCascadeCallback::Invoke(ShadowCascadeArg*) const {}
void gsys::CalcCameraFrustumBounds(sead::BoundBox3f*, const LocalShadowCameraRecord&, f32, f32, f32, f32) {}
void gsys::WritePassSystemTextureTable(KeyDrawPass*, u32) {}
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
void gsys::SetLocalShadowBlendState(const ResolveBlendState&, agl::JobHolder*, f32) {}
void gsys::BindLocalShadowResolveProgram(const LocalShadowResolveProgram*, agl::JobHolder*) {}
void gsys::BindLocalShadowResolveTextures(const LocalShadowResolveProgram*, LocalShadowLight*, agl::JobHolder*) {}
gsys::LocalShadowBlock* gsys::AllocLocalShadowBlock() { return nullptr; }
void gsys::DrawLocalShadowResolve(const LocalShadowResolveProgram*, LocalShadowBlock*, agl::JobHolder*) {}
void gsys::EndLocalShadowResolve(LocalShadowTargets*, agl::JobHolder*) {}
gsys::ShadowShaderVariations& gsys::GetVsmShaderVariations() {
    static ShadowShaderVariations variations;
    return variations;
}
s32 gsys::GetShadowTextureLayerCount(const ShadowDepthArray&) { return 0; }
void gsys::AllocateShadowTexture(void**, agl::JobHolder*, u8, const ShadowTextureDesc&) {}
void gsys::CreateShadowTextureView(void*, void*) {}
void* gsys::AllocateShadowTemporary(agl::JobHolder*, const ShadowTextureDesc&, u32) { return nullptr; }
void gsys::FreeShadowTemporary(void*) {}
void gsys::SetVsmDrawState(agl::JobHolder*) {}
void gsys::SetShadowViewportScissor(const ShadowViewport&, agl::JobHolder*, const ShadowFramebufferSize&) {}
void gsys::BindFullscreenQuad(agl::JobHolder*) {}
void gsys::BindShaderProgram(ShadowShaderProgram&, agl::JobHolder*) {}
void gsys::SetupShaderProgram(ShadowShaderProgram&) {}
void gsys::SetShaderUniform(const ShadowShaderUniform&, agl::JobHolder*, u32, const f32*) {}
void gsys::CommitShaderProgram(ShadowShaderProgram&, agl::JobHolder*) {}
void gsys::BindShaderTexture(ShadowShaderProgram&, agl::JobHolder*, u32, const ShadowSamplerTexture&) {}
void gsys::BeginShadowColorTarget(ShadowColorTargetView&, agl::JobHolder*, const ShadowFramebufferSize&, const ShadowViewport&) {}
void gsys::DrawFullscreenQuad(agl::JobHolder*) {}
void gsys::EndShadowColorTarget(const ShadowFramebufferSize&, agl::JobHolder*) {}
void gsys::ShadowTextureBarrier(const void*, agl::JobHolder*, u64) {}
void gsys::SunShadowTarget::FinishVarianceShadowMap() {}
void gsys::UpdateCameraView(SunShadowViewElement&, u32, const nn::util::MatrixRowMajor4x3f&, sead::Projection&,
                            const nn::util::MatrixRowMajor4x3f&, const void*) {}
const void* gsys::GetCameraViewUserData() { return nullptr; }
const sead::Camera& gsys::GetDefaultCamera() {
    static const sead::DirectCamera kCamera;
    return kCamera;
}
sead::Projection& gsys::GetDefaultProjection() {
    static sead::DirectProjection projection;
    return projection;
}
// The sun shadow's cull class functions (SunShadow::SetupCascades takes their addresses): fakes
u32 gsys::SunShadow::TestBoxPlanes(const ShadowBox&, u32, u32) const { return 0; }
u32 gsys::SunShadow::TestSpherePlanes(const nn::util::Float4&, u32, u32) const { return 0; }
u32 gsys::SunShadow::TestBoxBounds(const ShadowBox&, u32, u32) const { return 0; }
u32 gsys::SunShadow::TestSphereBounds(const nn::util::Float4&, u32, u32) const { return 0; }
u32 gsys::SunShadow::TestBoxLightFit(const ShadowBox&, u32, u32) const { return 0; }
u32 gsys::SunShadow::TestSphereLightFit(const nn::util::Float4&, u32, u32) const { return 0; }
u32 gsys::SunShadow::TestBoxRecordBounds(const ShadowBox&, u32, u32) const { return 0; }
u32 gsys::SunShadow::TestSphereRecordBounds(const nn::util::Float4&, u32, u32) const { return 0; }
u32 gsys::SunShadow::TestBoxAll(const ShadowBox&, u32, u32) const { return 0; }
u32 gsys::SunShadow::TestSphereAll(const nn::util::Float4&, u32, u32) const { return 0; }

namespace {
int g_QueryBufferInits = 0;
}  // namespace
void gsys::FinalizeQueryBuffer(gsys::QueryBlock&) {}
void gsys::InitializeQueryBuffer(gsys::QueryBlock&, u64, const agl::detail::MemoryPool*, u64, u32) { ++g_QueryBufferInits; }

// agl's engine functions the linked units declare (not called here)
const agl::ShaderProgram* agl::GetSystemShaderProgram(s32) {
    return nullptr;
}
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
void agl::OcclusionDepthCallback::Invoke(const OcclusionDepthCallbackArg&) {}
agl::DrawState::DrawState() {}
void agl::DrawState::Apply(agl::JobHolder&) const {}
void agl::VertexArray::Bind(agl::JobHolder&) const {}
void agl::IndexStream::Draw(agl::JobHolder&) const {}
void agl::IndexStream::DrawInstanced(agl::JobHolder&, s32, s32, u32) const {}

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
    set.mode = static_cast<u8>(gsys::FocusMode::kSmoothed);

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
    gsys::ShadowCameraHolder owner;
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

void TestCameraAlphaPlan() {
    gsys::CameraAlphaInput in{};
    in.flags = gsys::CameraAlphaFlag::kDrawBit;
    in.depthCount = 2u;
    in.colourCount = 3u;
    in.width = 80u;
    in.height = 45u;
    in.barrierFlags = 2u;
    const gsys::CameraAlphaPlan plan = gsys::BuildCameraAlphaPlan(in);
    NN_TEST_CHECK(plan.runDraws);
    NN_TEST_CHECK(plan.targetWidth == 80u && plan.targetHeight == 45u);
    NN_TEST_CHECK(plan.barrierBits == 0x112u);
    NN_TEST_CHECK(plan.depthPassState.depthWrite && plan.depthPassState.cullMode == 2u);
    NN_TEST_CHECK(!plan.colourPassState.depthWrite && plan.colourPassState.cullMode == 0u && plan.colourPassState.colorWriteMask == 0xeu);

    in.colourCount = 0u;
    NN_TEST_CHECK(!gsys::BuildCameraAlphaPlan(in).runDraws);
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
            const f32* p = planes.planes[k];
            NN_TEST_CHECK(p[0] * c.x + p[1] * c.y + p[2] * c.z <= p[3] + 1e-4f);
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
    const gsys::ShapeLodBoxes lods[1] = {{3}};
    const gsys::ShapeLocalBox localBoxes[4] = {
        {{0.0f, 0.0f, -10.0f}, {0.5f, 0.5f, 0.5f}},
        {{20.0f, 0.0f, -10.0f}, {0.5f, 0.5f, 0.5f}},
        {{0.0f, 0.0f, -3.0f}, {0.5f, 0.5f, 0.5f}},
        {{0.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 1.0f}},
    };
    gsys::ShapeWorldBoxesDesc desc{};
    desc.pLods = lods;
    desc.pLocalBoxes = localBoxes;
    desc.lodCount = 1;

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

    gsys::ShapeFshpDesc fshp{};
    fshp.pLodMeshes = &mesh;
    fshp.lodCount = 1;

    gsys::ShapeCullEntry entry{};
    entry.pFshp = &fshp;
    entry.pWorldBoxes = worldBoxes;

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
    pass.viewCount = 1;
    pass.pViews = &pview;
    gsys::JobKey key{};
    key.viewIndex = 0;
    key.passByte = 4;
    key.rect[2] = fbits(1280.0f);
    key.rect[3] = fbits(720.0f);
    gsys::ArenaSlot slots[2]{};
    gsys::JobContextInputs in{};
    in.job = 0xdeadbeefu;
    in.pSlots = slots;
    in.coreIndex = 0;

    (void)gsys::SetupJobContext(ctx, pass, key, in);
    NN_TEST_CHECK(ctx.job == 0xdeadbeefu);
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
    struct TestCmdBackend final : nn::gfx::CommandBufferBackend {
        u64 addr = 0;
        usize size = 0;
        s32 loc = -1;
        int calls = 0;
        void BindBlendState(void*, const nn::gfx::BlendTargetState*) override {}
        void BindChannelMaskState(void*, const void*) override {}
        void BindColorState(void*, const void*) override {}
        void SetBlendColor(void*, const f32[4]) override {}
        void BindDepthStencilState(void*, const void*) override {}
        void SetStencilValueMask(void*, u32, u32) override {}
        void SetStencilMask(void*, u32, u32) override {}
        void SetStencilRef(void*, u32, u32) override {}
        void SetDepthBounds(void*, bool, f32, f32) override {}
        void BindPolygonState(void*, const void*) override {}
        void SetPolygonOffsetClamp(void*, f32, f32, f32) override {}
        void BindMultisampleState(void*, const void*) override {}
        void SetSampleMask(void*, u32) override {}
        void SetDepthClamp(void*, bool) override {}
        void SetRasterizerDiscard(void*, bool) override {}
        void SetConservativeRasterEnable(void*, bool) override {}
        void BindProgram(void*, const void*, u32) override {}
        void BindVertexAttribState(void*, s32, const void*) override {}
        void BindVertexStreamState(void*, s32, const void*) override {}
        void BindVertexBuffer(void*, s32, u64, usize) override {}
        void BindUniformBuffer(void*, u32, s32 slot, u64 a, usize s) override {
            loc = slot;
            addr = a;
            size = s;
            calls += 1;
        }
        void BindStorageBuffer(void*, u32, s32, u64, usize) override {}
        u64 GetTextureHandle(void*, u32, u32) override { return 0; }
        void BindTexture(void*, u32, s32, u64) override {}
        void DrawElementsInstanced(void*, u32, u32, u64, s32, s32, s32, s32) override {}
    } backend{};
    nn::gfx::CommandBuffer cmd{};
    cmd.SetBackend(&backend);
    ubo.Bind(&cmd, 0xffffff05u, 2);
    NN_TEST_CHECK(backend.calls == 1);
    NN_TEST_CHECK(backend.loc == 5);
    NN_TEST_CHECK(backend.addr == 0x10200u);
    NN_TEST_CHECK(backend.size == 0x80u);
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
    f32 localSphere[4] = {1.0f, 0.0f, 0.0f, 2.0f};
    gsys::ShapeWorldResource res{};
    res.pLocalSpheres = localSphere;
    res.rigidMatrix = 0;
    res.sphereCount = 1;
    res.skinned = 0;
    res.lodCount = 0;
    gsys::ShapeSphere worldSphere{};
    gsys::ShapeWorldEntry entry{};
    entry.pResource = &res;
    entry.pWorldSphere = &worldSphere;
    const f32 mtx[16] = {
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        3.0f, 4.0f, 5.0f, 1.0f,
    };
    gsys::MatrixBuffer mb{mtx};
    gsys::UpdateShapeWorldSphere(entry, mb);
    NN_TEST_NEAR(worldSphere.center[0], 4.0f, 1e-5f);
    NN_TEST_NEAR(worldSphere.center[1], 4.0f, 1e-5f);
    NN_TEST_NEAR(worldSphere.center[2], 5.0f, 1e-5f);
    NN_TEST_NEAR(worldSphere.radius, 2.0f, 1e-5f);

    // ShapeListItem::GetPassWord (the default reads passWords[k])
    gsys::ItemSlots slots{};
    slots.passWords[2] = 0x12345678u;
    gsys::ShapeListItem si{};
    si.pSlots = &slots;
    NN_TEST_CHECK(si.GetPassWord(2) == 0x12345678u);
}

}  // namespace

int main() {
    TestRunListAndParamSize();
    TestSmoothViewFocus();
    TestCameraAlphaPlan();
    TestShadowCascadeWordsAndClip();
    TestSunShadowSliceAndPlanes();
    TestSubmeshRunsAndWorldBoxes();
    TestJobRecordHelpers();
    TestInstanceDrawHelpers();
    TestModelViewsHelpers();
    TestShapeCullHelpers();
    return nn::test::g_Failures == 0 ? 0 : 1;
}
