#include "gsys/gsys_View.h"

#include <cmath>

#include "gsys/gsys_SunShadow.h"
#include "nn/util/util_Matrix.h"
#include "nn/util/util_Memory.h"
#include "sead/sead_Frustum.h"

namespace gsys {

namespace {

void AdvanceOneClock(SceneClock& c, f32 step) {
    f32 t = c.time + step;
    const f32 p = c.period;
    c.time = t;
    if (p > 0.0f && p <= t) {
        do {
            t -= p;
        } while (p <= t);
        c.time = t;
    }
}

}  // namespace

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
    for (SceneClock& c : clocks.clocks) AdvanceOneClock(c, step);
    clocks.stepCopy35c0 = step;
    clocks.stepCopyD10 = step;
    clocks.stepCopy1b30 = step;
}

u8* ViewBlock::GetCopyAddress(u32 copy, s32 subSlot) const {
    if (!pCpuBase) return nullptr;
    const u32 aligned = GetAlignedCopySize();
    const s64 slot = static_cast<s64>(static_cast<s32>(copy * copyStride + static_cast<u32>(subSlot)));
    return pCpuBase + static_cast<s64>(aligned) * slot + static_cast<s64>(offset);
}

void CopyViewBlockMembers(const ViewBlock& src, const ViewBlock& dst, const BlockMemberCopyArgs& args) {
    if (!src.pLayout || !src.pLayout->pEntries || !dst.pLayout || !dst.pLayout->pEntries) return;

    const u32 srcCopy = args.srcCopy == ViewBlockCurrentCopy ? src.GetCurrentCopy() : args.srcCopy;
    u32 dstCopy = args.dstCopy == ViewBlockCurrentCopy ? args.srcCopy : args.dstCopy;
    if (dstCopy == ViewBlockCurrentCopy) dstCopy = dst.GetCurrentCopy();
    const s32 dstSub = args.dstSub == ViewBlockSourceSubSlot ? args.srcSub : args.dstSub;

    u8* pSrcBase = src.GetCopyAddress(srcCopy, args.srcSub);
    u8* pDstBase = dst.GetCopyAddress(dstCopy, dstSub);
    if (!pSrcBase || !pDstBase) return;

    const ViewBlockMemberEntry& first = src.pLayout->pEntries[args.srcFirst];
    const ViewBlockMemberEntry& last = src.pLayout->pEntries[args.srcLast];
    const u32 lastBytes = static_cast<u32>(last.elementWords) * last.count * 4u;
    const usize totalBytes = static_cast<usize>(last.offset - first.offset) + static_cast<usize>(lastBytes);

    const u8* pFrom = pSrcBase + first.offset;
    u8* pTo = pDstBase + dst.pLayout->pEntries[args.dstFirst].offset;
    nn::util::CopyMemory(pTo, pFrom, totalBytes);
}

void WriteViewBlockClocks(const ViewBlock& block, const SceneClocks& clocks, u32 frameCounter) {
    if (!block.pCurrentCpu || !block.pLayout || !block.pLayout->pEntries) return;
    const f32 phases[4] = {
        clocks.clocks[0].time / clocks.clocks[0].period,
        clocks.clocks[1].time / clocks.clocks[1].period,
        clocks.clocks[2].time / clocks.clocks[2].period,
        clocks.clocks[3].time / clocks.clocks[3].period,
    };
    nn::util::CopyMemory(block.pCurrentCpu + block.pLayout->pEntries[ViewBlockClockMember].offset, phases,
                         sizeof(phases));
    const u64 frame = frameCounter;
    nn::util::CopyMemory(block.pCurrentCpu + block.pLayout->pEntries[ViewBlockFrameMember].offset, &frame,
                         sizeof(frame));
}

void CopyViewPoolClockMember(const ViewArray& views, u32 viewIndex) {
    if (viewIndex == 0 || views.count <= 0 || !views.pViews) return;
    const u32 dstIndex = viewIndex < static_cast<u32>(views.count) ? viewIndex : 0u;
    BlockMemberCopyArgs args{};
    args.srcFirst = ViewBlockClockMember;
    args.srcLast = ViewBlockClockMember;
    args.dstFirst = ViewBlockClockMember;
    args.dstLast = ViewBlockClockMember;
    args.srcCopy = ViewBlockCurrentCopy;
    args.srcSub = 0;
    args.dstCopy = ViewBlockCurrentCopy;
    args.dstSub = ViewBlockSourceSubSlot;
    CopyViewBlockMembers(views.pViews[0].block, views.pViews[dstIndex].block, args);
}

void CopyViewCameraClockMember(const ViewArray& views, s64 viewIndex) {
    if (viewIndex == 0 || !views.pViews) return;
    CopyViewPoolClockMember(views, static_cast<u32>(viewIndex));
}

void WriteViewCameraDepthGrid(const ViewBlock& block,
                              const GridOccluder* pOccluder,
                              const DepthGridStaging* pDepthGrid) {
    if (!block.pCurrentCpu || !block.pLayout || !block.pLayout->pEntries) return;
    u8* pDst = block.pCurrentCpu + block.pLayout->pEntries[ViewBlockDepthGridMember].offset;
    if (pOccluder != nullptr && pDepthGrid != nullptr) {
        nn::util::CopyMemory(pDst, pDepthGrid, ViewBlockDepthGridBytes);
        return;
    }
    const u32 headerInt[2] = {1u, 1u};
    const f32 headerFloat[2] = {1.0f, 1.0f};
    nn::util::CopyMemory(pDst, headerInt, sizeof(headerInt));
    nn::util::CopyMemory(pDst + 8, headerFloat, sizeof(headerFloat));
    nn::util::FillMemory(pDst + 16, 0, ViewBlockDepthGridBytes - 16u);
}

void SmoothViewFocus(FocusSet& set, u32 viewIndex, const ShadowCameraHolder* pOwner, f32 step) {
    if (pOwner == nullptr || pOwner->pCamera == nullptr) return;
    FocusView& r = set.pViews[viewIndex < set.viewCount ? viewIndex : 0u];
    const f32 weight = 1.0f - std::pow(1.0f - set.smoothing, step);
    r.smoothed = r.smoothed + (r.target - r.smoothed) * weight;
    if (set.mode == static_cast<u8>(FocusMode::kDirect)) {
        r.focus = r.direct;
    } else if (set.mode == static_cast<u8>(FocusMode::kSmoothed)) {
        r.focus = r.smoothed;
    }

    // The owner's view: its attachment's when it has one in use (unless flags bit 1), else its camera's
    const nn::util::MatrixRowMajor4x3f* pView = &pOwner->pCamera->getViewMatrix();
    if ((set.flags & 2) == 0) {
        const bool useAttachment = (pOwner->flags & 0x21) != 0 && (pOwner->flags & 2) != 0;
        if (useAttachment && pOwner->pAttachment != nullptr) pView = &pOwner->pAttachment->view;
    }

    // The eye and the view's z axis in world space
    nn::util::MatrixRowMajor4x3f inverse{};
    nn::util::MatrixInverse(&inverse, *pView);
    const nn::util::Float3 eye = {inverse.m[0][3], inverse.m[1][3], inverse.m[2][3]};
    const nn::util::Float3 axis = {inverse.m[0][2], inverse.m[1][2], inverse.m[2][2]};
    r.focusPoint = {eye.x - axis.x * r.focus, eye.y - axis.y * r.focus, eye.z - axis.z * r.focus};
    r.directPoint = {eye.x - axis.x * r.direct, eye.y - axis.y * r.direct, eye.z - axis.z * r.direct};
}

// ---- The camera members (ubo_view_camera_write: its own view's members) ----

namespace {

template <typename T>
T* MemberOf(const ViewBlock& block, s32 member) {
    return reinterpret_cast<T*>(block.pCurrentCpu + block.pLayout->pEntries[member].offset);
}

/// The inverse of an affine 3x4 by its cofactors; the identity when the determinant is 0
nn::util::MatrixRowMajor4x3f InverseAffine(const nn::util::MatrixRowMajor4x3f& v) {
    const auto& m = v.m;
    const f32 c00 = m[1][1] * m[2][2] - m[1][2] * m[2][1];
    const f32 c20 = m[1][0] * m[2][1] - m[1][1] * m[2][0];
    const f32 det = (m[1][2] * m[2][0] - m[1][0] * m[2][2]) * m[0][1] + c00 * m[0][0] + c20 * m[0][2];
    nn::util::MatrixRowMajor4x3f out = {};
    if (det == 0.0f) {
        out.m[0][0] = out.m[1][1] = out.m[2][2] = 1.0f;
        return out;
    }
    const f32 inv = 1.0f / det;
    auto& r = out.m;
    r[0][0] = c00 * inv;
    r[0][1] = (m[0][2] * m[2][1] - m[0][1] * m[2][2]) * inv;
    r[0][2] = (m[0][1] * m[1][2] - m[0][2] * m[1][1]) * inv;
    r[1][0] = (m[1][2] * m[2][0] - m[1][0] * m[2][2]) * inv;
    r[1][1] = (m[0][0] * m[2][2] - m[0][2] * m[2][0]) * inv;
    r[1][2] = (m[0][2] * m[1][0] - m[0][0] * m[1][2]) * inv;
    r[2][0] = c20 * inv;
    r[2][1] = (m[0][1] * m[2][0] - m[0][0] * m[2][1]) * inv;
    r[2][2] = (m[0][0] * m[1][1] - m[0][1] * m[1][0]) * inv;
    for (s32 i = 0; i < 3; ++i)
        r[i][3] = -m[1][3] * r[i][1] - r[i][0] * m[0][3] - r[i][2] * m[2][3];
    return out;
}

/// 1 / x, or `fallback` when x is not above 0
f32 InverseOr(f32 x, f32 fallback) { return x > 0.0f ? 1.0f / x : fallback; }

}  // namespace

void WriteViewCameraMembers(const ViewBlock& block, const sead::CameraView& view, u32 pipelineViewMask, bool rangeFlagSet) {
    const sead::Frustum& f = view.frustum;
    const auto& proj = f.projection.m;

    // m0
    ViewBlockMatrices& mat = *MemberOf<ViewBlockMatrices>(block, ViewBlockMatricesMember);
    mat.view = view.view;
    const auto& v = view.view.m;
    for (s32 r = 0; r < 4; ++r) {
        for (s32 c = 0; c < 3; ++c)
            mat.viewProjection.m[r][c] = v[0][c] * proj[r][0] + v[1][c] * proj[r][1] + v[2][c] * proj[r][2];
        mat.viewProjection.m[r][3] = proj[r][3] + v[0][3] * proj[r][0] + v[1][3] * proj[r][1] + v[2][3] * proj[r][2];
    }
    mat.projection = f.projection;
    mat.inverseView = InverseAffine(view.view);

    // m18
    const u32 mask = pipelineViewMask & view.planeFlags;
    u32 kind = (mask & 5u) != 0 ? 1u : 0u;
    if ((mask & 0xau) != 0) kind |= 0x40u;
    ViewBlockViewFlags& flags = *MemberOf<ViewBlockViewFlags>(block, ViewBlockViewFlagsMember);
    flags.flags = kind | ((mask >> 4) & 0x3eu);
    flags.viewParam = view.viewParam;
    flags.reserved[0] = flags.reserved[1] = 0;

    // m1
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

    // m22
    const f32 invRangeOr1 = InverseOr(range, 1.0f), invNear = InverseOr(n, 1.0f), invFar = InverseOr(fa, 1.0f);
    const f32 oneMinusNearOverFar = 1.0f - n * invFar;
    const f32 tanX = tan * aspect;
    const bool swapped = (f.flags & sead::Frustum::Flag_ProjectionSign) != 0;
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

    // m24
    ViewBlockUserData& user = *MemberOf<ViewBlockUserData>(block, ViewBlockUserDataMember);
    user.userData = view.userData;
    user.reserved = 0;
}

}  // namespace gsys
