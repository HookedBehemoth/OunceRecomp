#include "agl/agl_JobWork.h"

#include <mutex>
#include <unordered_map>
#include <vector>

#include "agl/agl_DepthBufferDraw.h"
#include "engine/engine_Deviation.h"
#include "nn/gfx/gfx_CommandBuffer.h"

namespace agl::JobWork {

namespace {

struct Wait {
    NvnEventObject* pEvent;
    u32 mode;
    u32 value;
};

struct GridDispatch {
    DepthBufferDraw* pDepth;
    bool isZPrePass;
    bool readsTable;
};

struct Work {
    std::vector<Wait> waits;
    u32 barrierBits = 0;
    std::vector<GridDispatch> dispatches;
};

struct CurrentJob {
    const void* pOwner = nullptr;
    const void* pCommands = nullptr;
    bool isDropped = false;
};
thread_local CurrentJob t_Job;

std::mutex s_Mutex;
std::unordered_map<const void*, Work> s_Works;   // by owner; an entry lives until the owner's jobs are called

// DEVIATION(job-work-kept): the game records each on the job's own command buffer
template <typename F>
bool Keep(const void* pCommands, F&& add) {
    if (t_Job.pOwner == nullptr || t_Job.pCommands != pCommands) return false;
    OUNCE_DEVIATION(job-work-kept);
    if (t_Job.isDropped) return true;
    const std::lock_guard lock(s_Mutex);
    add(s_Works[t_Job.pOwner]);
    return true;
}

}  // namespace

Scope::Scope(const void* pOwner, const void* pCommands) {
    t_Job.pOwner = pOwner;
    t_Job.pCommands = pCommands;
}

Scope::~Scope() {
    t_Job.pOwner = nullptr;
    t_Job.pCommands = nullptr;
}

DropScope::DropScope() { t_Job.isDropped = true; }

DropScope::~DropScope() { t_Job.isDropped = false; }

bool KeepWait(const void* pCommands, NvnEventObject* pEvent, u32 mode, u32 value) {   // DEVIATION(job-work-kept)
    return Keep(pCommands, [&](Work& work) { work.waits.push_back({pEvent, mode, value}); });
}

bool KeepBarrier(const void* pCommands, u32 bits) {   // DEVIATION(job-work-kept)
    return Keep(pCommands, [&](Work& work) { work.barrierBits |= bits; });
}

bool KeepGridDispatch(const void* pCommands, DepthBufferDraw& depth, bool isZPrePass, bool readsTable) {   // DEVIATION(job-work-kept)
    return Keep(pCommands, [&](Work& work) { work.dispatches.push_back({&depth, isZPrePass, readsTable}); });
}

void Place(const void* pOwner, DrawHolder& holder) {
    Work work;
    {
        const std::lock_guard lock(s_Mutex);
        const auto entry = s_Works.find(pOwner);
        if (entry == s_Works.end()) return;
        work = std::move(entry->second);
        s_Works.erase(entry);
    }
    nn::gfx::CommandBuffer cmd(holder.pCommands);
    for (const Wait& wait : work.waits) cmd.WaitEvent(wait.pEvent, wait.mode, wait.value);
    if (work.barrierBits != 0) cmd.Barrier(work.barrierBits);
    // Before the job, not after: the dispatch is to see the depth without the job's draws (after them it finds no change
    // and the CPU's culling is given a grid that hides almost nothing)
    for (const GridDispatch& dispatch : work.dispatches) dispatch.pDepth->DispatchNearest(holder, dispatch.isZPrePass, dispatch.readsTable);
}

}  // namespace agl::JobWork
