#pragma once

#include "agl/agl_DrawHolder.h"
#include "agl/agl_LayerList.h"

namespace agl {

/// The graphics system's lists for compute work beside the frame's drawing (RenderManager::jobs)
struct GpuJobs {
    static constexpr u32 KindCount = 6;

    static constexpr u16 Flag_AsyncCompute = 1u << 0;      // else the work goes into the parent's list
    static constexpr u16 Flag_RestoreOverlap = 1u << 2;
    static constexpr u16 Flag_AlwaysSetOverlap = 1u << 3;
    static constexpr u16 OverlapFlag_Off = 1u << 5;        // (wins over _On)
    static constexpr u16 OverlapFlag_On = 1u << 6;

    struct Kind {
        u8 unk00[0x5c] = {};
        s32 listCount = 0;   // +0x5c
    };
    static_assert(sizeof(Kind) == 0x60);

    u8 unk000[8] = {};
    Kind kinds[KindCount];                       // +0x008
    u16 flags = 0;                               // +0x248: Flag_*
    u16 overlapFlags = 0;                        // +0x24a: OverlapFlag_*
    u8 unk24c[4] = {};
    lyr::ListRecorder* pRecorder = nullptr;      // +0x250
    u8 unk258[0x480 - 0x258] = {};
    u8 overlapMode = 0;                          // +0x480: the usual one
};
static_assert(NN_OFFSETOF(GpuJobs, kinds) == 0x8);
static_assert(NN_OFFSETOF(GpuJobs, flags) == 0x248);
static_assert(NN_OFFSETOF(GpuJobs, pRecorder) == 0x250);
static_assert(NN_OFFSETOF(GpuJobs, overlapMode) == 0x480);

namespace ComputeListOption {
constexpr u32 InParent = 1u << 0;     // no list of its own (a WaitedA job always has one)
constexpr u32 NoOverlap = 1u << 1;
constexpr u32 Overlap = 1u << 2;
}  // namespace ComputeListOption

/// The holder records a job of the kind: into a list of its own, or on into the parent's (frame_compute_list_begin).
/// sortKey -1: the list's number
void BeginComputeList(DrawHolder& holder, DrawHolder* pParent, u32 kind, u32 options, s32 sortKey);

}  // namespace agl
