#include "engine/engine_TaskGraph.h"

#include "nn/os/os_Atomic.h"
#include "nn/os/os_Tick.h"

namespace engine {

namespace {

constexpr s64 PollPeriod = 100'000;   // ns
constexpr s32 PollsBeforeSleep = 9;

constexpr u64 LoadMask = 0xf;
s32 GetLoadShift(s32 core, bool isSecond) { return (core * 8 & 63) + (isSecond ? 4 : 0); }

}  // namespace

bool TaskNode::Take(u32* pLeft) {
    nn::os::AtomicRef<u16> ref(state);
    u16 old = ref.load(nn::os::MemoryOrder_Relaxed);
    do {
        if ((old & (AnyIsDone | HasEnded)) == (AnyIsDone | HasEnded)) return false;
    } while (!ref.compare_exchange_weak(old, static_cast<u16>(old + RunningOne - 1)));
    *pLeft = old & LeftMask;
    return true;
}

void TaskWorker::AddLoad(bool isSecond) {
    if (pLoads == nullptr || core == 0) return;
    const s32 shift = GetLoadShift(core, isSecond);
    nn::os::AtomicRef<u64> loads(*pLoads);
    u64 old = loads.load(nn::os::MemoryOrder_Relaxed);
    while (!loads.compare_exchange_weak(old, (old >> shift & LoadMask) != LoadMask ? old + (u64{1} << shift) : old)) {
    }
}

void TaskWorker::RemoveLoad(bool isSecond) {
    if (pLoads == nullptr || core == 0) return;
    const s32 shift = GetLoadShift(core, isSecond);
    nn::os::AtomicRef<u64> loads(*pLoads);
    u64 old = loads.load(nn::os::MemoryOrder_Relaxed);
    while (!loads.compare_exchange_weak(old, (old >> shift & LoadMask) != 0 ? old - (u64{1} << shift) : old)) {
    }
}

void TaskWorker::Wait() {
    RemoveLoad(false);
    nn::os::WaitLightEvent(&event);
    AddLoad(false);
}

TaskNode* TaskWorker::TakeHanded() {
    nn::os::LockMutex(&handedMutex);
    TaskNode* pNext = nullptr;
    if (handedCount != 0) {
        const auto wrap = [this](s32 index) { return index < handedCapacity ? index : index - handedCapacity; };
        pNext = pHanded[wrap(handedStart)];
        handedStart = wrap(handedStart + 1);
        --handedCount;
    }
    const u64 taken = nn::os::AtomicRef<u64>(pending).exchange(reinterpret_cast<u64>(pNext));
    nn::os::UnlockMutex(&handedMutex);
    return reinterpret_cast<TaskNode*>(taken);
}

bool TaskWorker::Wake() {
    u64 idle = Pending_Idle;
    if (!nn::os::AtomicRef<u64>(pending).compare_exchange_strong(idle, Pending_None)) return false;
    nn::os::SignalLightEvent(&event);
    return true;
}

void TaskGraph::Run(TaskWorker& worker) {
    nn::os::AtomicRef<u32> workerFlags(worker.flags);
    nn::os::AtomicRef<u32> graphFlags(flags);
    nn::os::AtomicRef<u64> pending(worker.pending);
    worker.AddLoad(false);
    s32 polls = 0;           // ... in vain, since the last task
    bool mayStop = true;     // (only before a first task and after each: not while it looks for one)
    while (!(mayStop && (workerFlags.load() & TaskWorker::Flag_Stops) != 0) && (graphFlags.load() & IsDone) == 0) {
        mayStop = false;
        TaskNode* pNode = nullptr;
        s32 queued = 0;
        if (pending.load() > TaskWorker::Pending_Idle) {
            pNode = worker.TakeHanded();
            queued = CountQueued(0, true);
        } else {
            bool isHanded = false;
            pNode = TakeQueued(worker, &queued, &isHanded);
            if (pNode == nullptr) {
                polls = isHanded ? 0 : polls + 1;
                if (isHanded) continue;
                if (worker.core == pollingCore) {
                    nn::os::SleepThread(PollPeriod);
                    continue;
                }
                // (a last look at the queues: what is put there from now on wakes the worker)
                u64 none = TaskWorker::Pending_None;
                if (!pending.compare_exchange_strong(none, TaskWorker::Pending_Idle) && none != TaskWorker::Pending_Idle) continue;
                u64 idle = TaskWorker::Pending_Idle;
                if (CountQueued(0, true) < 1 || !pending.compare_exchange_strong(idle, TaskWorker::Pending_None)) {
                    worker.Wait();
                } else if (polls > PollsBeforeSleep) {
                    nn::os::SleepThread(PollPeriod);
                }
                continue;
            }
        }
        polls = 0;
        WakeWorkers(queued);
        if (pNode->task != 0) {
            const bool isSecond = pNode->isSecondLoad != 0;
            worker.AddLoad(isSecond);
            if (worker.pObserver != nullptr) {
                worker.note = {pNode->task, pNode->colour, 1};
                worker.pObserver->OnTask(&worker.note);
            }
            if ((pNode->task & TaskNode::IsShared) == 0) {
                reinterpret_cast<Task*>(pNode->task)->Run();
            } else {
                TaskContext context{this, pNode};
                reinterpret_cast<SharedTask*>(pNode->task & ~TaskNode::IsShared)->Run(&context);
            }
            if (worker.pObserver != nullptr) {
                worker.note.isStart = 0;
                worker.pObserver->OnTask(&worker.note);
            }
            worker.RemoveLoad(isSecond);
        }
        Finish(*pNode);
        mayStop = true;
    }
    workerFlags.fetch_and(~static_cast<u32>(TaskWorker::Flag_Runs));
    worker.RemoveLoad(false);
}

void TaskGraph::MakeReady(TaskNode& node) {
    if (node.pGate != nullptr) {
        const u32 runs = node.pGate->GetRunCount(node.task);
        node.state = static_cast<u16>((runs & TaskGate::CountMask) | ((runs & TaskGate::AnyIsDone) != 0 ? TaskNode::AnyIsDone : 0));
        if ((runs & TaskGate::CountMask) == 0) {
            Release(node);
            return;
        }
    }
    s32 level = 1;
    if (node.priority == TaskNode::Priority_Normal && levels[2].ready.pSlots != nullptr) level = 2;
    if (node.priority == TaskNode::Priority_First && levels[0].ready.pSlots != nullptr) level = 0;
    levels[level].ready.Push(&node);
}

void TaskGraph::Finish(TaskNode& node) {
    nn::os::AtomicRef<u16> state(node.state);
    u16 old = state.load(nn::os::MemoryOrder_Relaxed);
    while (!state.compare_exchange_weak(old, static_cast<u16>((old - TaskNode::RunningOne) | TaskNode::HasEnded))) {
    }
    if ((old & TaskNode::RunningMask) != TaskNode::RunningOne) return;
    if ((old & TaskNode::AnyIsDone) == 0 && (old & TaskNode::LeftMask) != 0) return;
    Release(node);
    if (&node != &last) return;
    nn::os::AtomicRef<u32>(flags).fetch_or(IsDone);
    for (TaskWorker* pWorker : workers) {
        if (!pWorker->Wake()) nn::os::SignalLightEvent(&pWorker->event);
    }
}

/// The nodes that wait for this one wait no longer
void TaskGraph::Release(TaskNode& node) {
    for (const TaskEdge* pEdge = node.after.pNext; pEdge != &node.after; pEdge = pEdge->pNext) {
        if (nn::os::AtomicRef<s32>(pEdge->pNode->waitCount).fetch_sub(1) == 1) MakeReady(*pEdge->pNode);
    }
    node.after.pNext = &node.after;
    node.after.pPrevious = &node.after;
}

TaskNode* TaskGraph::TakeQueued(const TaskWorker& worker, s32* pLeft, bool* pIsHanded) {
    for (s32 i = 0; i < LevelCount; ++i) {
        Level& level = levels[i];
        u64 position = 0;
        const auto countLeft = [&position](const gsys::PointerRing<TaskNode>& ring) { return static_cast<s32>(ring.writePosition) - static_cast<s32>(position); };
        while (TaskNode* pNode = level.started.pSlots != nullptr ? level.started.TakeOldest(false, &position) : nullptr) {
            const s32 left = countLeft(level.started);
            u32 runs = 0;
            if (!pNode->Take(&runs) || runs == 0) continue;
            if (runs > 1) level.started.Push(pNode);
            *pLeft = left + CountQueued(i, false) + (runs > 1 ? 1 : 0);
            return pNode;
        }
        if (TaskNode* pNode = level.ready.pSlots != nullptr ? level.ready.TakeOldest(false, &position) : nullptr) {
            const s32 left = countLeft(level.ready) + (i + 1 < LevelCount ? CountQueued(i + 1, true) : 0);
            u32 runs = 0;
            if (pNode->Take(&runs) && runs == 1) {
                if (pNode->core != TaskNode::AnyCore && pNode->core != worker.core) {
                    HandTo(pNode->core, *pNode);
                    *pIsHanded = true;
                    return nullptr;
                }
                *pLeft = left;
                return pNode;
            }
            level.started.Push(pNode);
            *pLeft = left + 1;
            return pNode;
        }
    }
    return nullptr;
}

void TaskGraph::HandTo(s32 core, TaskNode& node) {
    for (TaskWorker* pWorker : workers) {
        if (pWorker->core != core) continue;
        if ((nn::os::AtomicRef<u32>(pWorker->flags).load() & TaskWorker::Flag_Stops) != 0) return;
        nn::os::AtomicRef<u64> pending(pWorker->pending);
        u64 old = pending.load(nn::os::MemoryOrder_Relaxed);
        for (;;) {
            if (old <= TaskWorker::Pending_Idle) {
                if (!pending.compare_exchange_weak(old, reinterpret_cast<u64>(&node))) continue;
                if (old == TaskWorker::Pending_Idle) nn::os::SignalLightEvent(&pWorker->event);
                return;
            }
            nn::os::LockMutex(&pWorker->handedMutex);
            old = pending.load();
            const bool isTaken = old > TaskWorker::Pending_Idle;
            if (isTaken && pWorker->handedCount < pWorker->handedCapacity) {
                const s32 index = pWorker->handedStart + pWorker->handedCount++;
                pWorker->pHanded[index < pWorker->handedCapacity ? index : index - pWorker->handedCapacity] = &node;
            }
            nn::os::UnlockMutex(&pWorker->handedMutex);
            if (isTaken) return;
        }
    }
}

void TaskGraph::WakeWorkers(s32 count) {
    if (count < 1) return;
    for (TaskWorker* pWorker : workers) {
        if ((nn::os::AtomicRef<u32>(pWorker->flags).load() & TaskWorker::Flag_Stops) == 0 && pWorker->Wake()) --count;
        if (count < 1) return;
    }
}

/// The nodes queued from the level on (withStarted: also its started ones)
s32 TaskGraph::CountQueued(s32 level, bool withStarted) const {
    s32 count = 0;
    for (s32 i = level; i < LevelCount; ++i) {
        if (i != level || withStarted) count += levels[i].started.GetCount();
        count += levels[i].ready.GetCount();
    }
    return count;
}

}  // namespace engine
