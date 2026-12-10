// A queue thread's loop and a job's run: taken, run, completed and settled (f_836e9140 = thread_resource_calc's loop,
// f_801b8730, f_801bce70, f_836e9bf0, job_run_on_thread); the engine's runs of a job that tells its group (job_tell_group,
// job_pool_run) and its groups (job_function_group_tell, job_member_group_tell)

#include "engine/engine_Calls.h"
#include "engine/engine_Job.h"
#include "engine/engine_Resource.h"
#include "nn/os/os_Atomic.h"
#include "nn/os/os_LightEvent.h"
#include "nn/os/os_MessageQueue.h"
#include "nn/os/os_Thread.h"

namespace engine {

void Job::Execute() {
    Invoke();
    state = State_Running;
}

void Job::TellGroup() {
    if (pGroup == nullptr) return;
    JobRunMessage::Info info = {tag, priority, static_cast<u8>(unk0a & Flag0a_Unk0)};
    TellJobGroup(*pGroup, info);
}

void TellJobGroup(JobGroup& group, JobRunMessage::Info& info) {
    if (static_cast<const JobFunctionGroup&>(group).IsFunctionGroup()) {
        static_cast<JobFunctionGroup&>(group).Tell(info);
    } else if (static_cast<const JobMemberGroup&>(group).IsMemberGroup() ||
               static_cast<const ResourceLoadGroup&>(group).IsResourceLoadGroup()) {
        // (the resource manager's groups: the engine's code calls their function, resource_load_group_tell, which is
        // the member group's with the manager's members inlined)
        static_cast<JobMemberGroup&>(group).Tell(info);
    } else {
        group.Tell(info);
    }
}

void Job::Invoke() {
    if (static_cast<const PoolJob*>(this)->RunsPool()) return static_cast<PoolJob*>(this)->Run();
    DoInvoke();
}

void Job::Finish() {
    if (static_cast<const PoolJob*>(this)->SettlesTicket()) return static_cast<PoolJob*>(this)->SettleTicket();
    DoFinish();
}

void PoolJob::Run() {
    TellGroup();
    OnRun();
}

void PoolJob::OnRun() {
    if (static_cast<const res::HandleJob*>(this)->ReleasesHandle()) return static_cast<res::HandleJob*>(this)->ReleaseHandle();
    DoOnRun();
}

bool JobFunctionGroup::Tell(JobRunMessage::Info& info) {
    if (function == GuestCode{}) return false;
    return CallJobGroupFunction(function, info);
}

bool JobMemberGroup::Tell(JobRunMessage::Info& info) {
    if (pObject == nullptr) return false;
    const bool isVirtual = (adjustment & 1) != 0;
    if (!isVirtual && function == 0) return false;
    void* pThis = static_cast<u8*>(pObject) + (adjustment >> 1);
    const GuestCode code{isVirtual ? *reinterpret_cast<const u64*>(*static_cast<const u8* const*>(pThis) + function) : function};
    return CallJobGroupMember(code, pThis, info);
}

bool ResourceLoadGroup::Tell(JobRunMessage::Info& info) { return JobMemberGroup::Tell(info); }

void Job::Complete(JobDoneResult& result) {
    JobRunMessage::Info info = {tag};
    pRunListener = nullptr;
    JobDoneMessage message = {s_JobDoneMessageVirtuals, static_cast<u8>((flags & Flag_Waited) != 0), this, &info};
    if (JobDoneListener* pListener = pDoneListener; pListener != nullptr) {
        pDoneListener = nullptr;
        pListener->Tell(result, message);
    }
}

void Job::Settle() {
    pThread = nullptr;
    state = State_Finishing;
    Finish();
    state = State_Settling;
    if ((flags & Flag_Signals) != 0) {
        flags &= static_cast<u8>(~Flag_Waited);
        nn::os::SignalLightEvent(&doneEvent);
    }
    nn::os::AtomicThreadFence(nn::os::MemoryOrder_Release);
    flags |= Flag_Ran;
}

void RunJobOnThread(Job& job, JobThread& thread) {
    JobQueue* pQueue = thread.pQueue;
    pQueue->Lock();
    job.pThread = &thread;
    job.state = Job::State_Queued;
    pQueue->Unlock();
    job.Execute();
    pQueue->Lock();
    job.OnInvoked();
    pQueue->Unlock();
    JobDoneResult result = {s_JobDoneResultVirtuals};
    job.Complete(result);
    if ((result.isResubmitted & 1) == 0) {
        pQueue->Lock();
        job.Settle();
        pQueue->Unlock();
    }
}

void JobThread::Calc(u64 message) {
    u8 threadFlags = flags;
    if ((threadFlags & Flag_Paused) == 0) {
        if (message == Message_Pause) {
            flags = threadFlags | Flag_Paused;
            nn::os::SignalLightEvent(&pauseEvent);
            return;
        }
    } else {
        if (message != Message_Resume) return;
        flags = threadFlags & static_cast<u8>(~Flag_Paused);
        nn::os::SignalLightEvent(&pauseEvent);
        threadFlags = flags;
    }

    constexpr u8 Flags_Looking = Flag_Calculating | Flag_TakesNoWake;
    bool wakes = false;
    const s32 interval = yieldInterval;
    s32 untilYield = interval;
    JobQueue* pRunner = pQueue;
    u8 wakeLevel = 0xff;
    flags = threadFlags | Flags_Looking;
    for (;;) {
        u64 pending;
        if (!nn::os::TryPeekLightMessageQueue(&pending, &messages)) pending = 0;
        if (pending == quitMessage || pending == Message_Pause) {
            flags &= static_cast<u8>(~Flags_Looking);
            break;
        }

        s32 partner = -1;
        pRunner->Lock();
        flags &= static_cast<u8>(~Flag_TakesNoWake);
        nn::os::AtomicThreadFence(nn::os::MemoryOrder_SeqCst);
        if (static_cast<s32>(pRunner->queued.count) > 0) {
            Job* pTaken = nullptr;
            pRunner->TakeJob(&pTaken, this);
            pJob = pTaken;
            pRunner->OnJobTaken(&wakes, &partner, pTaken, this);
            wakeLevel = static_cast<u8>(pRunner->level);
        }
        Job* pRunning = pJob;
        if (pRunning == nullptr) {
            flags &= static_cast<u8>(~Flags_Looking);
            pRunner->Signal();
        } else {
            flags |= Flag_Busy | Flag_TakesNoWake;
            pRunning->pThread = this;
            pJob->unk0a = static_cast<u8>((pJob->unk0a & ~Job::Flag0a_Unk0) | (unkd6 > 0 ? Job::Flag0a_Unk0 : 0));
        }
        pRunner->Unlock();
        if (pRunning == nullptr) break;

        if (wakes) {
            wakes = false;
            partner = -1;
            pRunner->WakeThreads(static_cast<s8>(wakeLevel), this);
        } else if (partner >= 0) {
            pRunner->WakeThreadAt(static_cast<u32>(partner), this);
            partner = -1;
        }
        pJob->Execute();
        pRunner->Lock();
        pJob->OnInvoked();
        Job* pRan = pJob;
        pJob = nullptr;
        pRunner->Unlock();
        JobDoneResult result = {s_JobDoneResultVirtuals};
        pRan->Complete(result);
        nn::os::AtomicThreadFence(nn::os::MemoryOrder_Release);

        pRunner->Lock();
        pRunner->OnJobRan(&wakes, pRan->priority, this);
        wakeLevel = static_cast<u8>(pRunner->level);
        pRan->unk0a &= static_cast<u8>(~Job::Flag0a_Unk0);
        if ((result.isResubmitted & 1) == 0) pRan->Settle();
        flags &= static_cast<u8>(~Flag_Busy);
        pRunner->Signal();
        flags &= static_cast<u8>(~Flag_TakesNoWake);
        nn::os::AtomicThreadFence(nn::os::MemoryOrder_SeqCst);
        const u32 left = pRunner->queued.count;
        flags = left != 0 ? static_cast<u8>(flags | Flag_TakesNoWake) : static_cast<u8>(flags & ~Flags_Looking);
        pRunner->Unlock();
        if (left == 0) break;

        if (wakes) {
            wakes = false;
            pRunner->WakeThreads(static_cast<s8>(wakeLevel), this);
            wakeLevel = 0xff;
        }
        if (interval > 0 && --untilYield == 0) {
            nn::os::YieldThread();
            untilYield = interval;
        }
    }
    if (wakes) pRunner->WakeThreads(static_cast<s8>(wakeLevel), this);
    flags &= static_cast<u8>(~Flags_Looking);
}

void ResourceThread::Calc(u64 message) {
    if (message == Message_Physics) {
        static_cast<const PhysicsSystem*>(pPhysicsSystem)->pUnk10->TellResourceThread();
        nn::os::SignalLightEvent(&physicsEvent);
        return;
    }
    JobThread::Calc(message);
}

}  // namespace engine
