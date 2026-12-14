#include "agl/agl_ComputeList.h"

#include <limits>

#include "engine/engine_Calls.h"
#include "nn/gfx/gfx_CommandBuffer.h"

namespace agl {

namespace {

constexpr u32 kJob_None = 0;
constexpr u32 kJob_Last = 5;
constexpr s32 kOwnNumber = -1;

s16 BeginList(driver::DriverQueues& queues, DrawHolder& holder, u32 kind, s32 sortKey) {
    return static_cast<s16>(queues.BeginList(holder, kind, sortKey, false));
}

/// Whether the parent's dispatches may overlap what the new list does
void SetOverlap(const driver::DriverQueues& queues, DrawHolder& parent, u32 options) {
    using driver::DriverFlag;
    using driver::SubmitFlag;
    u8 mode = queues.overlapMode;
    if ((options & ComputeListOption::Overlap) != 0) mode = 1;
    if ((options & ComputeListOption::NoOverlap) != 0) mode = 0;
    if (nn::util::HasAny(queues.submitFlags, SubmitFlag::OverlapOn)) mode = 1;
    if (nn::util::HasAny(queues.submitFlags, SubmitFlag::OverlapOff)) mode = 0;

    const bool isSet = mode != queues.overlapMode || nn::util::HasAny(queues.flags, DriverFlag::AlwaysSetOverlap);
    const bool wasSet = (parent.flags187 & DrawHolder::Flag187_OverlapSet) != 0;
    if (!isSet && (!nn::util::HasAny(queues.flags, DriverFlag::RestoreOverlap) || !wasSet)) return;
    nn::gfx::CommandBuffer(parent.pCommands).SetComputeOverlapMode(mode);
    parent.flags187 = static_cast<u8>((parent.flags187 & ~DrawHolder::Flag187_OverlapSet) |
                                      (isSet ? DrawHolder::Flag187_OverlapSet : 0));
}

}  // namespace

void BeginComputeList(DrawHolder& holder, DrawHolder* pParent, u32 kind, u32 options, s32 sortKey) {
    driver::DriverQueues& queues = GetRenderManager().driverQueues;
    const bool hasList = kind == DrawHolder::Job_WaitedA ||
                         (nn::util::HasAny(queues.flags, driver::DriverFlag::AsyncCompute) &&
                          (options & ComputeListOption::InParent) == 0);
    holder.jobKind = hasList ? static_cast<u8>(kind) : 0;
    if (!hasList || kind == kJob_None) {
        holder.pList = pParent->pList;
        holder.pCommands = pParent->pCommands;
    } else if (kind <= kJob_Last) {
        if (pParent == nullptr) {
            holder.listIndex = BeginList(queues, holder, kind, sortKey);
        } else {
            if (pParent->pLastList != nullptr) sortKey = pParent->pLastList->sortKey;
            holder.listIndex = BeginList(queues, holder, kind, sortKey);
            SetOverlap(queues, *pParent, options);
        }
    }
    holder.flags187 |= DrawHolder::Flag187_Submit;
}

namespace driver {

s32 DriverQueues::BeginList(DrawHolder& holder, u32 queue, s32 sortKey) { return BeginList(holder, queue, sortKey, true); }

s32 DriverQueues::BeginList(DrawHolder& holder, u32 queue, s32 sortKey, bool isHead) {
    __atomic_fetch_add(&queues[queue].listCount, 1, __ATOMIC_ACQ_REL);
    const auto* const* ppNames = engine::pComputeListNames;
    const s32 index =
        pRecorder->Begin(holder, {.pName = ppNames[queue], .sortKey = sortKey, .kind = queue, .isCompute = true, .isHead = isHead});
    holder.pLastList->sortKey = sortKey != kOwnNumber ? sortKey : index;
    return index;
}

}  // namespace driver
}  // namespace agl
