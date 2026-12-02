// The sun shadow's cascade records on the ports (shadow_port.h).
#include "shadow_port.h"

#include <cmath>
#include <cstring>
#include <memory>

#include "gsys/gsys_LocalShadow.h"
#include "gsys/gsys_Shadow.h"
#include "gsys/gsys_SunShadow.h"
#include "gsys/gsys_View.h"
#include "gsys/gsys_RenderPipeline.h"
#include "nn/util/util_Matrix.h"
#include "port/shadow/cascade_cameras_bind.h"
#include "port/shadow/cascade_record_fit.h"
#include "port/shadow/depth_shadow_types.h"
#include "port/shadow/sun_shadow_view_update.h"
#include "port/shadow/sun_shadow_cascade_setup.h"
#include "port/shadow/sun_shadow_slice_body.h"
#include "port/shadow/sun_shadow_split_update.h"
#include "palette.h"
#include "shadow_frustum.h"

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
    port::shadow::ShadowLight light;             // (L after its vfunc +0x88: the light block's directions)
    const float* bias = nullptr;                 // ([g_84ca7930]: the bind block's +0x40)
    port::view::CameraView* views = nullptr;     // (view_camera_set's views, and each one's F in the engine's bytes)
    std::vector<std::array<uint8_t, 0x270>>* frustums = nullptr;
    ShadowFrustumConstants k;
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
void SunShadowTarget::RefreshDescription() {}
// (SunShadowTarget::BeginCascade, pass_sun_shadow_cascade 0x8028f980: hr draws the cascades itself and does not run
// the target's draw state: its engine functions are inert here)
void SetShadowViewport(const ShadowViewport&, agl::JobHolder*, void*) {}
void SetShadowScissor(const ShadowViewport&, agl::JobHolder*, void*) {}
void SetupShadowRenderTarget(void*, agl::JobHolder*, const ShadowViewport&, u32, u32, const f32[33]) {}
void FreeShadowBlock(void*) {}
s32 SunShadowTarget::GetNeededLayerCount() { return 0; }
void SunShadowTarget::Release() {}
// The local shadow's frustum bounds (no hr caller yet: inert)
void CalcCameraFrustumBounds(sead::BoundBox3f*, const LocalShadowCameraRecord&, f32, f32, f32, f32) {}
// The local shadow pass's engine functions (no hr caller yet: inert)
void WritePassSystemTextureTable(RmViewRecord*, u32) {}
LocalShadowTargetWords SetupLocalShadowTargets(LocalShadowTargets*, const LocalShadowEntryInputs&) { return {}; }
void SetupLocalShadowFrameBuffer(LocalShadowTargets*, const LocalShadowEntryInputs&, const LocalShadowFrameRect&) {}
void PushLocalShadowFrameBuffer(LocalShadowTargets*, agl::JobHolder*) {}
void SetLocalShadowRenderTargets(LocalShadowTargets*, agl::JobHolder*) {}
bool IsLocalShadowVfxPending() { return false; }
void DrawLocalShadowVfx(LocalShadowTargets*, agl::JobHolder*, const LocalShadowEntryInputs&, const LocalShadowFrameRect&) {}
void PopLocalShadowFrameBuffer(LocalShadowTargets*, agl::JobHolder*) {}
void DrawLocalShadowPostPass(LocalShadowManager&, agl::JobHolder*, LocalShadowTargets*, const LocalShadowEntryInputs&) {}
void LocalShadowManager::DrawBiasPerShape(const PassShapeDraw&) {}
void ReleaseLocalShadowTargets(LocalShadowTargets*) {}
void ShadowCommandBufferSetScissor(nn::gfx::CommandBuffer&, s32, s32, u32, u32) {}
void ShadowCommandBufferSetViewport(nn::gfx::CommandBuffer&, s32, s32, u32, u32) {}
void ShadowCommandBufferSetDepthRange(nn::gfx::CommandBuffer&, f32, f32) {}
void BeginLocalShadowMap(LocalShadowLight*, agl::JobHolder*, s32) {}
void PopLocalShadowMapTarget(LocalShadowDepthTarget*, agl::JobHolder*) {}
void PublishLocalShadowMapHandle(LocalShadowLight*) {}
ResolveTargetSize BeginLocalShadowResolve(LocalShadowTargets*, agl::JobHolder*) { return {}; }
void SetLocalShadowBlendState(const ResolveBlendState&, agl::JobHolder*, f32) {}
void BindLocalShadowResolveProgram(const LocalShadowResolveProgram*, agl::JobHolder*) {}
void BindLocalShadowResolveTextures(const LocalShadowResolveProgram*, LocalShadowLight*, agl::JobHolder*) {}
LocalShadowBlock* AllocLocalShadowBlock() { return nullptr; }
void DrawLocalShadowResolve(const LocalShadowResolveProgram*, LocalShadowBlock*, agl::JobHolder*) {}
void EndLocalShadowResolve(LocalShadowTargets*, agl::JobHolder*) {}
// The cascade loop's engine functions (no hr caller yet: inert)
void PopShadowRenderTarget(agl::RenderTarget*, agl::JobHolder*) {}
u32 GetGraphicsSystemFlags() { return 0; }
void ShadowCascadeCallback::Invoke(ShadowCascadeArg*) const {}
// The VSM pass' draw functions (no hr caller yet: inert)
ShadowShaderVariations& GetVsmShaderVariations() {
    static ShadowShaderVariations variations;
    return variations;
}
s32 GetShadowTextureLayerCount(const ShadowDepthArray&) { return 0; }
void AllocateShadowTexture(void**, agl::JobHolder*, u8, const ShadowTextureDesc&) {}
void CreateShadowTextureView(void*, void*) {}
void* AllocateShadowTemporary(agl::JobHolder*, const ShadowTextureDesc&, u32) { return nullptr; }
void FreeShadowTemporary(void*) {}
void SetVsmDrawState(agl::JobHolder*) {}
void SetShadowViewportScissor(const ShadowViewport&, agl::JobHolder*, const ShadowFramebufferSize&) {}
void BindFullscreenQuad(agl::JobHolder*) {}
void BindShaderProgram(ShadowShaderProgram&, agl::JobHolder*) {}
void SetupShaderProgram(ShadowShaderProgram&) {}
void SetShaderUniform(const ShadowShaderUniform&, agl::JobHolder*, u32, const f32*) {}
void CommitShaderProgram(ShadowShaderProgram&, agl::JobHolder*) {}
void BindShaderTexture(ShadowShaderProgram&, agl::JobHolder*, u32, const ShadowSamplerTexture&) {}
void BeginShadowColorTarget(ShadowColorTargetView&, agl::JobHolder*, const ShadowFramebufferSize&, const ShadowViewport&) {}
void DrawFullscreenQuad(agl::JobHolder*) {}
void EndShadowColorTarget(const ShadowFramebufferSize&, agl::JobHolder*) {}
void ShadowTextureBarrier(const void*, agl::JobHolder*, u64) {}
void SunShadowTarget::FinishVarianceShadowMap() {}
}  // namespace gsys

namespace hr::port::shadow {

// ---- the port models as gsys objects

/// The port's fit state has the engine layout gsys::ShadowCascadeFitState describes
const gsys::ShadowCascadeFitState& fit_state_of(const CascadeFitState& state) {
    static_assert(offsetof(CascadeFitState, proj) == offsetof(gsys::ShadowCascadeFitState, lightProj));
    static_assert(offsetof(CascadeFitState, fit_type) == offsetof(gsys::ShadowCascadeFitState, fitType));
    return *reinterpret_cast<const gsys::ShadowCascadeFitState*>(&state);
}
/// The port's record as a gsys::ShadowCascadeRecord and back (the class functions: the port's code addresses for the
/// gsys member functions)
std::unique_ptr<gsys::ShadowCascadeRecord> to_gsys(const CascadeFitRecord& r) {
    auto g = std::make_unique<gsys::ShadowCascadeRecord>();
    using R = gsys::ShadowCascadeRecord;
    g->sphereFunction = r.sphere_fn[0] == kFitSphereFn ? &R::CalcLitSphereBox : r.sphere_fn[0] == kPlainSphereFn ? &R::CalcPlainSphereBox : nullptr;
    g->boxFunction = r.box_fn[0] == kFitBoxFn ? &R::CalcLitBox : r.box_fn[0] == kPlainBoxFn ? &R::CalcPlainBox : nullptr;
    g->matrixCalcType = r.matrix_calc_type;
    std::memcpy(&g->body, &r.body, sizeof g->body);
    g->samePointEpsilon = r.same_point_epsilon;
    std::memcpy(g->cornerMin, r.corner_min, sizeof g->cornerMin);
    g->nearDistance = r.near_distance;
    std::memcpy(g->cornerMax, r.corner_max, sizeof g->cornerMax);
    g->farDistance = r.far_distance;
    std::memcpy(g->lightView.m, r.light_view, sizeof r.light_view);
    std::memcpy(g->lightProj.m, r.light_proj, sizeof r.light_proj);
    std::memcpy(g->warpView.m, r.warp_view, sizeof r.warp_view);
    std::memcpy(g->warpProj.m, r.warp_proj, sizeof r.warp_proj);
    std::memcpy(g->planesView.m, r.planes_view, sizeof r.planes_view);
    std::memcpy(g->planesProj.m, r.planes_proj, sizeof r.planes_proj);
    std::memcpy(g->texMatrix.m, r.tex_matrix, sizeof r.tex_matrix);
    std::memcpy(g->cameraView.m, r.camera_view, sizeof r.camera_view);
    std::memcpy(g->cameraProj.m, r.camera_proj, sizeof r.camera_proj);
    std::memcpy(g->boxes, r.boxes, sizeof r.boxes);
    std::memcpy(&g->unionBox, r.union_box, sizeof r.union_box);
    std::memcpy(&g->planes, &r.planes, sizeof g->planes);
    g->fitType = r.fit_type;
    std::memcpy(&g->fitOffset, r.fit_offset, sizeof g->fitOffset);
    std::memcpy(&g->fitScale, r.fit_scale, sizeof g->fitScale);
    return g;
}
void from_gsys(CascadeFitRecord& r, const gsys::ShadowCascadeRecord& g) {
    using R = gsys::ShadowCascadeRecord;
    r.sphere_fn[0] = g.sphereFunction == &R::CalcLitSphereBox ? kFitSphereFn : g.sphereFunction == &R::CalcPlainSphereBox ? kPlainSphereFn : 0;
    r.sphere_fn[1] = 0;
    r.box_fn[0] = g.boxFunction == &R::CalcLitBox ? kFitBoxFn : g.boxFunction == &R::CalcPlainBox ? kPlainBoxFn : 0;
    r.box_fn[1] = 0;
    r.matrix_calc_type = g.matrixCalcType;
    std::memcpy(&r.body, &g.body, sizeof g.body);
    r.same_point_epsilon = g.samePointEpsilon;
    std::memcpy(r.corner_min, g.cornerMin, sizeof g.cornerMin);
    r.near_distance = g.nearDistance;
    std::memcpy(r.corner_max, g.cornerMax, sizeof g.cornerMax);
    r.far_distance = g.farDistance;
    std::memcpy(r.light_view, g.lightView.m, sizeof r.light_view);
    std::memcpy(r.light_proj, g.lightProj.m, sizeof r.light_proj);
    std::memcpy(r.warp_view, g.warpView.m, sizeof r.warp_view);
    std::memcpy(r.warp_proj, g.warpProj.m, sizeof r.warp_proj);
    std::memcpy(r.planes_view, g.planesView.m, sizeof r.planes_view);
    std::memcpy(r.planes_proj, g.planesProj.m, sizeof r.planes_proj);
    std::memcpy(r.tex_matrix, g.texMatrix.m, sizeof r.tex_matrix);
    std::memcpy(r.camera_view, g.cameraView.m, sizeof r.camera_view);
    std::memcpy(r.camera_proj, g.cameraProj.m, sizeof r.camera_proj);
    std::memcpy(r.boxes, g.boxes, sizeof r.boxes);
    std::memcpy(r.union_box, &g.unionBox, sizeof r.union_box);
    std::memcpy(&r.planes, &g.planes, sizeof g.planes);
    r.fit_type = g.fitType;
    std::memcpy(r.fit_offset, &g.fitOffset, sizeof g.fitOffset);
    std::memcpy(r.fit_scale, &g.fitScale, sizeof g.fitScale);
}
/// f_807318b0 (the view update's) via gsys::RefitShadowCascade
void sun_shadow_record_refit(CascadeFitRecord& r) {
    auto g = to_gsys(r);
    gsys::RefitShadowCascade(*g);
    from_gsys(r, *g);
}
/// sun_shadow_cascade_ranges 0x80732f40 (the view update's) via gsys::SunShadow::SetupCascades on a gsys::SunShadow
/// holding F's fields and its records; the class functions back as the engine's code addresses
void sun_shadow_cascade_ranges(SunShadowView& f, const void* a1, const void* a2) {
    auto g = std::make_unique<gsys::SunShadow>();
    std::vector<gsys::ShadowCascadeRecord> records(f.record_count);
    for (uint32_t k = 0; k < f.record_count; k++) records[k] = *to_gsys(f.records[k]);
    g->cascadeCount = f.cascade_count;
    g->boundingCalcType = static_cast<gsys::ShadowBoundingCalcType>(f.bounding_calc_type);
    g->pCascadeNear = f.cascade_near;
    g->samePointEpsilon = f.same_point_epsilon;
    g->pMargins = f.near_far_margin;
    g->recordCount = f.record_count;
    g->pRecords = records.data();
    g->hasLightFit = f.unk_1528;
    g->fitState = fit_state_of(*static_cast<const CascadeFitState*>(f.fit_state));
    nn::util::MatrixRowMajor4x3f v{};
    nn::util::MatrixRowMajor4x4f p{};
    std::memcpy(v.m, a1, sizeof v.m);
    std::memcpy(p.m, a2, sizeof p.m);
    g->SetupCascades(v, p);
    f.cascade_count = g->cascadeCount;
    for (uint32_t k = 0; k < f.record_count; k++) from_gsys(f.records[k], records[k]);
    using S = gsys::SunShadow;
    struct Pair { gsys::ShadowCascadeBoxTest box; uint64_t box_fn, sphere_fn; };
    static const Pair kPairs[] = {{&S::TestBoxPlanes, 0x83565d60u, 0x83565e40u}, {&S::TestBoxBounds, 0x83565ac0u, 0x83565bf0u},
                                  {&S::TestBoxLightFit, 0x83565260u, 0x835653f0u}, {&S::TestBoxRecordBounds, 0x835657b0u, 0x83565940u},
                                  {&S::TestBoxAll, 0x83565f10u, 0x83565f50u}};
    for (const Pair& q : kPairs)
        if (g->boxTest == q.box) f.box_test_fn = q.box_fn, f.sphere_test_fn = q.sphere_fn;
    f.box_test_adj = 0, f.sphere_test_adj = 0;
}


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

/// sun_shadow_view_update 0x80731040 via gsys::SunShadowModule::UpdateSunShadow on gsys objects holding the port
/// models' fields (the main view's sun shadow, its records and fit state), copied back after
void sun_shadow_view_update_libs(port::shadow::SunShadowModuleView& a, const port::shadow::SunShadowViewElement& v,
                                 const port::shadow::FocusMatrixObject& default_camera, const float projection[16]) {
    namespace ps = port::shadow;
    const ps::DepthShadowConfig& cfg = *a.config;
    auto param = std::make_unique<gsys::DepthShadowParam>();
    param->enableSunShadow = cfg.unk_4e0, param->writeLightDirection = cfg.unk_600;
    param->createDepthShadow = cfg.create_depth_shadow, param->disableFlags = cfg.unk_19f8;
    param->clipPlaneMask = cfg.clip_plane_mask;
    for (int k = 0; k < 4; k++) {
        const auto& cp = cfg.clip_planes[k];
        param->clipPlanes[k].normal = {cp.normal[0], cp.normal[1], cp.normal[2]};
        param->clipPlanes[k].d = cp.d;
        param->cascadeNear[k].value = cfg.cascade_near[k];
    }
    param->shadowBias = cfg.shadow_bias, param->viewMaskEnable = cfg.unk_1b98, param->multiplyInverseView = cfg.unk_1bd8;
    param->cascadeFar = cfg.cascade_far, param->lispsmNearScale = cfg.lispsm_near_scale;
    param->lispsmFarScale = cfg.lispsm_far_scale;

    ps::SunShadowView& f = a.shadows[0];
    auto shadow = std::make_unique<gsys::SunShadow>();
    std::vector<gsys::ShadowCascadeRecord> records(f.record_count);
    for (uint32_t k = 0; k < f.record_count; k++) records[k] = *to_gsys(f.records[k]);
    shadow->cascadeCount = f.cascade_count;
    shadow->allocArg = f.unk_270;
    shadow->boundingCalcType = static_cast<gsys::ShadowBoundingCalcType>(f.bounding_calc_type);
    shadow->lispsmNearOffset = f.lispsm_near_offset, shadow->lispsmFarOffset = f.lispsm_far_offset;
    shadow->pCascadeNear = f.cascade_near;
    shadow->samePointEpsilon = f.same_point_epsilon;
    shadow->pMargins = f.near_far_margin;
    shadow->recordCount = f.record_count, shadow->pRecords = records.data();
    shadow->target.viewOverride = f.unk_4a8;
    shadow->hasLightFit = f.unk_1528;
    shadow->fitState = fit_state_of(*static_cast<const ps::CascadeFitState*>(f.fit_state));

    auto receiver = std::make_unique<gsys::LightDirectionReceiver>();
    std::vector<gsys::LightDirectionRecord> receiver_records;
    if (a.light_dir_receiver) {
        receiver->flags = a.light_dir_receiver->flags;
        receiver->recordCount = a.light_dir_receiver->record_count;
        receiver_records.resize(receiver->recordCount);
        receiver->pRecords = receiver_records.data();
    }
    static_assert(sizeof(ps::ShadowClipPlaneEntry) == sizeof(gsys::ShadowClipPlane));
    auto module = std::make_unique<gsys::SunShadowModule>();
    module->pParam = param.get();
    module->pLightReceiver = a.light_dir_receiver ? receiver.get() : nullptr;
    module->flags = a.flags;
    module->shadowCount = a.shadow_count, module->pShadows = shadow.get();
    module->pLightSource = reinterpret_cast<gsys::ShadowLightSource*>(a.light_source);
    module->viewEnable = a.view_enable, module->viewMask = a.view_mask;
    module->overrideEnable = a.override_on;
    module->overrideShadowView = a.override_shadow, module->overrideMaskView = a.override_view;
    module->splitOffset = a.split_offset;
    module->pOverrideA = a.override_a, module->pOverrideB = a.override_b;
    std::memcpy(module->overrideCamera.m, a.override_camera, sizeof module->overrideCamera.m);
    std::memcpy(module->overrideProjection.m, a.override_projection, sizeof module->overrideProjection.m);
    module->clipPlaneCount = a.clip_plane_count;
    module->pClipPlanes = const_cast<gsys::ShadowClipPlane*>(reinterpret_cast<const gsys::ShadowClipPlane*>(a.clip_planes));

    // (the camera holder: its camera objects hold their 3x4 at +8 as sead::Camera does; the projections are the
    // block's 4x4)
    // (the projection: a direct projection of the 4x4 the ranges block holds; the engine's sead projection objects
    // are not mirrored)
    sead::DirectProjection fixed;
    {
        nn::util::MatrixRowMajor4x4f mtx{};
        std::memcpy(mtx.m, projection, sizeof mtx.m);
        fixed.SetDirectMatrix(mtx, 0, 0, 1.0f, 0.0f);
    }
    const ps::FocusOwner& o = *v.holder;
    auto holder = std::make_unique<gsys::ShadowCameraHolder>();
    auto attachment = std::make_unique<gsys::ShadowCameraAttachment>();
    holder->pCamera = reinterpret_cast<const sead::Camera*>(o.transform);
    holder->pProjection = o.projection ? &fixed : nullptr;
    holder->flags = o.flags;
    holder->targetFlags = o.unk_8e9;
    if (o.attachment) {
        std::memcpy(attachment->view.m, o.attachment + 0x10, sizeof attachment->view.m);
        const void* p = nullptr;
        std::memcpy(&p, o.attachment + 0x160, sizeof p);
        attachment->pProjection = p ? &fixed : nullptr;
        holder->pAttachment = attachment.get();
    }
    gsys::SunShadowViewElement element;
    element.viewIndex = v.index;
    element.pHolder = holder.get();

    ViewUpdateCtx ctx;
    ctx.light.directionCount = hr::hooks().light.direction_count;
    ctx.light.pDirections = reinterpret_cast<const nn::util::Float3*>(hr::hooks().light.directions);
    ctx.camera = reinterpret_cast<const sead::Camera*>(&default_camera);
    ctx.projection = &fixed;
    struct Scope {
        explicit Scope(ViewUpdateCtx* c) { g_view_update = c; }
        ~Scope() { g_view_update = nullptr; }
    } scope(&ctx);
    module->UpdateSunShadow(element);

    a.view_mask = module->viewMask;
    f.cascade_count = shadow->cascadeCount;
    f.lispsm_near_offset = shadow->lispsmNearOffset, f.lispsm_far_offset = shadow->lispsmFarOffset;
    f.unk_4a8 = shadow->target.viewOverride;
    f.unk_1528 = shadow->hasLightFit;
    {
        auto& state = *static_cast<ps::CascadeFitState*>(f.fit_state);
        std::memcpy(state.view, shadow->fitState.lightView.m, sizeof state.view);
        std::memcpy(state.proj, shadow->fitState.lightProj.m, sizeof state.proj);
        state.fit_type = shadow->fitState.fitType;
    }
    for (uint32_t k = 0; k < f.record_count; k++) from_gsys(f.records[k], records[k]);
    using S = gsys::SunShadow;
    struct Pair { gsys::ShadowCascadeBoxTest box; uint64_t box_fn, sphere_fn; };
    static const Pair kPairs[] = {{&S::TestBoxPlanes, 0x83565d60u, 0x83565e40u}, {&S::TestBoxBounds, 0x83565ac0u, 0x83565bf0u},
                                  {&S::TestBoxLightFit, 0x83565260u, 0x835653f0u}, {&S::TestBoxRecordBounds, 0x835657b0u, 0x83565940u},
                                  {&S::TestBoxAll, 0x83565f10u, 0x83565f50u}};
    for (const Pair& q : kPairs)
        if (shadow->boxTest == q.box) f.box_test_fn = q.box_fn, f.sphere_test_fn = q.sphere_fn, f.box_test_adj = 0, f.sphere_test_adj = 0;
    if (a.light_dir_receiver)
        for (uint32_t k = 0; k < receiver->recordCount; k++) {
            ps::LightDirRecord& r = a.light_dir_receiver->records[k];
            std::memcpy(r.direction, &receiver_records[k].direction, sizeof r.direction);
            r.unk_fd0 = receiver_records[k].directionW;
        }
}
}  // namespace hr::port::shadow

namespace nn::os {
/// (the texture view manager's mutex: hr's is unshared)
void LockMutex(MutexType*) {}
void UnlockMutex(MutexType*) {}
}  // namespace nn::os

namespace gsys {
/// The light source's sun light: the light block's directions (hr's model of L after its virtual +0x88)
SunLight* GetSunLight(ShadowLightSource*) { return &hr::port::shadow::view_update_ctx().light; }
/// L's virtual +0x88: its directions are the light block's already
void UpdateSunLightView(SunLight*, SunLightViewArgs*, u32) {}
/// pass_sun_shadow_alloc 0x80669460 (the override path): hr allocates its own target
void AllocateSunShadowTarget(SunShadowTarget*, const void*, s32, u32) {}
// (gsys::SunShadowTarget::SyncViews, f_807319e0, runs on the view update's target; hr does not run the shadow target:
// its outputs are the bind block's, and the graphics system it syncs with is inert here: an empty view source, no
// default view, a manager without slots)
TextureViewManager& GetTextureViewManager() {
    static TextureViewManager manager;
    return manager;
}
const ShadowViewSource& GetShadowViewSource() {
    static const ShadowViewSource source;
    return source;
}
const void* GetDefaultShadowView() { return nullptr; }
void RefreshDepthView(ShadowDepthViewInfo*, const void*) {}
s32 TextureViewManager::RegisterView(const ShadowViewDescriptor&, const void*, const void*, const char*, u32) { return -1; }
/// [g_84cb5840] / [g_84cb5848]: the default camera and projection objects
const sead::Camera& GetDefaultCamera() { return *hr::port::shadow::view_update_ctx().camera; }
sead::Projection& GetDefaultProjection() { return *hr::port::shadow::view_update_ctx().projection; }
}  // namespace gsys

namespace hr::port::shadow {
// ---- view_slots_shadow_bind's cascade part
namespace {
/// What UpdateCameraView / GetCameraViewUserData hand back during one bind (its thread's)
struct BindCtx {
    view::CameraViewArray* views = nullptr;
    const uint64_t* unk_470 = nullptr;
};
thread_local BindCtx* g_bind = nullptr;
}  // namespace
BindCtx& bind_ctx() {
    if (!g_bind) throw std::runtime_error("a cascade bind engine function called outside the bind");
    return *g_bind;
}

/// view_slots_shadow_bind 0x803594d0..0x803596e0 via gsys::SunShadowModule::BindCascadeCameras on a gsys module
/// holding A's fields and the main view's sun shadow and records (copied back after; their box functions the
/// engine's two, non-virtual). The cascade cameras are sead::DirectCamera (the engine's vfunc +0x20, f_8025d0a0,
/// copies +0x38 to +8 as DirectCamera does); the projection slots have the engine layout sead::DirectProjection
/// describes (only its non-virtual matrix set is called on them)
void sun_shadow_cascade_cameras_bind_libs(SunShadowModuleView& a, sead::DirectCamera* cameras,
                                          view::CameraViewArray& views, const uint64_t* unk_470) {
    const DepthShadowConfig& cfg = *a.config;
    auto param = std::make_unique<gsys::DepthShadowParam>();
    param->enableSunShadow = cfg.unk_4e0, param->createDepthShadow = cfg.create_depth_shadow;
    param->disableFlags = cfg.unk_19f8;

    SunShadowView& f = a.shadows[0];
    auto shadow = std::make_unique<gsys::SunShadow>();
    std::vector<gsys::ShadowCascadeRecord> records(f.record_count);
    for (uint32_t k = 0; k < f.record_count; k++) {
        const CascadeFitRecord& r = f.records[k];
        // (the records past the cascade count are not fitted (SunShadow::FitCascades): their box function is not called)
        if ((int32_t)k < f.cascade_count && ((r.box_fn[0] != kFitBoxFn && r.box_fn[0] != kPlainBoxFn) || (r.box_fn[1] & 1)))
            throw std::runtime_error("not ported: the box function " + std::to_string(r.box_fn[0]));
        records[k] = *to_gsys(r);
    }
    shadow->cascadeCount = f.cascade_count;
    shadow->lispsmNearOffset = f.lispsm_near_offset;
    shadow->lispsmFarOffset = f.lispsm_far_offset;
    shadow->mapDivisor = f.unk_310;
    shadow->target.mapWidth = f.unk_408;
    shadow->target.mapHeight = f.unk_428;
    shadow->recordCount = f.record_count;
    shadow->pRecords = records.data();

    static_assert(sizeof(ShadowCascadeProjection) == sizeof(sead::DirectProjection));
    auto module = std::make_unique<gsys::SunShadowModule>();
    module->pParam = param.get();
    module->viewEnable = a.view_enable;
    module->shadowCount = 1, module->pShadows = shadow.get();   // (the main view's: view 0)
    module->cameraStride = a.camera_stride, module->cameraCount = a.camera_count, module->pCameras = cameras;
    module->projectionStride = a.projection_stride, module->projectionCount = a.projection_count;
    module->pProjections = reinterpret_cast<sead::DirectProjection*>(a.projections);
    gsys::SunShadowViewElement element;
    element.viewIndex = 0;

    BindCtx ctx{&views, unk_470};
    struct Scope {
        explicit Scope(BindCtx* c) { g_bind = c; }
        ~Scope() { g_bind = nullptr; }
    } scope(&ctx);
    module->BindCascadeCameras(element);

    f.cascade_count = shadow->cascadeCount;
    for (uint32_t k = 0; k < f.record_count; k++) from_gsys(f.records[k], records[k]);
}
}  // namespace hr::port::shadow

namespace gsys {
/// view_camera_set 0x8035a410 (the cascade bind's) on its port: the cascade projection is the port's slot
void UpdateCameraView(SunShadowViewElement&, u32 index, const nn::util::MatrixRowMajor4x3f& view,
                      sead::Projection& projection, const nn::util::MatrixRowMajor4x3f& cullView, const void* pUserData) {
    using hr::port::view::Mtx34;
    static_assert(sizeof(Mtx34) == sizeof(nn::util::MatrixRowMajor4x3f));
    hr::port::view::view_camera_set(*hr::port::shadow::bind_ctx().views, index, reinterpret_cast<const Mtx34*>(&view),
                                    &projection, reinterpret_cast<const Mtx34*>(&cullView),
                                    static_cast<const uint64_t*>(pUserData));
}
/// [g_84ca23c0]: the bind block's word
const void* GetCameraViewUserData() { return hr::port::shadow::bind_ctx().unk_470; }
}  // namespace gsys

namespace hr::port::view {
/// sead_persp_proj_inline_b 0x8035a8c0 on its port (hr/shadow_frustum.h): F in the engine's bytes kept per view
void sead_persp_proj_inline_b(Frustum& f, const Mtx34* camera, const void* projection) {
    hr::HookCtx& h = hr::hooks();
    const size_t i = (size_t)(reinterpret_cast<const uint8_t*>(&f) - reinterpret_cast<const uint8_t*>(&h.views[0].frustum)) / sizeof(CameraView);
    if (i >= h.frustums->size()) throw std::runtime_error("sead_persp_proj_inline_b: a frustum past the views");
    uint8_t* b = (*h.frustums)[i].data();
    hr::shadow_frustum_set(b, &camera->rows[0][0], const_cast<void*>(projection), h.k);
    std::memcpy(&f.view, b + 0xa8, 0x30), std::memcpy(&f.inverse_view, b + 0xd8, 0x30);
    for (int k = 0; k < 6; k++) std::memcpy(f.world_planes[k].normal, b + 0x1f0 + 0x10 * k, 12), std::memcpy(&f.world_planes[k].d, b + 0x1fc + 0x10 * k, 4);
    std::memcpy(f.world_min, b + 0x250, 12), std::memcpy(f.world_max, b + 0x25c, 12);
    f.flags = b[0x268];
}
/// f_8035a710 (view_main_records_set's tail call): not ported; hr does not run view_main_records_set (the linker
/// needs the hook with view_camera_set's unit)
void pipeline_frustum_tail(void*, Frustum*) { throw std::runtime_error("not ported: f_8035a710 (view_main_records_set's tail)"); }
/// mtx34_inverse 0x8035d5a0 (view_camera_set's bl at 0x8035a6f8) via nn::util::MatrixInverse
void mtx34_inverse(Mtx34& out, const Mtx34& in) {
    nn::util::MatrixRowMajor4x3f src{}, dst{};
    std::memcpy(src.m, in.rows, sizeof src.m);
    if (nn::util::MatrixInverse(&dst, src)) std::memcpy(out.rows, dst.m, sizeof dst.m);
}
}  // namespace hr::port::view

namespace hr {

struct ShadowPort::State {
    port::shadow::SunShadowView f;
    port::shadow::CascadeFitState fit_state;
    std::vector<port::shadow::CascadeFitRecord> records;
    std::vector<float> splits, margins;
    std::vector<std::unique_ptr<port::shadow::ShadowBodyPolygon[]>> polygons;
    std::vector<std::unique_ptr<port::shadow::ShadowBodyPolygon*[]>> items;
    std::vector<std::unique_ptr<float[][3]>> vertices;
    // (the split update's objects)
    port::shadow::SunShadowQuality q;
    std::unique_ptr<port::shadow::SplitContext> k;
    std::vector<port::shadow::SplitSunShadow> shadows;
    std::vector<port::shadow::SplitCascadeRecord> split_records;
    std::vector<port::shadow::SplitClipPlane> clip_planes;
    std::vector<float> split_splits;
    std::vector<uint32_t> split_margins;
    port::shadow::SunFocusView q_views[4];
    port::shadow::SplitCamera camera;
    port::shadow::SplitDepthRange range;
    std::unique_ptr<port::shadow::SplitDepthSource> source;
    port::shadow::SplitB28 b28;
    std::vector<port::shadow::SplitB28Record> b28_records;
    // (the focus smoothing's)
    gsys::FocusSet d;
    gsys::FocusView d_views[4];
    // (the view update's: A, its config, V's holder and its matrices, the light's directions, the clip entries)
    port::shadow::SunShadowModuleView a;
    port::shadow::DepthShadowConfig cfg;
    std::unique_ptr<port::shadow::FocusOwner> holder = std::make_unique<port::shadow::FocusOwner>();
    port::shadow::FocusMatrixObject vu_transform, vu_default;
    alignas(8) uint8_t vu_attachment[0x168] = {};
    float light_dirs[8][3] = {};
    std::vector<port::shadow::ShadowClipPlaneEntry> clip_entries;
    port::shadow::LightDirReceiver receiver;
    uint64_t dummy[4] = {};   // (an object whose address stands for one the hooks take the results of)
    // (the bind's: the cascade cameras and projections (with their vtables' guest words), E's views and their F)
    std::vector<sead::DirectCamera> cameras;
    std::vector<port::shadow::ShadowCascadeProjection> projections;
    std::vector<std::array<uint64_t, 13>> proj_vtables;
    std::vector<port::view::CameraView> views;
    std::vector<std::array<uint8_t, 0x270>> frustums;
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
    auto attachment = std::make_unique<gsys::ShadowCameraAttachment>();
    std::memcpy(&attachment->view, b + 0x108, sizeof attachment->view);
    auto owner = std::make_unique<gsys::ShadowCameraHolder>();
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
    namespace ps = port::shadow;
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
    get(b, 0x98, o.fit_state.view), get(b, 0x98 + 0x30, o.fit_state.proj), get(b, 0x98 + 0x70, o.fit_state.fit_type);
    o.splits.assign(17, 0), o.margins.assign(16, 0);
    std::memcpy(o.splits.data(), b + 0x110, 0x40), std::memcpy(o.margins.data(), b + 0x150, 0x40);
    o.records.assign(nrec, {});
    for (uint32_t k = 0; k < nrec; k++) {
        const uint8_t* r = b + kHead + k * kRec;
        ps::CascadeFitRecord& R = o.records[k];
        get(r, 0x38, R.sphere_fn), get(r, 0x48, R.box_fn), get(r, 0x70, R.matrix_calc_type);
        get(r, 0x80 + 0x48, R.body.current), get(r, 0x80 + 0x4c, R.body.corners), get(r, 0x80 + 0xac, R.body.diameter);
        get(r, 0x130, R.same_point_epsilon), get(r, 0x138, R.corner_min), get(r, 0x144, R.near_distance);
        get(r, 0x148, R.corner_max), get(r, 0x154, R.far_distance), get(r, 0x158, R.light_view), get(r, 0x188, R.light_proj);
        get(r, 0x1c8, R.warp_view), get(r, 0x1f8, R.warp_proj), get(r, 0x238, R.planes_view), get(r, 0x268, R.planes_proj);
        get(r, 0x2e8, R.camera_view), get(r, 0x318, R.camera_proj), get(r, 0x358, R.boxes);
        get(r, 0x490, R.planes.plane_count), get(r, 0x494, R.planes.planes), get(r, 0x614, R.fit_type);
        get(r, 0x618, R.fit_offset), get(r, 0x620, R.fit_scale);
        // (the body's lists: the capacities and counts as read, the storage host memory)
        const uint8_t* bl = r + 0x628;
        for (int l = 0; l < 3; l++, bl += 8 + kItems * 8) {   // (lists 0, 1, then the cut segments' list)
            ps::ShadowBodyPolygonList& L = l < 2 ? R.body.lists[l] : R.body.segments;
            get(bl, 0, L.capacity), get(bl, 4, L.count);
            if (L.capacity > kItems) return why = "a body list's capacity is past the block's", false;
            if (!L.capacity) continue;
            auto polys = std::make_unique<ps::ShadowBodyPolygon[]>(L.capacity);
            auto items = std::make_unique<ps::ShadowBodyPolygon*[]>(L.capacity);
            for (uint32_t i = 0; i < L.capacity; i++) {
                ps::ShadowBodyPolygon& P = polys[i];
                get(bl, 8 + 8 * i, P.capacity), get(bl, 8 + 8 * i + 4, P.count);
                auto v = std::make_unique<float[][3]>(P.capacity ? P.capacity : 1);
                P.vertices = v.get();
                o.vertices.push_back(std::move(v));
                items[i] = &P;
            }
            L.items = items.get();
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
        std::memcpy(&o.q, sb, 0x108);
        o.k = std::make_unique<ps::SplitContext>();
        o.q.context = o.k.get();
        std::memcpy(o.q_views, sb + 0x130, sizeof o.q_views);
        if (o.q.view_count == 0 || o.q.view_count > 4) return why = "Q's view count is past the block's", false;
        o.q.views = o.q_views;
        float focus = 0;
        if (focus_stage(focus_block, o, focus, why)) {
            out.focus_run = true, out.focus = focus;
            o.q_views[view < o.q.view_count ? view : 0].focus = focus;   // (the env update's copy, 0x804987f0..)
        } else if (!why.empty())
            return false;
        o.shadows.assign(ns, {});
        o.split_records.assign(nrec, {});
        for (uint32_t r = 0; r < nrec; r++) o.split_records[r].matrix_calc_type = o.records[r].matrix_calc_type;
        o.split_splits.assign(17, 0), o.split_margins.assign(16, 0);
        for (ps::SplitSunShadow& F : o.shadows)
            F.splits = o.split_splits.data(), F.margins = o.split_margins.data(), F.record_count = nrec, F.records = o.split_records.data();
        o.k->shadow_count = ns, o.k->shadows = o.shadows.data();
        o.clip_planes.assign(ncp ? ncp : 1, {});
        o.k->clip_plane_count = ncp, o.k->clip_planes = o.clip_planes.data();
        std::memcpy(&o.camera, sb + 0x170, 0x1e4);
        o.range.flags = rflags, o.range.depth_max = rmax;
        o.source = std::make_unique<ps::SplitDepthSource>();
        o.source->depth = src;
        o.b28_records.assign(nb ? nb : 1, {});
        o.b28.record_count = nb, o.b28.records = o.b28_records.data();
        // (sun_shadow_split_update 0x80492370 via gsys::SunShadowQuality::UpdateSplits: the port's split objects have the
        // engine's layout the gsys types describe; the camera block is the view's sead::Frustum)
        static_assert(sizeof(ps::SunShadowQuality) == sizeof(gsys::SunShadowQuality));
        static_assert(sizeof(ps::SplitContext) == sizeof(gsys::ShadowCalcContext));
        static_assert(sizeof(ps::SplitSunShadow) == sizeof(gsys::SunShadow));
        static_assert(sizeof(ps::SplitCascadeRecord) == sizeof(gsys::ShadowCascadeRecord));
        static_assert(sizeof(ps::SunFocusView) == sizeof(gsys::SunShadowFocusView));
        static_assert(sizeof(ps::SplitClipPlane) == sizeof(gsys::ShadowClipPlane));
        static_assert(sizeof(ps::SplitDepthRange) == sizeof(gsys::ShadowDepthRange));
        static_assert(sizeof(ps::SplitB28) == sizeof(gsys::ShadowLayoutTarget));
        static_assert(sizeof(ps::SplitB28Record) == sizeof(gsys::ShadowLayoutRecord));
        static_assert(offsetof(ps::SplitDepthSource, depth) == offsetof(gsys::ShadowDepthSource, depth));
        sead::Frustum camera{};
        std::memcpy(&camera, &o.camera, sizeof o.camera);
        reinterpret_cast<gsys::SunShadowQuality&>(o.q).UpdateSplits(
            view, camera, reinterpret_cast<const gsys::ShadowDepthRange*>(&o.range),
            *reinterpret_cast<const gsys::ShadowDepthSource*>(o.source.get()),
            hb ? reinterpret_cast<gsys::ShadowLayoutTarget*>(&o.b28) : nullptr);
        if (fi >= ns) return why = "the split block's sun shadow index is past its count", false;
        const ps::SplitSunShadow& F = o.shadows[fi];
        const int32_t m = F.cascade_count > 1 ? F.cascade_count : 1;
        map_size[0] = reinterpret_cast<const gsys::SunShadow&>(F).target.mapWidth;
        map_size[1] = reinterpret_cast<const gsys::SunShadow&>(F).target.mapHeight;
        n = F.cascade_count;
        for (int32_t k = 0; k < 16; k++) std::memcpy(&o.margins[k], &F.margins[k], 4);
        for (uint32_t r = 0; r < nrec; r++) o.records[r].matrix_calc_type = F.records[r].matrix_calc_type;
        uint16_t a234 = 0;
        get(b, 0x24, a234);
        out.splits_from_split = (a234 >> 1) & 1;
        if (out.splits_from_split) std::memcpy(o.splits.data(), F.splits, 17 * 4);
        for (int32_t k = 0; k < 16; k++) out.skip_limit[k] = o.k->cascade_skip_limit[2 * k];
        out.skip_count = std::min(m, 16), out.shadow_count = ns, out.split_run = true;
        if ((n > 1 ? n : 1) > 15) return why = "the split update's cascade count is past the host's", false;
    }
    ps::SunShadowView& f = o.f;
    f.cascade_count = n, f.bounding_calc_type = (ps::BoundingCalcType)bct, f.same_point_epsilon = eps;
    f.cascade_near = o.splits.data(), f.near_far_margin = o.margins.data();
    f.record_count = nrec, f.records = o.records.data(), f.unk_1528 = u1528, f.fit_state = &o.fit_state;
    g_depth_mode = out.depth_mode;
    HookCtx hc;
    struct Scope {
        HookCtx* h;
        explicit Scope(HookCtx* x) : h(x) { g_hooks = h; }
        ~Scope() { g_hooks = nullptr; }
    } scope(&hc);
    ps::SunShadowModuleView& a = o.a;
    try {
        if (more.view_update && more.light) {
            // (sun_shadow_view_update 0x80731040 whole on the view update's block: A, the config, V's holder, the light)
            const std::vector<uint8_t>& vb = *more.view_update;
            if (vb.size() < 0x270) return why = "the view update block is short", false;
            const uint8_t* c = vb.data();
            ps::DepthShadowConfig& cfg = o.cfg;
            cfg.unk_4e0 = c[0x130], cfg.unk_600 = c[0x131], cfg.create_depth_shadow = c[0x132], cfg.unk_19f8 = c[0x133];
            get(c, 0x134, cfg.clip_plane_mask);
            for (int k = 0; k < 4; k++) get(c, 0x138 + 0x10 * k, cfg.clip_planes[k].normal), get(c, 0x144 + 0x10 * k, cfg.clip_planes[k].d);
            get(c, 0x178, cfg.shadow_bias), cfg.unk_1b98 = c[0x17c], cfg.unk_1bd8 = c[0x17d];
            get(c, 0x180, cfg.lispsm_near_scale), get(c, 0x184, cfg.lispsm_far_scale), get(c, 0x188, cfg.cascade_near), get(c, 0x198, cfg.cascade_far);
            a.config = &cfg;
            get(c, 0x00, a.flags), get(c, 0x04, a.shadow_count);
            a.shadows = &f;   // (the main view's block: view 0 indexes F 0 whatever A+0x278 holds)
            a.light_source = c[0x08] ? &o.dummy : nullptr;
            a.override_on = c[0x09], a.override_shadow = (int8_t)c[0x0a], a.override_view = (int8_t)c[0x0b];
            get(c, 0x0c, a.view_enable), get(c, 0x10, a.view_mask), get(c, 0x14, a.split_offset);
            a.override_a = c[0x18] ? &o.dummy : nullptr, a.override_b = c[0x19] ? &o.dummy : nullptr;
            a.light_dir_receiver = c[0x1a] ? &o.receiver : nullptr;   // (its flags P+0x248 not handed over: 0, no write)
            get(c, 0x1c, a.clip_plane_count), get(c, 0x20, a.override_camera), get(c, 0x50, a.override_projection);
            if (a.clip_plane_count > 8) return why = "the clip plane entries are past the block's", false;
            o.clip_entries.assign(8, {});
            std::memcpy(o.clip_entries.data(), c + 0x90, 0x14 * 8);
            a.clip_planes = o.clip_entries.data();
            get(c, 0x248, a.camera_stride), get(c, 0x24c, a.camera_count), get(c, 0x250, a.projection_stride), get(c, 0x254, a.projection_count);
            get(c, 0x240, f.unk_270);
            f.target = &o.dummy;
            if (!c[0x1a1]) return why = "the view element has no holder O", false;
            ps::FocusOwner& O = *o.holder;
            O = {};
            get(c, 0x1b0, o.vu_transform.matrix), get(c, 0x210, o.vu_default.matrix);
            O.transform = c[0x1a2] ? &o.vu_transform : nullptr;
            O.projection = c[0x1a7] ? &o.dummy : nullptr;
            get(c, 0x1a4, O.flags), O.unk_8e9 = c[0x1a6];
            std::memset(o.vu_attachment, 0, sizeof o.vu_attachment);
            std::memcpy(o.vu_attachment + 0x10, c + 0x1e0, 0x30);
            if (c[0x1a8]) { const void* d = &o.dummy; std::memcpy(o.vu_attachment + 0x160, &d, sizeof d); }
            O.attachment = c[0x1a3] ? o.vu_attachment : nullptr;
            ps::SunShadowViewElement V;
            V.index = c[0x1a0], V.holder = &O;
            if (V.index != 0) return why = "the view update block is not the main view's", false;
            // (the light: L+0x1d8 and its directions)
            const std::vector<uint8_t>& lb = *more.light;
            if (lb.size() < 4 + 8 * 12) return why = "the light block is short", false;
            get(lb.data(), 0, hc.light.direction_count);
            std::memcpy(o.light_dirs, lb.data() + 4, sizeof o.light_dirs);
            if (hc.light.direction_count > 8) return why = "the light's directions are past the block's", false;
            hc.light.directions = o.light_dirs;
            // (F's state before the update: the ranges block's, less what the update writes: the splits (unless kept),
            // the fit state (with a light))
            const bool keep = a.flags & ps::ViewUpdateFlag::kKeepSplits;
            if (!keep) std::fill(o.splits.begin(), o.splits.end(), 0.0f);
            if (a.light_source) o.fit_state = {}, f.unk_1528 = 0;
            f.lispsm_near_offset = f.lispsm_far_offset = 0;
            ps::sun_shadow_view_update_libs(a, V, o.vu_default, proj);
            out.view_update_run = true;
            // (F's cull class functions; a non-virtual one resolves to itself)
            out.record_fns[0] = f.sphere_test_fn, out.record_fns[1] = f.sphere_test_adj;
            out.record_fns[2] = f.box_test_fn, out.record_fns[3] = f.box_test_adj;
            out.record_fns[4] = (f.sphere_test_adj & 1) ? 0 : f.sphere_test_fn;
            out.record_fns[5] = (f.box_test_adj & 1) ? 0 : f.box_test_fn;
        } else {
            ps::sun_shadow_cascade_ranges(f, view, proj);   // 0x80731464
            for (int32_t k = 0; k < f.cascade_count; k++)   // 0x807314c8..0x807314fc
                ps::sun_shadow_record_refit(o.records[(uint32_t)k < f.record_count ? k : 0]);
        }
    } catch (const std::exception& e) {
        return why = e.what(), false;
    }
    out.planes.resize(nrec);
    for (uint32_t k = 0; k < nrec; k++) {
        out.planes[k].planeCount = o.records[k].planes.plane_count;
        std::memcpy(out.planes[k].planes, o.records[k].planes.planes, sizeof(out.planes[k].planes));
    }
    out.cascade_count = f.cascade_count, out.fit_type = o.fit_state.fit_type;
    gsys::SunShadowCullSet& cl = out.cull;
    cl.cascadeCount = f.cascade_count;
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
        get(r, 0x358, o.records[k].boxes), get(r, 0x478, o.records[k].union_box);
    }
    get(bd, 0x0c, f.unk_310), get(bd, 0x14, f.unk_408), get(bd, 0x18, f.unk_428);
    if (out.split_run) f.unk_408 = map_size[0], f.unk_428 = map_size[1];
    hc.bias = reinterpret_cast<const float*>(bd + 0x40);
    std::memcpy(hc.k.got, bd + 0x80, sizeof hc.k.got);
    get(bd, 0x1c, hc.k.depth_mode);
    uint64_t unk_470 = 0;
    get(bd, 0x38, unk_470);
    // (the cascade cameras and projections at the bind's indices)
    const int32_t nb = f.cascade_count;
    if (nb > 4) return out.bind_left = "more than 4 cascades (the block's)", true;
    size_t ncam = 1, nproj = 1;
    for (int32_t k = 0; k < nb; k++) {
        const uint32_t vw = 0;   // (the main view's)
        const int64_t ci = ((uint64_t)k < a.camera_count && (uint32_t)a.camera_stride > vw) ? vw + (int64_t)(int32_t)((uint32_t)a.camera_stride * (uint32_t)k) : 0;
        uint32_t pj = 0;
        get(bd, 0x130 + 4 * k, pj);
        ncam = std::max(ncam, (size_t)ci + 1), nproj = std::max(nproj, (size_t)pj + 1);
        uint64_t fn = 0;
        get(bd, 0x6c0 + 8 * k, fn);
        if (fn != kCascadeCameraUpdate) return out.bind_left = "a cascade camera's vfunc +0x20 is not f_8025d0a0", true;
    }
    if (ncam > 64 || nproj > 64) return why = "a cascade slot index past the host's", false;
    o.cameras.assign(ncam, {}), o.projections.assign(nproj, {});
    o.proj_vtables.assign(nproj, {});
    for (int32_t k = 0; k < nb; k++) {
        uint32_t pj = 0;
        get(bd, 0x130 + 4 * k, pj);
        const uint8_t* s = bd + 0x140 + 0x160 * k;
        std::memcpy(&o.projections[pj], s, 0xf8);
        std::memcpy(o.proj_vtables[pj].data(), s + 0xf8, 13 * 8);
        o.projections[pj].vtable = reinterpret_cast<uint64_t>(o.proj_vtables[pj].data());
    }
    a.projections = o.projections.data();
    // (E's views: view_camera_set reads each one's +0x468 / +0x46a and writes the rest; F kept in the engine's bytes)
    o.views.assign(more.e_view_count, {});
    o.frustums.assign(more.e_view_count, {});
    for (uint32_t i = 0; i < more.e_view_count; i++) {
        const uint8_t* v = more.e_views + 0x480ull * i;
        get(v, 0x468, o.views[i].plane_flags), o.views[i].flags = v[0x46a];
        std::memcpy(o.frustums[i].data(), v + 0x60, 0x270);
    }
    hc.views = o.views.data(), hc.frustums = &o.frustums;
    port::view::CameraViewArray arr;
    arr.view_count = more.e_view_count, arr.views = o.views.data();
    try {
        ps::sun_shadow_cascade_cameras_bind_libs(a, o.cameras.data(), arr, &unk_470);
    } catch (const std::exception& e) {
        return out.bind_left = e.what(), true;
    }
    out.bind_run = true;
    {
        for (int32_t k = 0; k < nb; k++) {
            const uint32_t i = (uint32_t)k + 5;
            const port::view::CameraView& w = o.views[i];
            // (the cascade camera: F+0x108 and near / far)
            if (k < 3) std::memcpy(out.cascade_cameras[k], o.frustums[i].data() + 0x108, 0x40), std::memcpy(&out.cascade_cameras[k][16], o.frustums[i].data() + 0x1c8, 8);
            // (the cascade's transform: F+0x148 times the view)
            nn::util::MatrixRowMajor4x4f pr{};
            nn::util::MatrixRowMajor4x3f vw{};
            std::memcpy(pr.m, o.frustums[i].data() + 0x148, sizeof pr.m);
            std::memcpy(vw.m, w.view.rows, sizeof vw.m);
            std::memcpy(out.proj[k], pr.m, sizeof pr.m);
            const nn::util::MatrixRowMajor4x4f vp = gsys::MultiplyProjView(pr, vw);
            std::memcpy(out.view_proj[k], vp.m, sizeof vp.m);
        }
    }

    // ---- ubo_shadow_cascade_write's cascade words via gsys::CalcShadowCascadeWords
    if (!more.words) return out.bind_left = "no cascade words block", true;
    if (more.words->size() < 0x80) return why = "the cascade words block is short", false;
    gsys::ShadowCascadeWordsInput win{};
    const ps::DepthShadowConfig& cfg = *a.config;
    win.enabled = cfg.create_depth_shadow == 1 && cfg.unk_4e0 == 1 && !(cfg.unk_19f8 & 1) && ((a.view_enable & 1u) != 0u);
    win.multiplyInverseView = cfg.unk_1bd8 == 1;
    const ps::SunShadowView& fv = a.shadows[0];
    win.cascadeCount = fv.cascade_count;
    win.recordCount = fv.record_count;
    std::vector<nn::util::MatrixRowMajor4x4f> tex_mats(fv.record_count);
    for (uint32_t k = 0; k < fv.record_count; k++) std::memcpy(tex_mats[k].m, fv.records[k].tex_matrix, sizeof tex_mats[k].m);
    win.pTexMatrices = tex_mats.data();
    win.pCascadeNear = fv.cascade_near;
    win.splitOffset = (a.override_on & 1) ? a.split_offset : 0.0f;
    win.mapWidth = fv.unk_408;
    win.mapHeight = fv.unk_428;
    win.shadowBias = cfg.shadow_bias;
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
void RenderPipeline::SetupQueues() {}
void RenderPipeline::UpdateViews(const RenderViewUpdateArg&) {}
void RenderPipelineManager::WaitForPipelines() {}
void RenderPipeline::UpdateViewFlags(RmViewRecord&) {}
void RenderPipeline::UpdateViewSlot(u8) {}
void RenderPipelineListener::NotifyViewJob(u32) {}
void SunShadowModule::BindViewSlots(RmViewRecord&) {}
void SunShadowModule::UpdateViewShadow(RmViewRecord&) {}
void ViewItemRenderer::UpdateView(RmViewRecord&) {}
void RenderViewHelper::UpdateView(RmViewRecord&, u32) {}
void WriteSmallViewBlock(SmallViewBlock*) {}
void UpdateViewItem(void*, u8, const RenderViewCamera*, const void*, const void*, f32, f32, f32, f32) {}
void UpdateObject3100(void*, u8, const RenderViewCamera*, const void*, const void*, f32, f32, f32, f32) {}
void UpdateObject3b70(void*, u8, const RenderViewCamera*, const void*) {}
void UpdateObject3108(void*) {}
}  // namespace gsys
namespace nn::os {
void YieldThread() {}
u64 GetTlsValue(TlsSlot) { return 0; }
s32 GetCurrentCoreNumber() { return 0; }
}  // namespace nn::os

// sead's heap allocation (the libs delegates' clone; not reached)
void* operator new(std::size_t, sead::Heap*, s32) { std::abort(); }
