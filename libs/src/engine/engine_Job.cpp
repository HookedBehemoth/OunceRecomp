// The job queue's tickets and the pool's jobs given back (f_8071e280, f_801b27a0, f_80d99030, f_8002f420)
#include "engine/engine_Job.h"

#include <atomic>

#include "nn/os/os_LightEvent.h"
#include "nn/os/os_Mutex.h"

namespace engine {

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
        const s32 ticketState = std::atomic_ref<s32>(pTicket->state).load(std::memory_order_relaxed);
        if (ticketState == JobTicket::State_Done) std::atomic_thread_fence(std::memory_order_acquire);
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
