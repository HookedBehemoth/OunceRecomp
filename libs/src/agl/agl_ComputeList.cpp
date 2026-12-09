#include "agl/agl_ComputeList.h"

#include <limits>

#include "engine/engine_Calls.h"
#include "nn/gfx/gfx_CommandBuffer.h"

namespace agl {

namespace {

constexpr u32 kJob_None = 0;
constexpr u32 kJob_Last = 5;
constexpr s32 kOwnNumber = -1;

s16 BeginList(GpuJobs& jobs, DrawHolder& holder, u32 kind, s32 sortKey) {
    return static_cast<s16>(jobs.BeginList(holder, kind, sortKey, false));
}

/// Whether the parent's dispatches may overlap what the new list does
void SetOverlap(const GpuJobs& jobs, DrawHolder& parent, u32 options) {
    u8 mode = jobs.overlapMode;
    if ((options & ComputeListOption::Overlap) != 0) mode = 1;
    if ((options & ComputeListOption::NoOverlap) != 0) mode = 0;
    if ((jobs.overlapFlags & GpuJobs::OverlapFlag_On) != 0) mode = 1;
    if ((jobs.overlapFlags & GpuJobs::OverlapFlag_Off) != 0) mode = 0;

    const bool isSet = mode != jobs.overlapMode || (jobs.flags & GpuJobs::Flag_AlwaysSetOverlap) != 0;
    const bool wasSet = (parent.flags187 & DrawHolder::Flag187_OverlapSet) != 0;
    if (!isSet && ((jobs.flags & GpuJobs::Flag_RestoreOverlap) == 0 || !wasSet)) return;
    nn::gfx::CommandBuffer(parent.pCommands).SetComputeOverlapMode(mode);
    parent.flags187 = static_cast<u8>((parent.flags187 & ~DrawHolder::Flag187_OverlapSet) |
                                      (isSet ? DrawHolder::Flag187_OverlapSet : 0));
}

}  // namespace

void BeginComputeList(DrawHolder& holder, DrawHolder* pParent, u32 kind, u32 options, s32 sortKey) {
    auto& jobs = reinterpret_cast<GpuJobs&>(GetRenderManager().jobs);
    const bool hasList = kind == DrawHolder::Job_WaitedA ||
                         ((jobs.flags & GpuJobs::Flag_AsyncCompute) != 0 && (options & ComputeListOption::InParent) == 0);
    holder.jobKind = hasList ? static_cast<u8>(kind) : 0;
    if (!hasList || kind == kJob_None) {
        holder.pList = pParent->pList;
        holder.pCommands = pParent->pCommands;
    } else if (kind <= kJob_Last) {
        if (pParent == nullptr) {
            holder.listIndex = BeginList(jobs, holder, kind, sortKey);
        } else {
            if (pParent->pLastList != nullptr) sortKey = pParent->pLastList->sortKey;
            holder.listIndex = BeginList(jobs, holder, kind, sortKey);
            SetOverlap(jobs, *pParent, options);
        }
    }
    holder.flags187 |= DrawHolder::Flag187_Submit;
}

s32 GpuJobs::BeginList(DrawHolder& holder, u32 kind, s32 sortKey) { return BeginList(holder, kind, sortKey, true); }

s32 GpuJobs::BeginList(DrawHolder& holder, u32 kind, s32 sortKey, bool isHead) {
    __atomic_fetch_add(&kinds[kind].listCount, 1, __ATOMIC_ACQ_REL);
    const auto* const* ppNames = engine::pComputeListNames;
    const s32 index =
        pRecorder->Begin(holder, {.pName = ppNames[kind], .sortKey = sortKey, .kind = kind, .isCompute = true, .isHead = isHead});
    holder.pLastList->sortKey = sortKey != kOwnNumber ? sortKey : index;
    return index;
}

}  // namespace agl
