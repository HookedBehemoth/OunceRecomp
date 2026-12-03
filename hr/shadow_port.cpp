// The sun shadow's cascade records on libs (shadow_port.h).
#include "shadow_port.h"
#include "engine/engine_Calls.h"
#include "stand_in.h"

#include <cmath>
#include <cstring>
#include <memory>

#include "gsys/gsys_LocalShadow.h"
#include "gsys/gsys_Shadow.h"
#include "gsys/gsys_SunShadow.h"
#include "gsys/gsys_View.h"
#include "gsys/gsys_RenderPipeline.h"
#include "nn/util/util_Matrix.h"
#include "palette.h"

#include <array>
#include <stdexcept>

namespace hr {
namespace {
uint32_t g_depth_mode = 0;

// (model_mirror.c mirror_shadow_ranges' layout)
constexpr size_t kHead = 0x190, kRecs = 8, kItems = 32, kBody = 3 * (8 + kItems * 8), kRec = 0x628 + kBody;

template <class T>
void get(const uint8_t* p, size_t off, T& v) { std::memcpy(&v, p + off, sizeof v); }

/// What the hooks below hand back during one shadow_port_run (its thread's)
struct HookCtx {
    gsys::SunLight light;                        // (L after its vfunc +0x88: the light block's directions)
    const float* bias = nullptr;                 // ([g_84ca7930]: the bind block's +0x40)
};
thread_local HookCtx* g_hooks = nullptr;
HookCtx& hooks() {
    if (!g_hooks) throw std::runtime_error("a shadow hook called outside shadow_port_run");
    return *g_hooks;
}
constexpr uint64_t kCascadeCameraUpdate = 0x8025d0a0;   // (the cascade camera's vfunc +0x20, vtable 0x84c18b30)
}  // namespace
}  // namespace hr

namespace gsys {
/// The engine global [[g_84ca5858]] (gsys::FitShadowCascade reads it): the word the view update's block took
u32 GetGraphicsDepthMode() { return hr::g_depth_mode; }
/// The engine global [g_84ca7930] (gsys::ShadowCascadeRecord::FitToCasters reads it): the bind block's copy
const nn::util::MatrixRowMajor4x4f& GetShadowTextureBias() {
    return *reinterpret_cast<const nn::util::MatrixRowMajor4x4f*>(hr::hooks().bias);
}
}  // namespace gsys

namespace gsys {
// The sun shadow's cull class functions: engine functions libs declares (SunShadow::SetupCascades stores their
// addresses); hr's cull runs gsys::TestCascadeBox / TestCascadeSphere on the planes instead of calling them.
#define HR_NOT_PORTED(name) throw std::runtime_error("not ported: gsys::SunShadow::" name)
u32 SunShadow::TestBoxPlanes(const ShadowBox&, u32, u32) const { HR_NOT_PORTED("TestBoxPlanes"); }
u32 SunShadow::TestSpherePlanes(const nn::util::Float4&, u32, u32) const { HR_NOT_PORTED("TestSpherePlanes"); }
u32 SunShadow::TestBoxBounds(const ShadowBox&, u32, u32) const { HR_NOT_PORTED("TestBoxBounds"); }
u32 SunShadow::TestSphereBounds(const nn::util::Float4&, u32, u32) const { HR_NOT_PORTED("TestSphereBounds"); }
u32 SunShadow::TestBoxLightFit(const ShadowBox&, u32, u32) const { HR_NOT_PORTED("TestBoxLightFit"); }
u32 SunShadow::TestSphereLightFit(const nn::util::Float4&, u32, u32) const { HR_NOT_PORTED("TestSphereLightFit"); }
u32 SunShadow::TestBoxRecordBounds(const ShadowBox&, u32, u32) const { HR_NOT_PORTED("TestBoxRecordBounds"); }
u32 SunShadow::TestSphereRecordBounds(const nn::util::Float4&, u32, u32) const { HR_NOT_PORTED("TestSphereRecordBounds"); }
u32 SunShadow::TestBoxAll(const ShadowBox&, u32, u32) const { HR_NOT_PORTED("TestBoxAll"); }
u32 SunShadow::TestSphereAll(const nn::util::Float4&, u32, u32) const { HR_NOT_PORTED("TestSphereAll"); }
#undef HR_NOT_PORTED
}  // namespace gsys

namespace gsys {
/// f_80494020 (F+0x398): the shadow target's descriptor refresh. Its outputs (the target's description) are read by the
/// target allocation, which hr does not run: nothing here
void SunShadowTarget::RefreshDescription() { HR_STAND_IN(); }
// (SunShadowTarget::BeginCascade, pass_sun_shadow_cascade 0x8028f980: hr draws the cascades itself and does not run
// the target's draw state: its engine functions are inert here)
void SetShadowViewport(const ShadowViewport&, agl::JobHolder*, void*) { HR_STAND_IN(); }
void SetShadowScissor(const ShadowViewport&, agl::JobHolder*, void*) { HR_STAND_IN(); }
void SetupShadowRenderTarget(void*, agl::JobHolder*, const ShadowViewport&, u32, u32, const f32[33]) { HR_STAND_IN(); }
void FreeShadowBlock(void*) { HR_STAND_IN(); }
s32 SunShadowTarget::GetNeededLayerCount() { HR_STAND_IN(); return 0; }
void SunShadowTarget::Release() { HR_STAND_IN(); }
// The local shadow's frustum bounds (no hr caller yet: inert)
void CalcCameraFrustumBounds(sead::BoundBox3f*, const LocalShadowCameraRecord&, f32, f32, f32, f32) { HR_STAND_IN(); }
// The local shadow pass's engine functions (no hr caller yet: inert)
void WritePassSystemTextureTable(RmViewRecord*, u32) { HR_STAND_IN(); }
LocalShadowTargetWords SetupLocalShadowTargets(LocalShadowTargets*, const LocalShadowEntryInputs&) { HR_STAND_IN(); return {}; }
void SetupLocalShadowFrameBuffer(LocalShadowTargets*, const LocalShadowEntryInputs&, const LocalShadowFrameRect&) { HR_STAND_IN(); }
void PushLocalShadowFrameBuffer(LocalShadowTargets*, agl::JobHolder*) { HR_STAND_IN(); }
void SetLocalShadowRenderTargets(LocalShadowTargets*, agl::JobHolder*) { HR_STAND_IN(); }
bool IsLocalShadowVfxPending() { HR_STAND_IN(); return false; }
void DrawLocalShadowVfx(LocalShadowTargets*, agl::JobHolder*, const LocalShadowEntryInputs&, const LocalShadowFrameRect&) { HR_STAND_IN(); }
void PopLocalShadowFrameBuffer(LocalShadowTargets*, agl::JobHolder*) { HR_STAND_IN(); }
void DrawLocalShadowPostPass(LocalShadowManager&, agl::JobHolder*, LocalShadowTargets*, const LocalShadowEntryInputs&) { HR_STAND_IN(); }
void LocalShadowManager::DrawBiasPerShape(const PassShapeDraw&) { HR_STAND_IN(); }
void ReleaseLocalShadowTargets(LocalShadowTargets*) { HR_STAND_IN(); }
void ShadowCommandBufferSetScissor(nn::gfx::CommandBuffer&, s32, s32, u32, u32) { HR_STAND_IN(); }
void ShadowCommandBufferSetViewport(nn::gfx::CommandBuffer&, s32, s32, u32, u32) { HR_STAND_IN(); }
void ShadowCommandBufferSetDepthRange(nn::gfx::CommandBuffer&, f32, f32) { HR_STAND_IN(); }
void BeginLocalShadowMap(LocalShadowLight*, agl::JobHolder*, s32) { HR_STAND_IN(); }
void PopLocalShadowMapTarget(LocalShadowDepthTarget*, agl::JobHolder*) { HR_STAND_IN(); }
void PublishLocalShadowMapHandle(LocalShadowLight*) { HR_STAND_IN(); }
ResolveTargetSize BeginLocalShadowResolve(LocalShadowTargets*, agl::JobHolder*) { HR_STAND_IN(); return {}; }
void SetLocalShadowBlendState(const ResolveBlendState&, agl::JobHolder*, f32) { HR_STAND_IN(); }
void BindLocalShadowResolveProgram(const LocalShadowResolveProgram*, agl::JobHolder*) { HR_STAND_IN(); }
void BindLocalShadowResolveTextures(const LocalShadowResolveProgram*, LocalShadowLight*, agl::JobHolder*) { HR_STAND_IN(); }
LocalShadowBlock* AllocLocalShadowBlock() { HR_STAND_IN(); return nullptr; }
void DrawLocalShadowResolve(const LocalShadowResolveProgram*, LocalShadowBlock*, agl::JobHolder*) { HR_STAND_IN(); }
void EndLocalShadowResolve(LocalShadowTargets*, agl::JobHolder*) { HR_STAND_IN(); }
// The cascade loop's engine functions (no hr caller yet: inert)
void PopShadowRenderTarget(agl::RenderTarget*, agl::JobHolder*) { HR_STAND_IN(); }
u32 GetGraphicsSystemFlags() { HR_STAND_IN(); return 0; }
void ShadowCascadeCallback::Invoke(ShadowCascadeArg*) const { HR_STAND_IN(); }
// The VSM pass' draw functions (no hr caller yet: inert)
ShadowShaderVariations& GetVsmShaderVariations() {
    static ShadowShaderVariations variations;
    return variations;
}
s32 GetShadowTextureLayerCount(const ShadowDepthArray&) { HR_STAND_IN(); return 0; }
void AllocateShadowTexture(void**, agl::JobHolder*, u8, const ShadowTextureDesc&) { HR_STAND_IN(); }
void CreateShadowTextureView(void*, void*) { HR_STAND_IN(); }
void* AllocateShadowTemporary(agl::JobHolder*, const ShadowTextureDesc&, u32) { HR_STAND_IN(); return nullptr; }
void FreeShadowTemporary(void*) { HR_STAND_IN(); }
void SetVsmDrawState(agl::JobHolder*) { HR_STAND_IN(); }
void SetShadowViewportScissor(const ShadowViewport&, agl::JobHolder*, const ShadowFramebufferSize&) { HR_STAND_IN(); }
void BindFullscreenQuad(agl::JobHolder*) { HR_STAND_IN(); }
void BindShaderProgram(ShadowShaderProgram&, agl::JobHolder*) { HR_STAND_IN(); }
void SetupShaderProgram(ShadowShaderProgram&) { HR_STAND_IN(); }
void SetShaderUniform(const ShadowShaderUniform&, agl::JobHolder*, u32, const f32*) { HR_STAND_IN(); }
void CommitShaderProgram(ShadowShaderProgram&, agl::JobHolder*) { HR_STAND_IN(); }
void BindShaderTexture(ShadowShaderProgram&, agl::JobHolder*, u32, const ShadowSamplerTexture&) { HR_STAND_IN(); }
void BeginShadowColorTarget(ShadowColorTargetView&, agl::JobHolder*, const ShadowFramebufferSize&, const ShadowViewport&) { HR_STAND_IN(); }
void DrawFullscreenQuad(agl::JobHolder*) { HR_STAND_IN(); }
void EndShadowColorTarget(const ShadowFramebufferSize&, agl::JobHolder*) { HR_STAND_IN(); }
void ShadowTextureBarrier(const void*, agl::JobHolder*, u64) { HR_STAND_IN(); }
void SunShadowTarget::FinishVarianceShadowMap() { HR_STAND_IN(); }
}  // namespace gsys

namespace hr {
namespace {
/// What GetSunLight / GetDefaultCamera / GetDefaultProjection hand back during one view update (its thread's)
struct ViewUpdateCtx {
    gsys::SunLight light;
    const sead::Camera* camera = nullptr;
    sead::Projection* projection = nullptr;
};
thread_local ViewUpdateCtx* g_view_update = nullptr;
ViewUpdateCtx& view_update_ctx() {
    if (!g_view_update) throw std::runtime_error("a sun shadow engine function called outside the view update");
    return *g_view_update;
}
}  // namespace

/// sun_shadow_view_update 0x80731040 via gsys::SunShadowModule::UpdateSunShadow, with the light, the default camera and
/// the projection its engine functions hand back
static void run_view_update(gsys::SunShadowModule& module, const gsys::RmViewRecord& element,
                            const gsys::SunLight& light, const sead::Camera& default_camera, sead::Projection& projection) {
    ViewUpdateCtx ctx;
    ctx.light = light;
    ctx.camera = &default_camera;
    ctx.projection = &projection;
    struct Scope {
        explicit Scope(ViewUpdateCtx* c) { g_view_update = c; }
        ~Scope() { g_view_update = nullptr; }
    } scope(&ctx);
    module.UpdateSunShadow(element);
}
}  // namespace hr

namespace nn::os {
/// (the texture view manager's mutex: hr's is unshared)
void LockMutex(MutexType*) { HR_STAND_IN(); }
void UnlockMutex(MutexType*) { HR_STAND_IN(); }
}  // namespace nn::os

namespace gsys {
/// The light source's sun light: the light block's directions (hr's model of L after its virtual +0x88)
SunLight* GetSunLight(ShadowLightSource*) { return &hr::view_update_ctx().light; }
/// L's virtual +0x88: its directions are the light block's already
void UpdateSunLightView(SunLight*, SunLightViewArgs*, u32) { HR_STAND_IN(); }
/// pass_sun_shadow_alloc 0x80669460 (the override path): hr allocates its own target
void AllocateSunShadowTarget(SunShadowTarget*, const void*, s32, u32) { HR_STAND_IN(); }
// (gsys::SunShadowTarget::SyncViews, f_807319e0, runs on the view update's target; hr does not run the shadow target:
// its outputs are the bind block's, and the graphics system it syncs with is inert here: an empty view source, no
// default view, a manager without slots)
TextureViewManager& GetTextureViewManager() {
    if (hr::t_translated_frame) return **static_cast<TextureViewManager* const*>(engine::GetAddresses().pRenderManager);
    static TextureViewManager manager;
    return manager;
}
const ShadowViewSource& GetShadowViewSource() {
    static const ShadowViewSource source;
    return source;
}
const ShadowViewSource& GetSampledViewSource() { return GetShadowViewSource(); }
const void* GetDefaultShadowView() { HR_STAND_IN(); return nullptr; }
void RefreshDepthView(ShadowDepthViewInfo*, const void*) { HR_STAND_IN(); }
s32 TextureViewManager::RegisterView(const ShadowViewDescriptor&, const void*, const void*, const char*, u32) { HR_STAND_IN(); return -1; }
/// [g_84cb5840] / [g_84cb5848]: the default camera and projection objects
const sead::Camera& GetDefaultCamera() { return *hr::view_update_ctx().camera; }
sead::Projection& GetDefaultProjection() { return *hr::view_update_ctx().projection; }
}  // namespace gsys

namespace hr {
// ---- view_slots_shadow_bind's cascade part
namespace {
/// What GetCameraViewUserData hands back during one bind (its thread's)
struct BindCtx {
    const uint64_t* unk_470 = nullptr;
};
thread_local BindCtx* g_bind = nullptr;
}  // namespace
BindCtx& bind_ctx() {
    if (!g_bind) throw std::runtime_error("a cascade bind engine function called outside the bind");
    return *g_bind;
}

/// view_slots_shadow_bind 0x803594d0..0x803596e0 via gsys::SunShadowModule::BindCascadeCameras. The cascade cameras are
/// sead::DirectCamera (the engine's vfunc +0x20, f_8025d0a0, copies +0x38 to +8 as DirectCamera does); the projections
/// sead::DirectProjection (the caller checked their class)
static void bind_cascade_cameras(gsys::SunShadowModule& module, std::vector<agl::ViewCamera>& views, const uint64_t* unk_470) {
    const gsys::SunShadow& f = module.pShadows[0];
    for (int32_t k = 0; k < f.cascadeCount && k < (int32_t)f.recordCount; k++)
        if (!f.pRecords[k].boxFunction) throw std::runtime_error("not ported: a cascade record's box function");
    gsys::RmViewRecord element;
    element.viewSlot = 0;
    element.cameraCount = (uint32_t)views.size(), element.pCameras = views.data();
    BindCtx ctx{unk_470};
    struct Scope {
        explicit Scope(BindCtx* c) { g_bind = c; }
        ~Scope() { g_bind = nullptr; }
    } scope(&ctx);
    module.BindCascadeCameras(element);
}
}  // namespace hr

namespace gsys {
/// [g_84ca23c0]: the bind block's word
const u64* GetCameraViewUserData() { return hr::bind_ctx().unk_470; }
}  // namespace gsys

namespace hr {

struct ShadowPort::State {
    gsys::SunShadow f;
    std::vector<gsys::ShadowCascadeRecord> records;
    std::vector<float> splits, margins;
    std::vector<std::unique_ptr<gsys::ShadowBodyPolygon[]>> polygons;
    std::vector<std::unique_ptr<gsys::ShadowBodyPolygon*[]>> items;
    std::vector<std::unique_ptr<nn::util::Float3[]>> vertices;
    // (the split update's objects)
    gsys::SunShadowQuality q;
    std::unique_ptr<gsys::ShadowCalcContext> k;
    std::vector<gsys::SunShadow> shadows;
    std::vector<gsys::ShadowCascadeRecord> split_records;
    std::vector<gsys::ShadowClipPlane> clip_planes;
    std::vector<float> split_splits, split_margins;
    gsys::SunShadowFocusView q_views[4];
    sead::Frustum camera{};
    gsys::ShadowDepthRange range;
    std::unique_ptr<gsys::ShadowDepthSource> source;
    gsys::ShadowLayoutTarget layout_target;
    std::vector<gsys::ShadowLayoutRecord> layout_records;
    // (the focus smoothing's)
    gsys::FocusSet d;
    gsys::FocusView d_views[4];
    // (the view update's: A, its config, V's holder and its matrices, the light's directions, the clip entries)
    std::unique_ptr<gsys::SunShadowModule> a = std::make_unique<gsys::SunShadowModule>();
    std::unique_ptr<gsys::DepthShadowParam> cfg = std::make_unique<gsys::DepthShadowParam>();
    std::unique_ptr<gsys::ViewCameraHolder> holder = std::make_unique<gsys::ViewCameraHolder>();
    std::unique_ptr<gsys::ViewCameraAttachment> attachment = std::make_unique<gsys::ViewCameraAttachment>();
    std::unique_ptr<gsys::LightDirectionReceiver> receiver = std::make_unique<gsys::LightDirectionReceiver>();
    sead::DirectCamera view_camera, default_camera;
    sead::DirectProjection projection;
    nn::util::Float3 light_dirs[8] = {};
    std::vector<gsys::ShadowClipPlane> clip_entries;
    uint64_t dummy[4] = {};   // (an object whose address stands for one the hooks take the results of)
    // (the bind's: the cascade cameras and projections (with their vtables' guest words), E's views)
    std::vector<sead::DirectCamera> cameras;
    std::vector<sead::DirectProjection> projections;
    std::vector<agl::ViewCamera> views;
};

namespace {
/// view_focus_smooth on its block (0x20800 | view): the focus D+0x10 view +0 the env update copies into Q's record;
/// false: no block
bool focus_stage(const std::vector<uint8_t>* block, ShadowPort::State& o, float& focus, std::string& why) {
    if (!block) return false;
    if (block->size() < 0x168) return why = "the focus block is short", false;
    const uint8_t* b = block->data();
    gsys::FocusSet& d = o.d;
    get(b, 0x08, d.viewCount), get(b, 0x18, d.smoothing), get(b, 0x20, d.mode), get(b, 0x21, d.flags);
    if (d.viewCount == 0 || d.viewCount > 4) return why = "the focus set's view count is past the block's", false;
    std::memcpy(o.d_views, b + 0x38, sizeof o.d_views);
    d.pViews = o.d_views;
    uint32_t view = 0;
    float step = 0;
    uint16_t owner_flags = 0;
    get(b, 0x28, view), get(b, 0x2c, step), get(b, 0x34, owner_flags);
    // (the owner O: its camera [O+0x78] (a matrix object, its 3x4 at +8), flags and attachment, as handed over)
    sead::DirectCamera camera;
    nn::util::MatrixRowMajor4x3f m{};
    std::memcpy(m.m, b + 0xd8, sizeof m.m);
    camera.setByMatrix(m);
    camera.updateViewMatrix();
    auto attachment = std::make_unique<gsys::ViewCameraAttachment>();
    std::memcpy(&attachment->view, b + 0x108, sizeof attachment->view);
    auto owner = std::make_unique<gsys::ViewCameraHolder>();
    owner->pCamera = b[0x31] ? &camera : nullptr;
    owner->flags = owner_flags;
    owner->pAttachment = b[0x32] ? attachment.get() : nullptr;
    gsys::SmoothViewFocus(d, view, b[0x30] ? owner.get() : nullptr, step);
    focus = d.pViews[view < d.viewCount ? view : 0].focus;
    return true;
}
}  // namespace

bool shadow_port_run(const std::vector<uint8_t>& block, const std::vector<uint8_t>* split,
                     const std::vector<uint8_t>* focus_block, const ShadowPortBlocks& more, ShadowPort& out,
                     std::string& why) {
    out.state = std::make_shared<ShadowPort::State>();
    ShadowPort::State& o = *out.state;
    if (block.size() < kHead) return why = "the ranges block is short", false;
    const uint8_t* b = block.data();
    int32_t n = 0, bct = 0;
    uint32_t nrec = 0;
    uint8_t u1528 = 0;
    float eps = 0;
    get(b, 0x00, n), get(b, 0x04, bct), get(b, 0x08, eps), get(b, 0x0c, nrec), get(b, 0x10, u1528);
    get(b, 0x14, out.depth_mode), get(b, 0x26, out.vsm);
    if (nrec == 0 || nrec > kRecs || block.size() < kHead + nrec * kRec) return why = "the record count is past the block's", false;
    const int32_t nc = n > 1 ? n : 1;
    if (nc > 15) return why = "the cascade count is past the block's splits", false;
    float view[12], proj[16];
    get(b, 0x28, view), get(b, 0x58, proj);
    gsys::SunShadow& f = o.f;
    get(b, 0x98, f.fitState.lightView), get(b, 0x98 + 0x30, f.fitState.lightProj), get(b, 0x98 + 0x70, f.fitState.fitType);
    o.splits.assign(17, 0), o.margins.assign(16, 0);
    std::memcpy(o.splits.data(), b + 0x110, 0x40), std::memcpy(o.margins.data(), b + 0x150, 0x40);
    o.records.assign(nrec, {});
    for (uint32_t k = 0; k < nrec; k++) {
        const uint8_t* r = b + kHead + k * kRec;
        gsys::ShadowCascadeRecord& R = o.records[k];
        using Rec = gsys::ShadowCascadeRecord;
        uint64_t sphere_fn = 0, box_fn = 0;   // (the engine's two classes of functions by address)
        get(r, 0x38, sphere_fn), get(r, 0x48, box_fn);
        R.sphereFunction = sphere_fn == 0x83566120u ? &Rec::CalcLitSphereBox : sphere_fn == 0x83566530u ? &Rec::CalcPlainSphereBox : nullptr;
        R.boxFunction = box_fn == 0x83566170u ? &Rec::CalcLitBox : box_fn == 0x83566350u ? &Rec::CalcPlainBox : nullptr;
        get(r, 0x70, R.matrixCalcType);
        get(r, 0x80 + 0x48, R.body.current), get(r, 0x80 + 0x4c, R.body.corners), get(r, 0x80 + 0xac, R.body.diameter);
        get(r, 0x130, R.samePointEpsilon), get(r, 0x138, R.cornerMin), get(r, 0x144, R.nearDistance);
        get(r, 0x148, R.cornerMax), get(r, 0x154, R.farDistance), get(r, 0x158, R.lightView), get(r, 0x188, R.lightProj);
        get(r, 0x1c8, R.warpView), get(r, 0x1f8, R.warpProj), get(r, 0x238, R.planesView), get(r, 0x268, R.planesProj);
        get(r, 0x2e8, R.cameraView), get(r, 0x318, R.cameraProj), get(r, 0x358, R.boxes);
        get(r, 0x490, R.planes.planeCount), get(r, 0x494, R.planes.planes), get(r, 0x614, R.fitType);
        get(r, 0x618, R.fitOffset), get(r, 0x620, R.fitScale);
        // (the body's lists: the capacities and counts as read, the storage host memory)
        const uint8_t* bl = r + 0x628;
        for (int l = 0; l < 3; l++, bl += 8 + kItems * 8) {   // (lists 0, 1, then the cut segments' list)
            gsys::ShadowBodyPolygonList& L = l < 2 ? R.body.lists[l] : R.body.segments;
            get(bl, 0, L.capacity), get(bl, 4, L.count);
            if (L.capacity > kItems) return why = "a body list's capacity is past the block's", false;
            if (!L.capacity) continue;
            auto polys = std::make_unique<gsys::ShadowBodyPolygon[]>(L.capacity);
            auto items = std::make_unique<gsys::ShadowBodyPolygon*[]>(L.capacity);
            for (uint32_t i = 0; i < L.capacity; i++) {
                gsys::ShadowBodyPolygon& P = polys[i];
                get(bl, 8 + 8 * i, P.capacity), get(bl, 8 + 8 * i + 4, P.count);
                auto v = std::make_unique<nn::util::Float3[]>(P.capacity ? P.capacity : 1);
                P.pVertices = v.get();
                o.vertices.push_back(std::move(v));
                items[i] = &P;
            }
            L.ppItems = items.get();
            o.polygons.push_back(std::move(polys)), o.items.push_back(std::move(items));
        }
    }
    // (the split update (0x20700 | view) and the focus (0x20800 | view) before the view update: F+0x250, the margins,
    // the records' matrix calc types, the skip limits; the splits when A+0x234 bit 1 is set (else the view update
    // writes them from the config: the block's))
    out.split_run = false;
    int32_t map_size[2] = {};   // (the split update's F+0x408 / +0x428)
    if (split) {
        if (split->size() < 0x360) return why = "the split block is short", false;
        const uint8_t* sb = split->data();
        uint32_t view = 0, ns = 0, srec = 0, ncp = 0, rflags = 0, hb = 0, nb = 0, fi = 0;
        float rmax = 0, src = 0;
        get(sb, 0x108, view), get(sb, 0x10c, ns), get(sb, 0x110, srec), get(sb, 0x114, ncp), get(sb, 0x118, rflags);
        get(sb, 0x11c, rmax), get(sb, 0x120, src), get(sb, 0x124, hb), get(sb, 0x128, nb), get(sb, 0x12c, fi);
        if (ns == 0 || ns > 4 || srec != nrec || ncp > 64 || nb > 16) return why = "the split block's counts are past the host's", false;
        static_assert(sizeof o.q == 0x108);
        std::memcpy(&o.q, sb, sizeof o.q);
        o.k = std::make_unique<gsys::ShadowCalcContext>();
        o.q.pContext = o.k.get();
        std::memcpy(o.q_views, sb + 0x130, sizeof o.q_views);
        if (o.q.viewCount == 0 || o.q.viewCount > 4) return why = "Q's view count is past the block's", false;
        o.q.pViews = o.q_views;
        float focus = 0;
        if (focus_stage(focus_block, o, focus, why)) {
            out.focus_run = true, out.focus = focus;
            o.q_views[view < o.q.viewCount ? view : 0].focus = focus;   // (the env update's copy, 0x804987f0..)
        } else if (!why.empty())
            return false;
        o.shadows.assign(ns, {});
        o.split_records.assign(nrec, {});
        for (uint32_t r = 0; r < nrec; r++) o.split_records[r].matrixCalcType = o.records[r].matrixCalcType;
        o.split_splits.assign(17, 0), o.split_margins.assign(16, 0);
        for (gsys::SunShadow& F : o.shadows)
            F.pCascadeNear = o.split_splits.data(), F.pMargins = o.split_margins.data(), F.recordCount = nrec, F.pRecords = o.split_records.data();
        gsys::SunShadowModule& km = o.k->shadowModule;
        km.shadowCount = ns, km.pShadows = o.shadows.data();
        o.clip_planes.assign(ncp ? ncp : 1, {});
        km.clipPlaneCount = (int32_t)ncp, km.pClipPlanes = o.clip_planes.data();
        std::memcpy(&o.camera, sb + 0x170, 0x1e4);
        o.range.flags = rflags, o.range.depthMax = rmax;
        o.source = std::make_unique<gsys::ShadowDepthSource>();
        o.source->depth = src;
        o.layout_records.assign(nb ? nb : 1, {});
        o.layout_target.recordCount = nb, o.layout_target.pRecords = o.layout_records.data();
        // (sun_shadow_split_update 0x80492370; the camera block is the view's sead::Frustum)
        o.q.UpdateSplits(view, o.camera, &o.range, *o.source, hb ? &o.layout_target : nullptr);
        if (fi >= ns) return why = "the split block's sun shadow index is past its count", false;
        const gsys::SunShadow& F = o.shadows[fi];
        const int32_t m = F.cascadeCount > 1 ? F.cascadeCount : 1;
        map_size[0] = F.target.mapWidth, map_size[1] = F.target.mapHeight;
        n = F.cascadeCount;
        for (int32_t k = 0; k < 16; k++) o.margins[k] = F.pMargins[k];
        for (uint32_t r = 0; r < nrec; r++) o.records[r].matrixCalcType = F.pRecords[r].matrixCalcType;
        uint16_t a234 = 0;
        get(b, 0x24, a234);
        out.splits_from_split = (a234 >> 1) & 1;
        if (out.splits_from_split) std::memcpy(o.splits.data(), F.pCascadeNear, 17 * 4);
        for (int32_t k = 0; k < 4; k++) out.skip_limit[k] = km.cascadeLimits[k].skipLimit;
        out.skip_count = std::min(m, 4), out.shadow_count = ns, out.split_run = true;
        if ((n > 1 ? n : 1) > 15) return why = "the split update's cascade count is past the host's", false;
    }
    f.cascadeCount = n, f.boundingCalcType = (gsys::ShadowBoundingCalcType)bct, f.samePointEpsilon = eps;
    f.pCascadeNear = o.splits.data(), f.pMargins = o.margins.data();
    f.recordCount = nrec, f.pRecords = o.records.data(), f.hasLightFit = u1528;
    g_depth_mode = out.depth_mode;
    HookCtx hc;
    struct Scope {
        HookCtx* h;
        explicit Scope(HookCtx* x) : h(x) { g_hooks = h; }
        ~Scope() { g_hooks = nullptr; }
    } scope(&hc);
    gsys::SunShadowModule& a = *o.a;
    try {
        if (more.view_update && more.light) {
            // (sun_shadow_view_update 0x80731040 whole on the view update's block: A, the config, V's holder, the light)
            const std::vector<uint8_t>& vb = *more.view_update;
            if (vb.size() < 0x270) return why = "the view update block is short", false;
            const uint8_t* c = vb.data();
            gsys::DepthShadowParam& cfg = *o.cfg;
            cfg.enableSunShadow = c[0x130], cfg.writeLightDirection = c[0x131], cfg.createDepthShadow = c[0x132], cfg.disableFlags = c[0x133];
            get(c, 0x134, cfg.clipPlaneMask);
            for (int k = 0; k < 4; k++) {
                get(c, 0x138 + 0x10 * k, cfg.clipPlanes[k].normal), get(c, 0x144 + 0x10 * k, cfg.clipPlanes[k].d);
                get(c, 0x188 + 4 * k, cfg.cascadeNear[k].value);
            }
            get(c, 0x178, cfg.shadowBias), cfg.viewMaskEnable = c[0x17c], cfg.multiplyInverseView = c[0x17d];
            get(c, 0x180, cfg.lispsmNearScale), get(c, 0x184, cfg.lispsmFarScale), get(c, 0x198, cfg.cascadeFar);
            a.pParam = &cfg;
            get(c, 0x00, a.flags);
            a.shadowCount = 1, a.pShadows = &f;   // (the main view's block: view 0 indexes F 0 whatever A+0x278 holds)
            a.pLightSource = c[0x08] ? reinterpret_cast<gsys::ShadowLightSource*>(&o.dummy) : nullptr;
            a.overrideEnable = c[0x09], a.overrideShadowView = (int8_t)c[0x0a], a.overrideMaskView = (int8_t)c[0x0b];
            get(c, 0x0c, a.viewEnable), get(c, 0x10, a.viewMask), get(c, 0x14, a.splitOffset);
            a.pOverrideA = c[0x18] ? &o.camera : nullptr, a.pOverrideB = c[0x19] ? &o.camera : nullptr;
            a.pLightReceiver = c[0x1a] ? o.receiver.get() : nullptr;   // (its flags P+0x248 not handed over: 0, no write)
            get(c, 0x1c, a.clipPlaneCount), get(c, 0x20, a.overrideFrustum.view), get(c, 0x50, a.overrideFrustum.projection);
            if (a.clipPlaneCount > 8) return why = "the clip plane entries are past the block's", false;
            o.clip_entries.assign(8, {});
            static_assert(sizeof o.clip_entries[0] == 0x14);
            std::memcpy(o.clip_entries.data(), c + 0x90, 0x14 * 8);
            a.pClipPlanes = o.clip_entries.data();
            get(c, 0x248, a.cameraStride), get(c, 0x24c, a.cameraCount), get(c, 0x250, a.projectionStride), get(c, 0x254, a.projectionCount);
            get(c, 0x240, f.allocArg);
            if (!c[0x1a1]) return why = "the view element has no holder O", false;
            // (the cameras: their 3x4 as handed over; the projection: a direct projection of the 4x4 the ranges block
            // holds, the engine's projection objects are not mirrored)
            auto camera_of = [&](sead::DirectCamera& camera, size_t at) {
                nn::util::MatrixRowMajor4x3f m{};
                get(c, at, m);
                camera.setByMatrix(m);
                camera.updateViewMatrix();
            };
            camera_of(o.view_camera, 0x1b0), camera_of(o.default_camera, 0x210);
            nn::util::MatrixRowMajor4x4f projection_matrix{};
            std::memcpy(projection_matrix.m, proj, sizeof projection_matrix.m);
            o.projection.SetDirectMatrix(projection_matrix, 0, 0, 1.0f, 0.0f);
            gsys::ViewCameraHolder& O = *o.holder;
            O.pCamera = c[0x1a2] ? &o.view_camera : nullptr;
            O.pProjection = c[0x1a7] ? &o.projection : nullptr;
            get(c, 0x1a4, O.flags), O.flags8e9 = c[0x1a6];
            get(c, 0x1e0, o.attachment->view);
            o.attachment->pProjection = c[0x1a8] ? &o.projection : nullptr;
            O.pAttachment = c[0x1a3] ? o.attachment.get() : nullptr;
            gsys::RmViewRecord V;
            V.viewSlot = c[0x1a0], V.pCameraHolder = &O;
            if (V.viewSlot != 0) return why = "the view update block is not the main view's", false;
            // (the light: L+0x1d8 and its directions)
            const std::vector<uint8_t>& lb = *more.light;
            if (lb.size() < 4 + 8 * 12) return why = "the light block is short", false;
            get(lb.data(), 0, hc.light.directionCount);
            std::memcpy(o.light_dirs, lb.data() + 4, sizeof o.light_dirs);
            if (hc.light.directionCount > 8) return why = "the light's directions are past the block's", false;
            hc.light.pDirections = o.light_dirs;
            // (F's state before the update: the ranges block's, less what the update writes: the splits (unless kept),
            // the fit state (with a light))
            if ((a.flags & gsys::SunShadowModuleFlag::KeepSplits) == 0) std::fill(o.splits.begin(), o.splits.end(), 0.0f);
            if (a.pLightSource) f.fitState = {}, f.hasLightFit = 0;
            f.lispsmNearOffset = f.lispsmFarOffset = 0;
            run_view_update(a, V, hc.light, o.default_camera, o.projection);
            out.view_update_run = true;
            // (F's cull class functions; a non-virtual one resolves to itself)
            using S = gsys::SunShadow;
            struct Pair { gsys::ShadowCascadeBoxTest box; uint64_t box_fn, sphere_fn; };
            static const Pair kPairs[] = {{&S::TestBoxPlanes, 0x83565d60u, 0x83565e40u}, {&S::TestBoxBounds, 0x83565ac0u, 0x83565bf0u},
                                          {&S::TestBoxLightFit, 0x83565260u, 0x835653f0u}, {&S::TestBoxRecordBounds, 0x835657b0u, 0x83565940u},
                                          {&S::TestBoxAll, 0x83565f10u, 0x83565f50u}};
            for (const Pair& q : kPairs)
                if (f.boxTest == q.box) out.record_fns[0] = out.record_fns[4] = q.sphere_fn, out.record_fns[2] = out.record_fns[5] = q.box_fn;
        } else {
            nn::util::MatrixRowMajor4x3f camera_view{};
            nn::util::MatrixRowMajor4x4f camera_proj{};
            std::memcpy(camera_view.m, view, sizeof camera_view.m), std::memcpy(camera_proj.m, proj, sizeof camera_proj.m);
            f.SetupCascades(camera_view, camera_proj);      // 0x80731464
            for (int32_t k = 0; k < f.cascadeCount; k++)    // 0x807314c8..0x807314fc
                gsys::RefitShadowCascade(f.GetRecord(k));
        }
    } catch (const std::exception& e) {
        return why = e.what(), false;
    }
    out.planes.resize(nrec);
    for (uint32_t k = 0; k < nrec; k++) {
        out.planes[k] = o.records[k].planes;
    }
    out.cascade_count = f.cascadeCount, out.fit_type = f.fitState.fitType;
    gsys::SunShadowCullSet& cl = out.cull;
    cl.cascadeCount = f.cascadeCount;
    cl.planesCount = nrec;
    cl.pCascadePlanes = out.planes.data();

    // ---- view_slots_shadow_bind's cascade part on the bind block and E's views
    if (!out.view_update_run) return out.bind_left = "the view update did not run", true;
    if (!more.bind) return out.bind_left = "no bind block", true;
    if (!more.e_views || more.e_view_count < 8) return out.bind_left = "E's views not handed over (8 needed)", true;
    constexpr size_t kBdHead = 0x700;
    const std::vector<uint8_t>& bb = *more.bind;
    if (bb.size() < kBdHead + 8 * 0x628) return why = "the bind block is short", false;
    const uint8_t* bd = bb.data();
    // (the cull's caster boxes as the bind finds them; F's map divisor (the module's set-up); the map size the split
    // update's, else the bind block's)
    for (uint32_t k = 0; k < nrec; k++) {
        const uint8_t* r = bd + kBdHead + 0x628 * k;
        get(r, 0x358, o.records[k].boxes), get(r, 0x478, o.records[k].unionBox);
    }
    get(bd, 0x0c, f.mapDivisor), get(bd, 0x14, f.target.mapWidth), get(bd, 0x18, f.target.mapHeight);
    if (out.split_run) f.target.mapWidth = map_size[0], f.target.mapHeight = map_size[1];
    hc.bias = reinterpret_cast<const float*>(bd + 0x40);
    // (the engine's DirectProjection::DoUpdateMatrix, and the depth mode at the bind)
    uint64_t direct_update_matrix = 0;
    uint32_t bind_depth_mode = 0;
    get(bd, 0x80 + 8 * 8, direct_update_matrix), get(bd, 0x1c, bind_depth_mode);
    uint64_t unk_470 = 0;
    get(bd, 0x38, unk_470);
    // (the cascade cameras and projections at the bind's indices)
    const int32_t nb = f.cascadeCount;
    if (nb > 4) return out.bind_left = "more than 4 cascades (the block's)", true;
    size_t ncam = 1, nproj = 1;
    for (int32_t k = 0; k < nb; k++) {
        const uint32_t vw = 0;   // (the main view's)
        const int64_t ci = ((uint64_t)k < a.cameraCount && (uint32_t)a.cameraStride > vw) ? vw + (int64_t)(int32_t)((uint32_t)a.cameraStride * (uint32_t)k) : 0;
        uint32_t pj = 0;
        get(bd, 0x130 + 4 * k, pj);
        ncam = std::max(ncam, (size_t)ci + 1), nproj = std::max(nproj, (size_t)pj + 1);
        uint64_t fn = 0;
        get(bd, 0x6c0 + 8 * k, fn);
        if (fn != kCascadeCameraUpdate) return out.bind_left = "a cascade camera's vfunc +0x20 is not f_8025d0a0", true;
    }
    if (nb > 0 && bind_depth_mode != g_depth_mode) return out.bind_left = "the depth mode changed before the bind", true;
    if (ncam > 64 || nproj > 64) return why = "a cascade slot index past the host's", false;
    o.cameras.assign(ncam, {}), o.projections.assign(nproj, {});
    for (int32_t k = 0; k < nb; k++) {
        uint32_t pj = 0;
        get(bd, 0x130 + 4 * k, pj);
        const uint8_t* s = bd + 0x140 + 0x160 * k;
        // (the slot's bytes past the vtable; the vtable's +0x58 says the class)
        uint64_t update_matrix = 0;
        get(s, 0xf8 + 0x58, update_matrix);
        if (update_matrix != direct_update_matrix) return out.bind_left = "a cascade projection is not a DirectProjection", true;
        static_assert(sizeof(sead::DirectProjection) == 0xf8);
        std::memcpy(reinterpret_cast<uint8_t*>(&o.projections[pj]) + 8, s + 8, 0xf8 - 8);
    }
    a.pCameras = o.cameras.data();
    a.pProjections = o.projections.data();
    // (E's views: SetCameraView reads each one's plane flags and flags, and keeps what it does not write of the frustum)
    if (nb > 0 && more.e_view_count == 0) return out.bind_left = "no camera views handed over", true;
    o.views.assign(more.e_view_count, {});
    for (uint32_t i = 0; i < more.e_view_count; i++) {
        const uint8_t* v = more.e_views + 0x480ull * i;
        get(v, 0x468, o.views[i].flags468), o.views[i].flags46a = v[0x46a];
        std::memcpy(&o.views[i].frustum, v + 0x60, sizeof o.views[i].frustum);
    }
    try {
        bind_cascade_cameras(a, o.views, &unk_470);
    } catch (const std::exception& e) {
        return out.bind_left = e.what(), true;
    }
    out.bind_run = true;
    {
        for (int32_t k = 0; k < nb; k++) {
            const uint32_t i = (uint32_t)k + 5;
            // (SetCameraView's: view 0 past the count)
            const agl::ViewCamera& w = o.views[i < o.views.size() ? i : 0];
            const sead::Frustum& frustum = w.frustum;
            if (k < 3) {
                std::memcpy(out.cascade_cameras[k], frustum.view44.m, sizeof frustum.view44.m);
                out.cascade_cameras[k][16] = frustum.nearZ, out.cascade_cameras[k][17] = frustum.farZ;
            }
            std::memcpy(out.proj[k], frustum.projection.m, sizeof frustum.projection.m);
            const nn::util::MatrixRowMajor4x4f vp = gsys::MultiplyProjView(frustum.projection, w.viewMatrix);
            std::memcpy(out.view_proj[k], vp.m, sizeof vp.m);
        }
    }

    // ---- ubo_shadow_cascade_write's cascade words via gsys::CalcShadowCascadeWords
    if (!more.words) return out.bind_left = "no cascade words block", true;
    if (more.words->size() < 0x80) return why = "the cascade words block is short", false;
    gsys::ShadowCascadeWordsInput win{};
    const gsys::DepthShadowParam& cfg = *a.pParam;
    win.enabled = cfg.createDepthShadow == 1 && cfg.enableSunShadow == 1 && !(cfg.disableFlags & 1) && ((a.viewEnable & 1u) != 0u);
    win.multiplyInverseView = cfg.multiplyInverseView == 1;
    win.cascadeCount = f.cascadeCount;
    win.recordCount = f.recordCount;
    std::vector<nn::util::MatrixRowMajor4x4f> tex_mats(f.recordCount);
    for (uint32_t k = 0; k < f.recordCount; k++) tex_mats[k] = f.pRecords[k].texMatrix;
    win.pTexMatrices = tex_mats.data();
    win.pCascadeNear = f.pCascadeNear;
    win.splitOffset = (a.overrideEnable & 1) ? a.splitOffset : 0.0f;
    win.mapWidth = f.target.mapWidth;
    win.mapHeight = f.target.mapHeight;
    win.shadowBias = cfg.shadowBias;
    std::memcpy(win.view0Inverse.m, more.words->data(), sizeof win.view0Inverse.m);
    std::memcpy(win.defaultIdentity.m, more.words->data() + 0x40, sizeof win.defaultIdentity.m);
    std::memcpy(&win.defaultTexel, more.words->data() + 0x30, sizeof win.defaultTexel);
    gsys::ShadowCascadeWords cw{};
    gsys::CalcShadowCascadeWords(win, cw);
    static_assert(sizeof cw == sizeof out.words);
    std::memcpy(out.words, &cw, sizeof cw);
    out.words_run = true;
    return true;
}

}  // namespace hr

// The render pipeline's engine functions (libs gsys_RenderPipeline.cpp; hr runs the queue build and the view pass
// setups at the compared present: hr/queue_jobs_port.cpp, which answers the setup's engine functions and the device
// rotation; the queues' setup and the views' update write nothing the build reads; the view phases are not run)
namespace gsys {
void RenderPipeline::SetupQueues() { HR_STAND_IN(); }
void RenderPipeline::UpdateViews(RenderViewUpdateArg&) { HR_STAND_IN(); }
void RenderPipelineManager::WaitForPipelines() { HR_STAND_IN(); }
void RenderPipeline::UpdateViewFlags(RmViewRecord&) { HR_STAND_IN(); }
void RenderPipeline::UpdateViewSlot(u8) { HR_STAND_IN(); }
void RenderPipelineListener::NotifyViewJob(u32, RenderPipeline&, RmViewRecord&, u32) { HR_STAND_IN(); }
void RenderPipelineListener::NotifyFrameJob(u32, RenderPipeline&, s32) { HR_STAND_IN(); }
void SunShadowModule::BindViewSlots(RmViewRecord&) { HR_STAND_IN(); }
void SunShadowModule::UpdateViewShadow(RmViewRecord&) { HR_STAND_IN(); }
void ViewItemRenderer::UpdateView(RmViewRecord&) { HR_STAND_IN(); }
void RenderViewHelper::UpdateView(RmViewRecord&, u32) { HR_STAND_IN(); }
void UpdateViewItem(void*, u8, const RenderViewCamera*, const nn::util::MatrixRowMajor4x4f&, const nn::util::Float2&, f32, f32, f32, f32) { HR_STAND_IN(); }
void UpdateObject3100(void*, u8, const RenderViewCamera*, const nn::util::MatrixRowMajor4x4f&, const nn::util::Float2&, f32, f32, f32, f32) { HR_STAND_IN(); }
void UpdateObject3b70(void*, u8, const RenderViewCamera*, const nn::util::MatrixRowMajor4x4f&) { HR_STAND_IN(); }
void UpdateObject3108(void*) { HR_STAND_IN(); }
}  // namespace gsys
namespace nn::os {
void YieldThread() { HR_STAND_IN(); }
u64 GetTlsValue(TlsSlot) { HR_STAND_IN(); return 0; }
s32 GetCurrentCoreNumber() { HR_STAND_IN(); return 0; }
}  // namespace nn::os

// sead's heap allocation (the libs delegates' clone; not reached)
void* operator new(std::size_t, sead::Heap*, s32) { std::abort(); }
