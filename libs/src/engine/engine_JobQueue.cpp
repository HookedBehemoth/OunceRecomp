// The job queue: a job queued, the threads' level and their wakes, the queue's signal, a job submitted from a pool, and
// a job taken by a thread (f_801b5b60, f_836e8be0, f_801bf3f0, f_836e8e80, f_801c2630, f_801be320, f_801c26c0,
// f_80036550, f_80d98ff0, f_801b5590, f_801bf890, f_801bf640, f_801be400); a job queued
// from its description (f_801bca90); whether this thread runs a job (f_80b7e970); the engine queue's own lock
// (job_queue_lock_own, job_queue_unlock_own) and sead::Thread's send (sead_thread_send_message)
#include <atomic>
#include <initializer_list>

#include "engine/engine_Job.h"
#include "gsys/gsys_FrameTimer.h"
#include "nn/os/os_LightEvent.h"
#include "nn/os/os_MessageQueue.h"
#include "nn/os/os_Mutex.h"
#include "nn/os/os_Thread.h"
#include "nn/os/os_Tick.h"

namespace engine {

namespace {

const JobThread* GetCurrentThread() {
    return reinterpret_cast<const JobThread*>(nn::os::GetTlsValue(gsys::s_pThreadRegistry->threadSlot));
}

/// The system tick's frequency, read once (f_80e5a5c0)
s64 GetTickFrequency() {
    static const s64 s_Frequency = nn::os::GetSystemTickFrequency();
    return s_Frequency;
}

/// The threshold of the level below the given one, + 1 (at most 0xff); 0 at the lowest
u8 GetNextThreshold(const sead::Buffer<JobLevel>& levels, s8 level) {
    if (level < 1) return 0;
    const u32 threshold = levels.get(static_cast<u8>(level) - 1).threshold;
    return threshold + 1 >= 0xff ? 0xff : static_cast<u8>(threshold + 1);
}

}  // namespace

bool Job::IsRunningHere() const { return pThread != nullptr && state == State_Running && pThread == GetCurrentThread(); }

bool QueueJob(Job& job, JobArg& arg) {
    if (arg.pThread == nullptr && arg.pQueue == nullptr) return false;
    const u8 state = std::atomic_ref<u8>(job.state).load(std::memory_order_relaxed);
    if (state < Job::State_Queued || state == Job::State_Settling) {
        if (state == Job::State_Settling) std::atomic_thread_fence(std::memory_order_acquire);
        // (a settled job whose runner has not marked it ran: its queue's lock taken and let go)
        JobQueue* pRunner = job.pQueue;
        if ((job.flags & Job::Flag_Ran) == 0 && pRunner != nullptr) {
            pRunner->Lock();
            pRunner->Unlock();
        }
    } else if (state != Job::State_Running || job.pThread == nullptr || job.pThread != GetCurrentThread()) {
        return false;
    }

    u8 flags = job.flags;
    if (arg.isWaited == 1 || arg.signals == 1) {
        flags |= Job::Flag_Signals;
    } else {
        flags &= static_cast<u8>(~Job::Flag_Signals);
    }
    job.flags = flags;
    job.flags = static_cast<u8>((flags & ~Job::Flag_Synchronous) | (arg.isWaited << 1));
    job.flags = static_cast<u8>((job.flags & ~Job::Flag_Unk10) | (arg.unk0a << 4));
    if (job.queueNode.isLinked()) return false;
    if ((flags & Job::Flag_Signals) != 0) nn::os::ClearLightEvent(&job.doneEvent);
    job.pQueue = arg.pQueue;
    if (job.pQueue == nullptr) {
        job.pQueue = arg.pThread->pQueue;
        arg.pQueue = job.pQueue;
    }
    job.tag = arg.tag;
    job.pGroup = arg.pGroup;
    job.pRunListener = arg.pRunListener;
    job.pDoneListener = arg.pDoneListener;
    job.pName = arg.pName;
    job.flags &= static_cast<u8>(~Job::Flag_Ran);
    job.Fill(arg);

    if (arg.isWaited == 1) {
        // submitted by one of its queue's threads: run here
        JobQueue& queue = *job.pQueue;
        const JobThread* pCurrent = GetCurrentThread();
        if ((queue.flags & JobQueue::Flag_GuardsThreads) != 0) queue.Lock();
        JobThread* pRunner = nullptr;
        for (JobThread* pThread : queue.threads) {
            if (pThread == pCurrent) {
                pRunner = pThread;
                break;
            }
        }
        if ((queue.flags & JobQueue::Flag_GuardsThreads) != 0) queue.Unlock();
        if (pRunner != nullptr) {
            RunJobOnThread(job, *pRunner);
            return true;
        }
    }
    const JobPush push = {arg.priority, &job};
    if (!job.pQueue->Push(push)) return false;
    if (arg.isWaited == 1) nn::os::WaitLightEvent(&job.doneEvent);
    return true;
}

bool JobEvent::TimedWait(nn::os::Tick ticks) { return nn::os::TimedWaitLightEvent(&event, nn::os::ConvertToTimeSpan(ticks)); }

bool JobThread::IsWakeable() const {
    if ((flags & Flag_TakesNoWake) != 0) return false;
    u64 message;
    if (!nn::os::TryPeekLightMessageQueue(&message, &messages)) message = 0;
    const bool isWakePending = message >= Message_Wake && message <= 3;
    return !isWakePending && message != quitMessage;
}

Job* JobQueue::Front() { return static_cast<s32>(queued.count) > 0 ? queued.itemOf(queued.head.next) : nullptr; }

bool JobQueue::Push(const JobPush& push) {
    Lock();
    Job* pJob = push.pJob;
    if (pJob == nullptr || queued.nodeOf(pJob)->isLinked()) {
        Unlock();
        return false;
    }
    const s32 count = static_cast<s32>(queued.count);
    const u8 frontPriority = count != 0 ? Front()->priority : 0xff;
    const u8 lastPriority = static_cast<u8>(slots.mSize - 1);
    const u8 priority = push.priority < lastPriority ? push.priority : lastPriority;
    pJob->priority = priority;

    // before the first job of the nearest lower priority that has one, else at the end
    Job* pLower = nullptr;
    for (u8 i = priority - 1; i != 0xff; --i) {
        pLower = slots.get(i).pHead;
        if (pLower != nullptr) break;
    }
    const s32 slotIndex = priority < static_cast<u32>(slots.mSize) ? priority : 0;
    if (pLower != nullptr) {
        queued.nodeOf(pJob)->insertBefore(*queued.nodeOf(pLower));
        ++queued.count;
    } else {
        queued.pushBack(pJob);
        nn::os::ClearLightEvent(&slots[slotIndex].event);
    }
    JobSlot& slot = slots[slotIndex];
    if (slot.pHead == nullptr) slot.pHead = pJob;
    pJob->state = Job::State_Queued;
    if (count == 0) nn::os::ClearLightEvent(&idleEvent);
    if (frontPriority != priority && (flags & Flag_MovesLevel) != 0) MoveLevel(nullptr, 1);
    const s8 threadLevel = level;
    Unlock();
    WakeThreads(threadLevel, GetCurrentThread());
    return true;
}

void JobQueue::MoveLevel(bool* pMoved, s32 direction) {
    bool moved = false;
    if (static_cast<u8>(direction) == 1) {
        s8 at = level;
        const s32 levelCount = levels.mSize;
        if (at + 1 < levelCount && queued.count != 0) {
            const u8 priority = Front()->priority;
            if (priority != 0xff && levels.get(at).threshold < priority) {
                do {
                    level = ++at;
                } while (at + 1 < levelCount && levels.get(at).threshold < priority);
                moved = true;
            }
        }
    } else if (static_cast<u8>(direction) == 2) {
        const s8 from = level;
        if (from >= 1) {
            if (queued.count == 0 || Front()->priority == 0xff) {
                level = 0;
                moved = true;
            } else {
                const u8 priority = Front()->priority;
                if (priority <= levels.get(from - 1).threshold) {
                    u8 at = static_cast<u8>(from - 1);
                    level = static_cast<s8>(at);
                    while (at != 0 && priority <= levels.get(at - 1).threshold) level = static_cast<s8>(--at);
                    moved = true;
                }
            }
        }
    }
    nextThreshold = GetNextThreshold(levels, level);
    if (pMoved != nullptr) *pMoved = moved;
}

s32 JobQueue::IndexOfThread(const JobThread* pThread) const {
    for (s32 i = 0; i < threads.mSize; ++i) {
        if (threads[i] == pThread) return i;
    }
    return -1;
}

void JobQueue::WakeThread(JobThread* pThread, const JobThread* pExcept) { WakeThread(pThread, IndexOfThread(pThread), pExcept); }

void JobQueue::WakeThread(JobThread* pThread, s32 index, const JobThread* pExcept) {
    // (a thread not in the list: its state read at index -1, as the game)
    if (pThread == pExcept || threadStates[index]->isActive != 1) return;
    while (pThread->IsWakeable()) {
        if (pThread->SendMessage(JobThread::Message_Wake, 1)) return;
        nn::os::YieldThread();
        if ((threadStates[index]->isActive & 1) == 0) return;
    }
}

void JobQueue::WakeThreadAt(u32 index, const JobThread* pExcept) {
    if ((flags & Flag_GuardsThreads) != 0) Lock();
    if (index < static_cast<u32>(threads.mSize)) {
        if (JobThread* pThread = threads[index]; pThread != nullptr) WakeThread(pThread, index, pExcept);
    }
    if ((flags & Flag_GuardsThreads) != 0) Unlock();
}

void JobQueue::Unpair(JobThreadState& state) {
    state.isActive = 1;
    state.isPaired = 0;
    JobThreadState& partner = *threadStates[state.partner];
    partner.isActive = 0;
    partner.isPaired = 0;
}

void JobQueue::TakeJob(Job** ppJob, const JobThread* pThread) {
    if ((flags & Flag_MovesLevel) != 0) {
        const JobThreadState& state = *threadStates[IndexOfThread(pThread)];
        if (state.level != static_cast<u8>(level) || (state.isActive & 1) == 0) return;
    }
    if ((flags & Flag_GuardsThreads) != 0) Lock();
    bool isBusy = false;
    for (const JobThread* pListed : threads) {
        if ((pListed->flags & JobThread::Flag_Busy) != 0) {
            isBusy = true;
            break;
        }
    }
    if ((flags & Flag_GuardsThreads) != 0) Unlock();

    if (queued.count != 0 || isBusy) {
        for (s32 i = slots.mSize - 1; i >= 0; --i) {
            JobSlot& slot = slots[i];
            if ((slot.flags & JobSlot::Flag_Held) != 0 || slot.pHead == nullptr) continue;
            Job* pJob = slot.pHead;
            if (pPicker != nullptr) {
                // the slot's jobs: up to the first of the nearest lower priority with jobs, else the list's end
                Job* pEnd = nullptr;
                for (s32 lower = i - 1; lower >= 0 && pEnd == nullptr; --lower) pEnd = slots[lower].pHead;
                if (pEnd == nullptr) pEnd = queued.itemOf(&queued.head);
                const JobCursor first = {pJob, queued.offset};
                const JobCursor end = {pEnd, queued.offset};
                pJob = pPicker->Pick({slot.pHead->priority, &first, &end});
                if (pJob == nullptr) continue;
            }
            if (queued.count == 0 && !isBusy) break;
            if (pJob->priority < nextThreshold) return;

            *ppJob = pJob;
            for (u8 index = static_cast<u8>(slots.mSize); index != 0;) {
                --index;
                JobSlot& jobSlot = slots.get(index);
                if (jobSlot.pHead != pJob) continue;
                sead::ListNode* pNext = queued.nodeOf(pJob)->next;
                Job* pNextJob = queued.itemOf(pNext);
                const bool isSamePriority = pNext != &queued.head && pNextJob != nullptr && jobSlot.pHead->priority == pNextJob->priority;
                jobSlot.pHead = isSamePriority ? pNextJob : nullptr;
                break;
            }
            queued.erase(pJob);
            pJob->state = Job::State_Taken;
            return;
        }
        if (queued.count != 0 || isBusy) return;
    }
    nn::os::SignalLightEvent(&idleEvent);
}

void JobQueue::OnJobTaken(bool* pMoved, s32* pPartner, Job* pJob, const JobThread* pThread) {
    if ((flags & Flag_MovesLevel) == 0) return;
    if (pJob != nullptr) {
        JobThreadState& state = *threadStates[IndexOfThread(pThread)];
        if ((pJob->flags & Job::Flag_Unk10) == 0) {
            if (state.isPaired == 1) Unpair(state);
        } else if ((state.isPaired & 1) == 0 && state.partner >= 0) {
            state.isActive = 1;
            state.isPaired = 1;
            JobThreadState& partner = *threadStates[state.partner];
            partner.isActive = 1;
            partner.isPaired = 1;
            *pPartner = state.partner;
        }
        JobLevel& jobLevel = levels.get(level);
        if (jobLevel.threshold == 0xff || jobLevel.threshold < pJob->priority) jobLevel.threshold = pJob->priority;
    }
    MoveLevel(pMoved, 2);
}

void JobQueue::OnJobRan(bool* pMoved, u8 priority, const JobThread* pThread) {
    if ((flags & Flag_MovesLevel) == 0) {
        if (pMoved != nullptr) *pMoved = false;
        return;
    }
    JobThreadState& state = *threadStates[IndexOfThread(pThread)];
    const Job* pFront = Front();
    if ((pFront == nullptr || (pFront->flags & Job::Flag_Unk10) == 0) && state.isPaired == 1) Unpair(state);
    JobLevel& threadLevel = levels.get(state.level);
    if (threadLevel.threshold == priority) {
        // the highest priority its threads run (the game's thread visitor)
        bool isRunning = false;
        s32 highest = -1;
        for (const sead::Buffer<JobThread*>* pThreads : {&threadLevel.threads, &threadLevel.unk10}) {
            for (const JobThread* pListed : *pThreads) {
                if (pListed->pJob == nullptr) continue;
                isRunning = true;
                if (highest < pListed->pJob->priority) highest = pListed->pJob->priority;
            }
        }
        threadLevel.threshold = isRunning ? static_cast<u8>(highest) : 0xff;
    }
    MoveLevel(pMoved, 1);
}

void JobQueue::WakeThreads(s8 threadLevel, const JobThread* pExcept) {
    JobLevel& threadsLevel = levels.get(threadLevel);
    if ((flags & Flag_GuardsThreads) != 0) Lock();
    for (JobThread* pThread : threadsLevel.threads) WakeThread(pThread, pExcept);
    for (JobThread* pThread : threadsLevel.unk10) WakeThread(pThread, pExcept);
    if ((flags & Flag_GuardsThreads) != 0) Unlock();
}

void JobQueue::Signal() {
    Lock();
    if ((flags & Flag_GuardsThreads) != 0) Lock();
    bool isBusy = false;
    for (const JobThread* pThread : threads) {
        if ((pThread->flags & JobThread::Flag_Busy) != 0) {
            isBusy = true;
            break;
        }
    }
    if ((flags & Flag_GuardsThreads) != 0) Unlock();
    if (queued.count != 0) isBusy = true;
    if (!isBusy) nn::os::SignalLightEvent(&idleEvent);

    for (JobSlot& slot : slots) {
        const u8 slotPriority = static_cast<u8>(&slot - slots.begin());
        if ((flags & Flag_GuardsThreads) != 0) Lock();
        Lock();
        bool isRunning = false;
        for (const JobThread* pThread : threads) {
            if (pThread->pJob != nullptr && pThread->pJob->priority == slotPriority) {
                isRunning = true;
                break;
            }
        }
        Unlock();
        if ((flags & Flag_GuardsThreads) != 0) Unlock();
        if (!isRunning && slot.pHead == nullptr) nn::os::SignalLightEvent(&slot.event);
    }
    Unlock();
}

PoolJob* JobPool::Take() {
    nn::os::LockMutex(&takeMutex);
    nn::os::LockMutex(&takeMutex);
    if (List(side).count == 0) {
        nn::os::UnlockMutex(&takeMutex);
        for (;;) {
            nn::os::LockMutex(&returnMutex);
            side = ~side & 1;
            nn::os::ClearLightEvent(&returnedEvent);
            nn::os::UnlockMutex(&returnMutex);
            nn::os::LockMutex(&takeMutex);
            if (List(side).count != 0) break;
            nn::os::UnlockMutex(&takeMutex);
            nn::os::WaitLightEvent(&returnedEvent);
        }
    }
    PoolJob* pJob = nullptr;
    for (;;) {
        for (PoolJob* pListed : List(side)) {
            if ((pListed->flags & Job::Flag_Ran) != 0) {
                pJob = pListed;
                break;
            }
        }
        if (pJob != nullptr) break;
        takeEvent.TimedWait(GetTickFrequency() / 1000);
    }
    nn::os::LockMutex(&takeMutex);
    List(side).erase(pJob);
    nn::os::UnlockMutex(&takeMutex);
    nn::os::UnlockMutex(&takeMutex);
    nn::os::UnlockMutex(&takeMutex);
    return pJob;
}

void SubmitJob(JobPool* pPool, JobSubmit& submit) {
    Job* const pGiven = submit.pJob;
    PoolJob* pJob = static_cast<PoolJob*>(pGiven);
    if (pJob == nullptr) {
        if (pPool->jobCount < 1) return;
        pJob = pPool->Take();
        submit.pJob = pJob;
    }
    JobArg& arg = *submit.pArg;
    if (JobTicket* pTicket = submit.pTicket; pTicket != nullptr) {
        JobQueue* pQueue = arg.pQueue;
        if (pQueue == nullptr) pQueue = arg.pThread != nullptr ? arg.pThread->pQueue : nullptr;
        if (pJob->pTicket == nullptr) {
            pTicket->pJob = pJob;
            pTicket->pQueue = pQueue;
            pQueue->Lock();
            ++pTicket->waiters;
            pQueue->Unlock();
            pTicket->state = JobTicket::State_Pending;
            pJob->pTicket = pTicket;
        }
    }
    if (QueueJob(*pJob, arg)) {
        if (pGiven == nullptr) submit.pJob = nullptr;
        return;
    }

    // not queued: a job the pool gave goes back on it
    PoolJob* pReturned = submit.pJob != nullptr ? CastPoolJob(submit.pJob) : nullptr;
    if (pGiven != nullptr) return;
    if (pReturned != nullptr) pPool->Return(*pReturned);
    submit.pJob = nullptr;
}

void JobQueue::LockOwn() { nn::os::LockMutex(&mutex); }

void JobQueue::UnlockOwn() { nn::os::UnlockMutex(&mutex); }

bool JobThread::SendThreadMessage(u64 message, s32 blockType) {
    if (message == 0) return false;
    if (state == State_Quitting || state == State_Terminated || message == quitMessage) return false;
    if (blockType != 0) return nn::os::TrySendLightMessageQueue(&messages, message);
    nn::os::SendLightMessageQueue(&messages, message);
    return true;
}

}  // namespace engine
