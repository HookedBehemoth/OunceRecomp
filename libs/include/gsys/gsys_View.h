#pragma once

#include "nn/types.h"
#include "nn/util/util_MathTypes.h"

namespace gsys {

// ---- Scene clocks (view/scene_clocks) ---------------------------------------

struct SceneClock {
    f32 period = 0.0f;  // +0x00
    f32 time = 0.0f;    // +0x04
};
static_assert(sizeof(SceneClock) == 0x08);

namespace SceneClockFlag {
constexpr u32 kStopStep = 1u << 0;
constexpr s32 kStopStepOverrideBit = 5;
constexpr u32 kScaleSet = 1u << 13;
}  // namespace SceneClockFlag

constexpr s32 ResolutionUpdateGateBit = 1;
constexpr u32 TimeStopFlag = 1u << 0;

struct SceneClocks {
    u32 flags = 0;
    u32 flags3b18 = 0;
    f32 timeScale = 0.0f;
    f32 frameStep = 0.0f;
    SceneClock clocks[4] = {};
    f32 stepCopy35c0 = 0.0f;
    f32 stepCopyD10 = 0.0f;
    f32 stepCopy1b30 = 0.0f;
};

void InitSceneClocks(SceneClocks& clocks);
void SetDefaultSceneClockPeriods(SceneClocks& clocks);
bool SetSceneClockScale(SceneClocks& clocks, u8 gateByte, u32 pauseFlag);
void AdvanceSceneClocks(SceneClocks& clocks, f32 frameStep);

// ---- View uniform block pool & member copies (view/view_pool, view_camera, view_camera_m23) ----

struct ViewBlockMemberEntry {
    u32 count = 0;          // +0x00
    u32 offset = 0;         // +0x04
    u16 elementWords = 0;   // +0x08
    u16 reserved0a = 0;     // +0x0a
};
static_assert(sizeof(ViewBlockMemberEntry) == 0x0c);
static_assert(NN_OFFSETOF(ViewBlockMemberEntry, offset) == 0x04);
static_assert(NN_OFFSETOF(ViewBlockMemberEntry, elementWords) == 0x08);

struct ViewBlockLayout {
    const ViewBlockMemberEntry* pEntries = nullptr;
};

constexpr u32 ViewBlockDefaultAlignment = 0x100u;
constexpr u8 ViewBlockCopyCountMask = 0x0fu;
constexpr u32 ViewBlockCurrentCopyShift = 4u;
constexpr u32 ViewBlockCurrentCopy = 0xffffffffu;
constexpr s32 ViewBlockSourceSubSlot = -1;
constexpr s32 ViewBlockClockMember = 3;
constexpr s32 ViewBlockFrameMember = 15;
constexpr s32 ViewBlockDepthGridMember = 23;
constexpr usize ViewBlockDepthGridBytes = 0x2420u;

struct ViewBlock {
    const ViewBlockLayout* pLayout = nullptr;
    u8* pCurrentCpu = nullptr;
    u8* pCpuBase = nullptr;
    u64 offset = 0;
    u32 copySize = 0;
    u16 copyStride = 1;
    u8 copyState = 0;  // low nibble: copy count, high nibble: current copy
    u32 alignment = ViewBlockDefaultAlignment;

    u32 GetCurrentCopy() const { return static_cast<u32>(copyState) >> ViewBlockCurrentCopyShift; }
    u32 GetAlignedCopySize() const {
        const u32 a = alignment != 0 ? alignment : ViewBlockDefaultAlignment;
        return (copySize + a - 1u) & ~(a - 1u);
    }
    u8* GetCopyAddress(u32 copy, s32 subSlot) const;
};

namespace SceneViewFlag {
constexpr u8 kWritten = 1u << 0;
}  // namespace SceneViewFlag

struct SceneView {
    ViewBlock block{};
    u8 flags = 0;
};

struct ViewArray {
    s32 count = 0;
    SceneView* pViews = nullptr;
};

struct BlockMemberCopyArgs {
    s32 srcFirst = 0;
    s32 srcLast = 0;
    s32 dstFirst = 0;
    s32 dstLast = 0;
    u32 srcCopy = ViewBlockCurrentCopy;
    s32 srcSub = 0;
    u32 dstCopy = ViewBlockCurrentCopy;
    s32 dstSub = ViewBlockSourceSubSlot;
};

struct GridOccluder;
struct DepthGridStaging;

void CopyViewBlockMembers(const ViewBlock& src, const ViewBlock& dst, const BlockMemberCopyArgs& args);
void WriteViewBlockClocks(const ViewBlock& block, const SceneClocks& clocks, u32 frameCounter);
void CopyViewPoolClockMember(const ViewArray& views, u32 viewIndex);
void CopyViewCameraClockMember(const ViewArray& views, s64 viewIndex);
void WriteViewCameraDepthGrid(const ViewBlock& block,
                              const GridOccluder* pOccluder,
                              const DepthGridStaging* pDepthGrid);

// ---- View focus smoothing (shadow/view_focus_smooth) ------------------------

struct FocusView {
    f32 focus = 0.0f;                  // +0x00
    f32 direct = 0.0f;                 // +0x04
    f32 target = 0.0f;                 // +0x08
    f32 smoothed = 0.0f;               // +0x0c
    nn::util::Float3 focusPoint = {};  // +0x10
    nn::util::Float3 directPoint = {}; // +0x1c
};
static_assert(sizeof(FocusView) == 0x28);
static_assert(NN_OFFSETOF(FocusView, focusPoint) == 0x10);
static_assert(NN_OFFSETOF(FocusView, directPoint) == 0x1c);

enum class FocusMode : u8 {
    kDirect = 0,
    kSmoothed = 1,
};

struct FocusSet {
    u32 viewCount = 0;
    FocusView* pViews = nullptr;
    f32 smoothing = 0.0f;
    u8 mode = 0;
    u8 flags = 0;  // bit 1: always use transform (ignore attachment)
};

void SmoothViewFocus(FocusSet& set, u32 viewIndex, const nn::util::MatrixRowMajor4x3f& cameraView, f32 step);

}  // namespace gsys
