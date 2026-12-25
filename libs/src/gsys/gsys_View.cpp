#include "gsys/gsys_View.h"

#include <cstring>

#include "agl/agl_DrawContext.h"
#include "agl/agl_ViewCamera.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_Occluder.h"
#include "gsys/gsys_SunShadow.h"
#include "nn/util/util_Math.h"
#include "nn/util/util_Matrix.h"
#include "nn/util/util_Memory.h"
#include "sead/sead_Frustum.h"

namespace gsys {

void InitSceneClocks(SceneClocks& clocks) {
    for (SceneClock& c : clocks.clocks) {
        c.period = 120.0f;
        c.time = 0.0f;
    }
}

void SetDefaultSceneClockPeriods(SceneClocks& clocks) {
    clocks.clocks[0].period = 600.0f;
    clocks.clocks[1].period = 3600.0f;
    clocks.clocks[2].period = 216000.0f;
}

bool SetSceneClockScale(SceneClocks& clocks, u8 gateByte, u32 pauseFlag) {
    if (((gateByte >> ResolutionUpdateGateBit) & 1u) == 0) return false;
    clocks.timeScale = (pauseFlag & TimeStopFlag) != 0 ? 0.0f : 1.0f;
    clocks.flags |= SceneClockFlag::kScaleSet;
    return true;
}

void AdvanceSceneClocks(SceneClocks& clocks, f32 frameStep) {
    const bool stopped = (clocks.flags & SceneClockFlag::kStopStep) != 0 &&
                         ((clocks.flags3b18 >> SceneClockFlag::kStopStepOverrideBit) & 1u) == 0;
    const f32 scale = stopped ? 0.0f : clocks.timeScale;
    const f32 step = frameStep * scale;
    clocks.frameStep = step;
    for (SceneClock& c : clocks.clocks) c.Advance(step);
    clocks.stepCopy35c0 = step;
    clocks.stepCopyD10 = step;
    clocks.stepCopy1b30 = step;
}

void CopyBlockMembers(const agl::UniformBlock& src, const agl::UniformBlock& dst, const BlockMemberCopyArgs& args) {
    using Args = BlockMemberCopyArgs;
    u32 dstCopy = args.dstCopy == Args::CurrentCopy ? args.srcCopy : args.dstCopy;
    if (dstCopy == Args::CurrentCopy) dstCopy = dst.GetCurrentCopy();
    const u32 srcCopy = args.srcCopy == Args::CurrentCopy ? src.GetCurrentCopy() : args.srcCopy;
    const s32 dstElement = args.dstElement == Args::SourceElement ? args.srcElement : args.dstElement;

    const agl::UniformBlockMember& first = src.GetLayout()->pMembers[args.srcFirst];
    const agl::UniformBlockMember& last = src.GetLayout()->pMembers[args.srcLast];
    const u32 lastSize = last.elementWords * last.count * sizeof(u32);
    const s32 size = static_cast<s32>(last.offset - first.offset + lastSize);
    const u8* pSrc = src.GetElementAddress(srcCopy, args.srcElement);
    u8* pDst = dst.GetElementAddress(dstCopy, dstElement);
    std::memcpy(pDst + dst.GetLayout()->pMembers[args.dstFirst].offset, pSrc + first.offset, static_cast<usize>(size));
}

void WriteViewBlockClocks(const agl::UniformBlock& block, const SceneClocks& clocks, u32 frameCounter) {
    if (block.GetCpuAddress() == nullptr) return;
    const f32 phases[4] = {
        clocks.clocks[0].time / clocks.clocks[0].period,
        clocks.clocks[1].time / clocks.clocks[1].period,
        clocks.clocks[2].time / clocks.clocks[2].period,
        clocks.clocks[3].time / clocks.clocks[3].period,
    };
    nn::util::CopyMemory(block.GetCpuAddress() + block.GetLayout()->pMembers[ViewBlockClockMember].offset, phases,
                         sizeof(phases));
    const u64 frame = frameCounter;
    nn::util::CopyMemory(block.GetCpuAddress() + block.GetLayout()->pMembers[ViewBlockFrameMember].offset, &frame,
                         sizeof(frame));
}

void CopyViewClocks(const agl::UniformBlock& mainBlock, const agl::UniformBlock& viewBlock) {
    BlockMemberCopyArgs args;
    args.srcFirst = args.srcLast = args.dstFirst = ViewBlockClockMember;
    CopyBlockMembers(mainBlock, viewBlock, args);
}

void UpdateViewPoolClocks(const RenderViewCamera* pCameras, s32 cameraCount, u32 view) {
    if (view == 0) return;
    const u32 index = view < static_cast<u32>(cameraCount) ? view : 0;
    CopyViewClocks(pCameras[0].viewBlock, pCameras[index].viewBlock);
}

void WriteViewCameraDepthGrid(const agl::UniformBlock& block,
                              const GridOccluder* pOccluder,
                              const DepthGridStaging* pDepthGrid) {
    auto& grid = *reinterpret_cast<DepthGridStaging*>(block.GetCpuAddress() +
                                                      block.GetLayout()->pMembers[ViewBlockDepthGridMember].offset);
    if (pOccluder != nullptr && pDepthGrid != nullptr) {
        std::memcpy(&grid, pDepthGrid, sizeof(grid));
        return;
    }
    // No occluder: one cell of depth 0
    grid = {};
    grid.width = 1;
    grid.height = 1;
    grid.invWidth = 1.0f;
    grid.invHeight = 1.0f;
}

void SmoothViewFocus(FocusSet& set, u32 viewIndex, const agl::lyr::Layer* pOwner, f32 step) {
    if (pOwner == nullptr || pOwner->pCamera == nullptr) return;
    FocusView& r = set.pViews[viewIndex < set.viewCount ? viewIndex : 0u];
    const f32 weight = 1.0f - nn::util::math::pow(1.0f - set.smoothing, step);
    r.smoothed = nn::util::math::fma(r.target - r.smoothed, weight, r.smoothed);
    if (set.mode == FocusMode::kDirect) {
        r.focus = r.direct;
    } else if (set.mode == FocusMode::kSmoothed) {
        r.focus = r.smoothed;
    }

    // The owner's view: its attachment's when it has one in use (unless flags bit 1), else its camera's
    const nn::util::MatrixRowMajor4x3f* pView = &pOwner->pCamera->getViewMatrix();
    if ((set.flags & 2) == 0) {
        if (const agl::lyr::LayerAttachment* pAttachment = pOwner->GetUsedAttachment()) pView = &pAttachment->view;
    }

    // The eye and the view's z axis in world space
    nn::util::MatrixRowMajor4x3f inverse{};
    nn::util::MatrixInverse(&inverse, *pView);
    const nn::util::Float3 eye = {inverse.m[0][3], inverse.m[1][3], inverse.m[2][3]};
    const nn::util::Float3 axis = {inverse.m[0][2], inverse.m[1][2], inverse.m[2][2]};
    r.focusPoint = {nn::util::math::fma(-axis.x, r.focus, eye.x), nn::util::math::fma(-axis.y, r.focus, eye.y), nn::util::math::fma(-axis.z, r.focus, eye.z)};
    r.directPoint = {nn::util::math::fma(-axis.x, r.direct, eye.x), nn::util::math::fma(-axis.y, r.direct, eye.y), nn::util::math::fma(-axis.z, r.direct, eye.z)};
}

nn::util::MatrixRowMajor4x3f InverseAffine(const nn::util::MatrixRowMajor4x3f& v) {
    const auto& m = v.m;
    // a * b - c * d, the second product rounded by itself
    const auto cross = [](f32 a, f32 b, f32 c, f32 d) { return nn::util::math::fma(a, b, -(c * d)); };
    const f32 c00 = cross(m[2][2], m[1][1], m[1][2], m[2][1]);
    const f32 c10 = cross(m[2][0], m[1][2], m[2][2], m[1][0]);
    const f32 c20 = cross(m[1][0], m[2][1], m[1][1], m[2][0]);
    const f32 det = nn::util::math::fma(c20, m[0][2], nn::util::math::fma(m[0][0], c00, c10 * m[0][1]));
    nn::util::MatrixRowMajor4x3f out = {};
    if (det == 0.0f) {
        out.m[0][0] = out.m[1][1] = out.m[2][2] = 1.0f;
        return out;
    }
    const f32 inv = 1.0f / det;
    auto& r = out.m;
    r[0][0] = c00 * inv;
    r[0][1] = -(cross(m[0][1], m[2][2], m[0][2], m[2][1]) * inv);
    r[0][2] = cross(m[0][1], m[1][2], m[0][2], m[1][1]) * inv;
    r[1][0] = -(cross(m[1][0], m[2][2], m[2][0], m[1][2]) * inv);
    r[1][1] = cross(m[0][0], m[2][2], m[0][2], m[2][0]) * inv;
    r[1][2] = -(cross(m[0][0], m[1][2], m[0][2], m[1][0]) * inv);
    r[2][0] = c20 * inv;
    r[2][1] = -(cross(m[0][0], m[2][1], m[0][1], m[2][0]) * inv);
    r[2][2] = cross(m[0][0], m[1][1], m[0][1], m[1][0]) * inv;
    for (s32 i = 0; i < 3; ++i) {
        r[i][3] = nn::util::math::fma(-r[i][2], m[2][3], nn::util::math::fma(-r[i][0], m[0][3], -(m[1][3] * r[i][1])));
    }
    return out;
}

nn::util::MatrixRowMajor4x4f CalcViewProjection(const nn::util::MatrixRowMajor4x3f& view,
                                                const nn::util::MatrixRowMajor4x4f& projection) {
    const auto& p = projection.m;
    const auto& v = view.m;
    nn::util::MatrixRowMajor4x4f out;
    for (s32 r = 0; r < 4; ++r) {
        for (s32 c = 0; c < 4; ++c) {
            const f32 product = nn::util::math::fma(v[2][c], p[r][2], nn::util::math::fma(v[1][c], p[r][1], v[0][c] * p[r][0]));
            out.m[r][c] = (c == 3 ? p[r][3] : 0.0f) + product;   // (-0 becomes 0)
        }
    }
    return out;
}

// ---- The camera members (ubo_view_camera_write: its own view's members) ----

namespace {

template <typename T>
T* MemberOf(const agl::UniformBlock& block, s32 member) {
    return reinterpret_cast<T*>(block.GetCpuAddress() + block.GetLayout()->pMembers[member].offset);
}

/// 1 / x, or `fallback` when x is not above 0
f32 InverseOr(f32 x, f32 fallback) { return x > 0.0f ? 1.0f / x : fallback; }

}  // namespace

namespace {

void WriteMatrices(const agl::UniformBlock& block, const nn::util::MatrixRowMajor4x3f& view,
                   const nn::util::MatrixRowMajor4x4f& projection) {
    ViewBlockMatrices& mat = *MemberOf<ViewBlockMatrices>(block, ViewBlockMatricesMember);
    mat.view = view;
    mat.viewProjection = CalcViewProjection(view, projection);
    mat.projection = projection;
    mat.inverseView = InverseAffine(view);
}

void WriteViewFlags(const agl::UniformBlock& block, u32 mask, f32 viewParam) {
    u32 kind = (mask & 5u) != 0 ? 1u : 0u;
    if ((mask & 0xau) != 0) kind |= 0x40u;
    ViewBlockViewFlags& flags = *MemberOf<ViewBlockViewFlags>(block, ViewBlockViewFlagsMember);
    flags.flags = kind | ((mask >> 4) & 0x3eu);
    flags.viewParam = viewParam;
    flags.reserved[0] = flags.reserved[1] = 0;
}

void WriteDepth(const agl::UniformBlock& block, const sead::Frustum& f, bool rangeFlagSet) {
    const f32 n = f.nearZ, fa = f.farZ, aspect = f.aspect, tan = f.tanHalfFovy;
    const f32 range = fa - n;
    const f32 invRange = range != 0.0f ? 1.0f / range : 1.0f;
    const f32 nearOverFar = n / fa;
    ViewBlockDepth& depth = *MemberOf<ViewBlockDepth>(block, ViewBlockDepthMember);
    depth.nearZ = n;
    depth.farZ = fa;
    depth.nearOverFar = nearOverFar;
    depth.oneMinusNearOverFar = 1.0f - nearOverFar;
    depth.invRange = invRange;
    depth.nearOverRange = n * invRange;
    depth.aspect = aspect;
    depth.invAspect = 1.0f / aspect;
    depth.range = range;
    depth.invOneMinusNearOverFar = 1.0f / (1.0f - nearOverFar);
    depth.rangeSign = rangeFlagSet ? 0.0f : -1.0f;
    depth.invTanHalfFovyX = 1.0f / (aspect * tan);
    depth.tanHalfFovyX = aspect * tan;
    depth.tanHalfFovy = tan;
    depth.fovy = f.fovy;
    depth.invTanHalfFovy = 1.0f / tan;
}

void WriteFrustum(const agl::UniformBlock& block, const sead::Frustum& f) {
    const auto& proj = f.projection.m;
    const f32 n = f.nearZ, fa = f.farZ, aspect = f.aspect, tan = f.tanHalfFovy;
    const f32 range = fa - n;
    const f32 invRangeOr1 = InverseOr(range, 1.0f), invNear = InverseOr(n, 1.0f), invFar = InverseOr(fa, 1.0f);
    const f32 oneMinusNearOverFar = 1.0f - n * invFar;
    const f32 tanX = tan * aspect;
    const bool swapped = NN_UTIL_HAS_ANY(f.flags, sead::FrustumFlag::ProjectionSign);
    const f32 clipOne = f.depthRangeZeroToOne > 1 ? 0.0f : 1.0f;
    const f32 clipMinusOne = f.depthRangeZeroToOne != 0 ? 0.0f : -1.0f;
    ViewBlockFrustum& fr = *MemberOf<ViewBlockFrustum>(block, ViewBlockFrustumMember);
    fr.nearZ = n;
    fr.farZ = fa;
    fr.aspect = aspect;
    fr.oneMinusNearOverFar = oneMinusNearOverFar;
    fr.offset = f.offset;
    fr.range = range;
    fr.nearOverRange = n * invRangeOr1;
    fr.rangeOverFar = range * invFar;
    fr.rangeOverNear = range * invNear;
    fr.invRange = invRangeOr1;
    fr.invOneMinusNearOverFar = 1.0f / oneMinusNearOverFar;
    fr.tanHalfFovyX = tanX;
    fr.tanHalfFovy = tan;
    fr.fovy = f.fovy;
    fr.one = 1.0f;
    fr.view = f.view;
    fr.inverseView = f.inverseView;
    fr.projection = f.projection;
    fr.inverseProjection = f.inverseProjection;
    for (s32 i = 0; i < 4; ++i) {
        fr.corners[i] = {f.nearCorners[i].x, f.nearCorners[i].y, f.nearCorners[i].z, 0.0f};
        fr.corners[4 + i] = {f.farCorners[i].x, f.farCorners[i].y, f.farCorners[i].z, 0.0f};
        fr.sidePlanes[i] = f.sidePlanes[i];
    }
    fr.screenToViewScaleX = tanX * -2.0f;
    fr.screenToViewScaleY = tan + tan;
    fr.screenToViewOffsetX = tanX + 0.5f * proj[0][2] * tanX * -2.0f;
    fr.screenToViewOffsetY = tan + tan * -0.5f * proj[1][2] * 2.0f;
    fr.heightRatio = 0.5625f;
    fr.invTanHalfFovyX = 1.0f / tanX;
    fr.invTanHalfFovy = 1.0f / tan;
    fr.depthDirection = swapped ? -1.0f : 1.0f;
    fr.depthFar = swapped ? n : fa;
    fr.depthRange = swapped ? range : -range;
    fr.depthNear = swapped ? fa : n;
    fr.depthFarOverRange = invRangeOr1 * (swapped ? -n : fa);
    fr.clipMin = swapped ? clipOne : clipMinusOne;
    fr.clipMax = swapped ? clipMinusOne : clipOne;
    fr.nearTimesFar = fa * n;
}

void WriteUserData(const agl::UniformBlock& block, u64 userData) {
    ViewBlockUserData& user = *MemberOf<ViewBlockUserData>(block, ViewBlockUserDataMember);
    user.userData = userData;
    user.reserved = 0;
}

}  // namespace

void WriteViewCameraMembers(const RenderViewCamera& camera, u32 pipelineViewMask, bool rangeFlagSet) {
    WriteViewCameraMembers(camera, camera.viewMatrix, camera.frustum.projection, camera.frustum, pipelineViewMask,
                           rangeFlagSet);
}

void WriteViewCameraMembers(const RenderViewCamera& camera, const nn::util::MatrixRowMajor4x3f& view,
                            const nn::util::MatrixRowMajor4x4f& projection, const sead::Frustum& depthFrustum,
                            u32 pipelineViewMask, bool rangeFlagSet) {
    WriteMatrices(camera.viewBlock, view, projection);
    WriteViewFlags(camera.viewBlock, pipelineViewMask & nn::util::ToUnderlying(camera.viewFlags), camera.viewParam);
    WriteDepth(camera.viewBlock, depthFrustum, rangeFlagSet);
    WriteFrustum(camera.viewBlock, camera.frustum);
    WriteUserData(camera.viewBlock, camera.userData);
}

}  // namespace gsys
