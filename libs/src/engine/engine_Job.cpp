// The job queue's tickets, a job's wait and the pool's jobs given back (f_8071e280, f_801b27a0, f_80d99030,
// f_80036920, f_8002f420, f_801b6120, f_836e9890)
#include "engine/engine_Job.h"

#include "gsys/gsys_FrameTimer.h"
#include "nn/os/os_Atomic.h"
#include "nn/os/os_LightEvent.h"
#include "nn/os/os_Mutex.h"
#include "nn/os/os_Thread.h"

namespace engine {

void WaitJob(Job& job) {
    JobQueue* pQueue = job.pQueue;
    if (pQueue == nullptr) return;
    pQueue->Lock();
    const u8 state = nn::os::AtomicRef<u8>(job.state).load(nn::os::MemoryOrder_Relaxed);
    if (state == Job::State_Settling) nn::os::AtomicThreadFence(nn::os::MemoryOrder_Acquire);
    if (state <= Job::State_Done || state == Job::State_Settling) {
        pQueue->Unlock();
        return;
    }
    if (state != Job::State_Queued) {
        nn::os::ClearLightEvent(&job.doneEvent);
        job.flags |= Job::Flag_Signals | Job::Flag_Waited;
        pQueue->Unlock();
        nn::os::WaitLightEvent(&job.doneEvent);
        return;
    }

    // still queued: taken off its slot and the queue, run here
    sead::OffsetList<Job>& queued = pQueue->queued;
    JobSlot& slot = pQueue->slots.get(job.priority);
    if (slot.pHead == &job) {
        sead::ListNode* pNext = queued.nodeOf(&job)->next;
        Job* pNextJob = pNext != &queued.head ? queued.itemOf(pNext) : nullptr;
        slot.pHead = pNextJob != nullptr && pNextJob->priority == job.priority ? pNextJob : nullptr;
    }
    sead::ListNode* pFront = static_cast<s32>(queued.count) > 0 ? queued.head.next : nullptr;
    const bool wasFirst = pFront != nullptr && &job == queued.itemOf(pFront);
    queued.erase(&job);
    job.pThread = nullptr;
    job.pDoneListener = nullptr;
    JobRunMessage::Info info = {job.tag};
    JobRunMessage message = {s_JobRunMessageVirtuals, &job, &info};
    if (JobRunListener* pListener = job.pRunListener; pListener != nullptr) {
        job.pRunListener = nullptr;
        pListener->Tell(message);
    }
    JobQueue* pRunner = job.pQueue;
    pRunner->Lock();
    job.RunQueued();
    job.state = Job::State_Done;
    if ((job.flags & Job::Flag_Signals) != 0) {
        job.flags &= static_cast<u8>(~Job::Flag_Waited);
        nn::os::SignalLightEvent(&job.doneEvent);
    }
    nn::os::AtomicThreadFence(nn::os::MemoryOrder_Release);
    job.flags |= Job::Flag_Ran;
    pRunner->Unlock();
    pQueue->Signal();
    if (!wasFirst) {
        pQueue->Unlock();
        return;
    }
    bool moved = false;
    if ((pQueue->flags & JobQueue::Flag_MovesLevel) != 0) pQueue->MoveLevel(&moved, 2);
    const s8 threadLevel = pQueue->level;
    pQueue->Unlock();
    if (moved) {
        pQueue->WakeThreads(threadLevel, reinterpret_cast<const JobThread*>(nn::os::GetTlsValue(gsys::s_pThreadRegistry->threadSlot)));
    }
}

void JobPool::Return(PoolJob& job) {
    nn::os::LockMutex(&returnMutex);
    lists[~side & 1].pushBack(&job);
    nn::os::SignalLightEvent(&returnedEvent);
    nn::os::UnlockMutex(&returnMutex);
}

void PoolJob::Release() {
    JobQueue* pRunner = pQueue;
    pRunner->Lock();
    if (pTicket != nullptr) {
        const s32 ticketState = nn::os::AtomicRef<s32>(pTicket->state).load(nn::os::MemoryOrder_Relaxed);
        if (ticketState == JobTicket::State_Done) nn::os::AtomicThreadFence(nn::os::MemoryOrder_Acquire);
        if (ticketState == JobTicket::State_Done || ticketState == JobTicket::State_Failed) {
            JobPool* pOwner = pPool;
            pTicket = nullptr;
            if (pOwner != nullptr) pOwner->Return(*this);
        } else {
            pTicket = nullptr;
        }
    }
    pRunner->Unlock();
}

void PoolJob::SettleTicket() {
    if (pTicket != nullptr) {
        pTicket->state = JobTicket::State_Done;
    } else if (pPool != nullptr) {
        pPool->Return(*this);
    }
    if (JobTicket* pSettled = pTicket; pSettled != nullptr && pSettled->pQueue != nullptr) pSettled->Release();
}

void JobTicket::Release() {
    JobQueue* pRunner = pQueue;
    pRunner->Lock();
    if (waiters <= 0 || --waiters == 0) {
        if (pJob != nullptr) {
            pJob->Release();
            pJob = nullptr;
        }
    }
    pRunner->Unlock();
}

void JobTicket::Wait() {
    JobQueue* pRunner = pQueue;
    if (pRunner == nullptr || pJob == nullptr) return;
    pRunner->Lock();
    ++waiters;
    pRunner->Unlock();
    if (pJob != nullptr) WaitJob(*pJob);
    Release();
}

bool JobTicket::WaitDone() {
    JobQueue* pRunner = pQueue;
    if (pRunner == nullptr || pJob == nullptr) return true;
    pRunner->Lock();
    ++waiters;
    pRunner->Unlock();
    if (pJob != nullptr) nn::os::WaitLightEvent(&pJob->doneEvent);
    Release();
    return true;
}

}  // namespace engine
