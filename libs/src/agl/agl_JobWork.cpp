#include "agl/agl_JobWork.h"

#include <mutex>
#include <unordered_map>
#include <vector>

#include "agl/agl_DepthBufferDraw.h"
#include "nvn/nvn_Procs.h"

namespace agl::JobWork {

namespace {

struct Wait {
    void* pEvent;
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

template <typename F>
bool Keep(const void* pCommands, F&& add) {
    if (t_Job.pOwner == nullptr || t_Job.pCommands != pCommands) return false;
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

bool KeepWait(const void* pCommands, void* pEvent, u32 mode, u32 value) {
    return Keep(pCommands, [&](Work& work) { work.waits.push_back({pEvent, mode, value}); });
}

bool KeepBarrier(const void* pCommands, u32 bits) {
    return Keep(pCommands, [&](Work& work) { work.barrierBits |= bits; });
}

bool KeepGridDispatch(const void* pCommands, DepthBufferDraw& depth, bool isZPrePass, bool readsTable) {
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
    const nvn::Procs& nvn = nvn::GetProcs();
    for (const Wait& wait : work.waits) nvn.CommandBufferWaitEvent(holder.pCommands, wait.pEvent, wait.mode, wait.value);
    if (work.barrierBits != 0) nvn.CommandBufferBarrier(holder.pCommands, work.barrierBits);
    // Before the job, not after: the dispatch is to see the depth without the job's draws (after them it finds no change
    // and the CPU's culling is given a grid that hides almost nothing)
    for (const GridDispatch& dispatch : work.dispatches) dispatch.pDepth->DispatchNearest(holder, dispatch.isZPrePass, dispatch.readsTable);
}

}  // namespace agl::JobWork
