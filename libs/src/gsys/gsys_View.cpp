#include "gsys/gsys_View.h"

#include <cmath>

#include "nn/util/util_Matrix.h"
#include "nn/util/util_Memory.h"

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

void SmoothViewFocus(FocusSet& set, u32 viewIndex, const nn::util::MatrixRowMajor4x3f& cameraView, f32 step) {
    if (!set.pViews || set.viewCount == 0) return;
    FocusView& r = set.pViews[viewIndex < set.viewCount ? viewIndex : 0u];
    const f32 base = 1.0f - set.smoothing;
    const f32 p = std::pow(base, step);
    const f32 w = 1.0f - p;
    r.smoothed = (r.target - r.smoothed) * w + r.smoothed;
    if (set.mode == static_cast<u8>(FocusMode::kDirect)) {
        r.focus = r.direct;
    } else if (set.mode == static_cast<u8>(FocusMode::kSmoothed)) {
        r.focus = r.smoothed;
    }

    nn::util::MatrixRowMajor4x3f inv{};
    nn::util::MatrixInverse(&inv, cameraView);
    const f32 ex = inv.m[0][3];
    const f32 ey = inv.m[1][3];
    const f32 ez = inv.m[2][3];
    const f32 zx = inv.m[0][2];
    const f32 zy = inv.m[1][2];
    const f32 zz = inv.m[2][2];

    r.focusPoint = {ex - zx * r.focus, ey - zy * r.focus, ez - zz * r.focus};
    r.directPoint = {ex - zx * r.direct, ey - zy * r.direct, ez - zz * r.direct};
}

}  // namespace gsys
