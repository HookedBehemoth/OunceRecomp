// A queue thread's loop and a job's run: taken, run, completed and settled (f_836e9140 = engine::ResourceThread::Calc's
// loop, f_801b8730, f_801bce70, f_836e9bf0, engine::RunJobOnThread); the engine's runs of a job that tells its group
// (engine::Job::TellGroup, engine::PoolJob::Run) and its groups (engine::JobFunctionGroup::Tell,
// engine::JobMemberGroup::Tell)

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
    state = JobState::Running;
}

void Job::TellGroup() {
    if (pGroup == nullptr) return;
    JobRunMessage::Info info = {tag, priority, static_cast<u8>(nn::util::ToUnderlying(runFlags & JobRunFlag::OnMarkedThread))};
    TellJobGroup(*pGroup, info);
}

void TellJobGroup(JobGroup& group, JobRunMessage::Info& info) {
    if (static_cast<const JobFunctionGroup&>(group).IsFunctionGroup()) {
        static_cast<JobFunctionGroup&>(group).Tell(info);
    } else if (static_cast<const JobMemberGroup&>(group).IsMemberGroup() ||
               static_cast<const ResourceLoadGroup&>(group).IsResourceLoadGroup()) {
        // (the resource manager's groups: the engine's code calls their function, engine::ResourceLoadGroup::Tell, which is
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
    if (pObject == nullptr || method.IsNull()) return false;
    u8* const pThis = method.GetThis(pObject);
    return CallJobGroupMember(method.GetCode(pThis), pThis, info);
}

bool ResourceLoadGroup::Tell(JobRunMessage::Info& info) { return JobMemberGroup::Tell(info); }

void Job::Complete(JobDoneResult& result) {
    JobRunMessage::Info info = {tag};
    pRunListener = nullptr;
    JobDoneMessage message = {s_JobDoneMessageVirtuals, static_cast<u8>(NN_UTIL_HAS_ANY(flags, JobFlag::Waited)), this, &info};
    if (JobDoneListener* pListener = pDoneListener; pListener != nullptr) {
        pDoneListener = nullptr;
        pListener->Tell(result, message);
    }
}

void Job::Settle() {
    pThread = nullptr;
    state = JobState::Finishing;
    Finish();
    state = JobState::Settling;
    if (NN_UTIL_HAS_ANY(flags, JobFlag::Signals)) {
        flags = flags & ~JobFlag::Waited;
        nn::os::SignalLightEvent(&doneEvent);
    }
    nn::os::AtomicThreadFence(nn::os::MemoryOrder_Release);
    flags = flags | JobFlag::Ran;
}

void RunJobOnThread(Job& job, JobThread& thread) {
    JobQueue* pQueue = thread.pQueue;
    pQueue->Lock();
    job.pThread = &thread;
    job.state = JobState::Queued;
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
    JobThreadFlag threadFlags = flags;
    if (!NN_UTIL_HAS_ANY(threadFlags, JobThreadFlag::Paused)) {
        if (message == nn::util::ToUnderlying(JobThreadMessage::Pause)) {
            flags = threadFlags | JobThreadFlag::Paused;
            nn::os::SignalLightEvent(&pauseEvent);
            return;
        }
    } else {
        if (message != nn::util::ToUnderlying(JobThreadMessage::Resume)) return;
        flags = threadFlags & ~JobThreadFlag::Paused;
        nn::os::SignalLightEvent(&pauseEvent);
        threadFlags = flags;
    }

    constexpr JobThreadFlag looking = JobThreadFlag::Calculating | JobThreadFlag::TakesNoWake;
    bool wakes = false;
    const s32 interval = yieldInterval;
    s32 untilYield = interval;
    JobQueue* pRunner = pQueue;
    u8 wakeLevel = 0xff;
    flags = threadFlags | looking;
    for (;;) {
        u64 pending;
        if (!nn::os::TryPeekLightMessageQueue(&pending, &messages)) pending = 0;
        if (pending == quitMessage || pending == nn::util::ToUnderlying(JobThreadMessage::Pause)) {
            flags = flags & ~looking;
            break;
        }

        s32 partner = -1;
        pRunner->Lock();
        flags = flags & ~JobThreadFlag::TakesNoWake;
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
            flags = flags & ~looking;
            pRunner->Signal();
        } else {
            flags = flags | JobThreadFlag::Busy | JobThreadFlag::TakesNoWake;
            pRunning->pThread = this;
            pJob->runFlags = (pJob->runFlags & ~JobRunFlag::OnMarkedThread) | (marksJobs > 0 ? JobRunFlag::OnMarkedThread : JobRunFlag::None);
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
        pRan->runFlags = pRan->runFlags & ~JobRunFlag::OnMarkedThread;
        if ((result.isResubmitted & 1) == 0) pRan->Settle();
        flags = flags & ~JobThreadFlag::Busy;
        pRunner->Signal();
        flags = flags & ~JobThreadFlag::TakesNoWake;
        nn::os::AtomicThreadFence(nn::os::MemoryOrder_SeqCst);
        const u32 left = pRunner->queued.count;
        flags = left != 0 ? flags | JobThreadFlag::TakesNoWake : flags & ~looking;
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
    flags = flags & ~looking;
}

void ResourceThread::Calc(u64 message) {
    if (message == nn::util::ToUnderlying(JobThreadMessage::Physics)) {
        static_cast<const PhysicsSystem*>(pPhysicsSystem)->pUnk10->TellResourceThread();
        nn::os::SignalLightEvent(&physicsEvent);
        return;
    }
    JobThread::Calc(message);
}

}  // namespace engine
