// The job queue as libs code: a job queued by priority, the threads' level moved and woken, the queue's signal, a
// submit from a pool, and the queue threads' loop (libs/src/engine/engine_JobQueue.cpp, engine_JobThread.cpp)
#include <cstddef>
#include <cstdio>
#include <initializer_list>

#include "engine/engine_Calls.h"
#include "engine/engine_Job.h"
#include "engine/engine_Resource.h"
#include "engine/engine_Waits.h"
#include "nn/os/os_LightEvent.h"
#include "nn/os/os_MessageQueue.h"
#include "nn/os/os_Mutex.h"
#include "nn/os/os_Thread.h"
#include "test_harness.h"

namespace {

s32 g_Locks = 0;
s32 g_Unlocks = 0;
s32 g_Fills = 0;
engine::Job* g_pFilled = nullptr;
s32 g_Invokes = 0;
engine::Job* g_pInvoked = nullptr;
engine::JobThread* g_pInvokedOn = nullptr;   // the job's thread while it runs
u8 g_InvokedUnk0a = 0;
s32 g_LocksAtInvoke = 0;
s32 g_OnInvokes = 0;
s32 g_LockedAtOnInvoke = 0;                   // the queue's holds at its OnInvoked
s32 g_Finishes = 0;
engine::Job* g_pFinished = nullptr;
s32 g_DoneTells = 0;
engine::JobDoneMessage g_DoneMessage{};
u64 g_DoneTag = 0;
bool g_Resubmits = false;
s32 g_Picks = 0;
engine::JobPickArg g_PickArg{};
engine::JobCursor g_PickFirst{};
engine::JobCursor g_PickEnd{};
engine::Job* g_pPicked = nullptr;
s32 g_PhysicsTells = 0;
void* g_pPhysicsMember = nullptr;
bool g_CastsPool = true;
s32 g_Sends = 0;
engine::JobThread* g_pLastSent = nullptr;
bool g_SendResult = true;
nn::os::LightEventType* g_pSignalOnSend = nullptr;   // (a worker: the waited job has run)
engine::JobThreadState* g_pStopOnRefusal = nullptr;  // (a refused wake: the thread stops waiting)

void ResetCounts() {
    g_Locks = 0;
    g_Unlocks = 0;
    g_Fills = 0;
    g_pFilled = nullptr;
    g_Invokes = 0;
    g_pInvoked = nullptr;
    g_pInvokedOn = nullptr;
    g_InvokedUnk0a = 0;
    g_LocksAtInvoke = 0;
    g_OnInvokes = 0;
    g_LockedAtOnInvoke = 0;
    g_Finishes = 0;
    g_pFinished = nullptr;
    g_DoneTells = 0;
    g_DoneMessage = {};
    g_DoneTag = 0;
    g_Resubmits = false;
    g_Picks = 0;
    g_pPicked = nullptr;
    g_PhysicsTells = 0;
    g_pPhysicsMember = nullptr;
    g_CastsPool = true;
    g_Sends = 0;
    g_pLastSent = nullptr;
    g_SendResult = true;
    g_pSignalOnSend = nullptr;
    g_pStopOnRefusal = nullptr;
}

constexpr s32 kQueueLink = offsetof(engine::Job, queueNode);
constexpr s32 kPoolLink = 0x50;
constexpr s32 kSlots = 3;
constexpr s32 kLevels = 3;
constexpr u64 kQuit = 0x99;

void SetCurrentThread(const engine::JobThread* pThread) {
    nn::os::SetTlsValue(nn::os::TlsSlot{0}, reinterpret_cast<u64>(pThread));
}

/// A queue of three priorities and three levels, its threads two (both on level 0, waiting) and a third that is not
/// the queue's
struct TestQueue {
    engine::JobQueue queue{};
    engine::JobSlot slots[kSlots] = {};
    engine::JobLevel levels[kLevels] = {};
    engine::JobThread threads[2] = {};
    engine::JobThread* pThreads[2] = {&threads[0], &threads[1]};
    engine::JobThreadState states[2] = {{0, 1, 0, 0}, {0, 1, 0, 0}};
    engine::JobThreadState* pStates[2] = {&states[0], &states[1]};
    engine::JobThread* pLevel0[2] = {&threads[0], &threads[1]};
    u64 messageBuffers[2][4] = {};

    TestQueue() {
        queue.queued.init(kQueueLink);
        queue.slots.setBuffer(kSlots, slots);
        queue.levels.setBuffer(kLevels, levels);
        queue.threads.setBuffer(2, pThreads);
        queue.threadStates.setBuffer(2, pStates);
        levels[0].threads.setBuffer(2, pLevel0);
        levels[0].threshold = 0;
        levels[1].threshold = 1;
        levels[2].threshold = 5;
        nn::os::InitializeLightEvent(&queue.idleEvent, true, nn::os::EventClearMode_ManualClear);
        for (engine::JobSlot& slot : slots) nn::os::InitializeLightEvent(&slot.event, true, nn::os::EventClearMode_ManualClear);
        for (s32 i = 0; i < 2; ++i) {
            nn::os::InitializeLightMessageQueue(&threads[i].messages, messageBuffers[i], 4);
            threads[i].quitMessage = kQuit;
            threads[i].pQueue = &queue;
        }
    }
    engine::Job* At(s32 index) {
        sead::ListNode* pNode = queue.queued.head.next;
        for (s32 i = 0; i < index; ++i) pNode = pNode->next;
        return queue.queued.itemOf(pNode);
    }
};

s32 g_GroupTells = 0;                     // TellJobGroup
void* g_pToldGroup = nullptr;
engine::JobRunMessage::Info g_GroupInfo = {};
s32 g_OnRuns = 0;                         // PoolJob::OnRun, and the group's tells before it
s32 g_GroupTellsAtOnRun = -1;
s32 g_FunctionCalls = 0;                  // CallJobGroupFunction / CallJobGroupMember
const void* g_pCalledFunction = nullptr;
void* g_pCalledObject = nullptr;
engine::JobRunMessage::Info* g_pCalledInfo = nullptr;
bool g_FunctionResult = true;

void InitJob(engine::Job& job) { nn::os::InitializeLightEvent(&job.doneEvent, false, nn::os::EventClearMode_ManualClear); }

}  // namespace

namespace engine {
// (a handle's job's release, HandleJob::ReleaseHandle, which a pool job's run may call: never here)
void WaitForChange(std::atomic_ref<u64>, u64&, u64) {}
void WakeWaiters(std::atomic_ref<u64>, u64&) {}
void JobQueue::Lock() { ++g_Locks; }
void JobQueue::Unlock() { ++g_Unlocks; }
void Job::RunQueued() {}
void JobRunListener::Tell(JobRunMessage&) {}
void Job::Fill(const JobArg&) {
    ++g_Fills;
    g_pFilled = this;
}
bool PoolJob::RunsPool() const { return false; }
void Job::DoInvoke() {
    ++g_Invokes;
    g_pInvoked = this;
    g_pInvokedOn = pThread;
    g_InvokedUnk0a = unk0a;
    g_LocksAtInvoke = g_Locks - g_Unlocks;
}
void Job::OnInvoked() {
    ++g_OnInvokes;
    g_LockedAtOnInvoke = g_Locks - g_Unlocks;
}
bool PoolJob::SettlesTicket() const { return false; }
void Job::DoFinish() {
    ++g_Finishes;
    g_pFinished = this;
}
void JobDoneListener::Tell(JobDoneResult& result, JobDoneMessage& message) {
    ++g_DoneTells;
    g_DoneMessage = message;
    g_DoneTag = message.pInfo->tag;
    result.isResubmitted = g_Resubmits ? 1 : 0;
}
Job* JobPicker::Pick(const JobPickArg& arg) {
    ++g_Picks;
    g_PickArg = arg;
    g_PickFirst = *arg.pFirst;
    g_PickEnd = *arg.pEnd;
    return g_pPicked;
}
bool PhysicsResourceMember::TellResourceThread() {
    ++g_PhysicsTells;
    g_pPhysicsMember = this;
    return true;
}
PoolJob* CastPoolJob(Job* pJob) { return g_CastsPool ? static_cast<PoolJob*>(pJob) : nullptr; }
bool JobFunctionGroup::IsFunctionGroup() const { return false; }
bool JobMemberGroup::IsMemberGroup() const { return false; }
bool ResourceLoadGroup::IsResourceLoadGroup() const { return false; }
bool JobGroup::Tell(JobRunMessage::Info& info) {
    ++g_GroupTells;
    g_pToldGroup = this;
    g_GroupInfo = info;
    return true;
}
bool res::HandleJob::ReleasesHandle() const { return false; }
void PoolJob::DoOnRun() {
    ++g_OnRuns;
    g_GroupTellsAtOnRun = g_GroupTells;
}
bool CallJobGroupFunction(GuestCode function, JobRunMessage::Info& info) {
    ++g_FunctionCalls;
    g_pCalledFunction = reinterpret_cast<const void*>(static_cast<u64>(function));
    g_pCalledInfo = &info;
    return g_FunctionResult;
}
bool CallJobGroupMember(GuestCode function, void* pObject, JobRunMessage::Info& info) {
    ++g_FunctionCalls;
    g_pCalledFunction = reinterpret_cast<const void*>(static_cast<u64>(function));
    g_pCalledObject = pObject;
    g_pCalledInfo = &info;
    return g_FunctionResult;
}
bool JobThread::SendMessage(u64 message, s32 blockType) {
    ++g_Sends;
    g_pLastSent = this;
    NN_TEST_CHECK(message == Message_Wake && blockType == 1);
    if (g_pSignalOnSend != nullptr) nn::os::SignalLightEvent(g_pSignalOnSend);
    if (!g_SendResult && g_pStopOnRefusal != nullptr) g_pStopOnRefusal->isActive = 0;
    return g_SendResult;
}
}  // namespace engine

// Push: by priority (clamped to the slots), before the first job of a lower one, else at the end (its slot's event
// cleared); its slot's first job; queued; the idle event cleared by the first; a linked job refused; each push wakes
// the level's threads but this one
void TestPush() {
    ResetCounts();
    TestQueue q;
    SetCurrentThread(&q.threads[1]);
    engine::Job low{}, high{}, clamped{}, lowest{};
    q.queue.flags = 0;
    NN_TEST_CHECK(q.queue.Push({1, &low}));
    NN_TEST_CHECK(q.queue.queued.size() == 1 && low.state == engine::Job::State_Queued && low.priority == 1);
    NN_TEST_CHECK(q.slots[1].pHead == &low && !nn::os::TryWaitLightEvent(&q.slots[1].event));
    NN_TEST_CHECK(!nn::os::TryWaitLightEvent(&q.queue.idleEvent));
    NN_TEST_CHECK(g_Sends == 1 && g_pLastSent == &q.threads[0] && g_Locks == 1 && g_Unlocks == 1);

    NN_TEST_CHECK(q.queue.Push({2, &high}));   // before the priority 1 job: its slot's event stays
    NN_TEST_CHECK(q.At(0) == &high && q.At(1) == &low && q.slots[2].pHead == &high);
    NN_TEST_CHECK(nn::os::TryWaitLightEvent(&q.slots[2].event));
    NN_TEST_CHECK(q.queue.Push({9, &clamped}));   // clamped to 2: before the priority 1 job too, after the other 2
    NN_TEST_CHECK(clamped.priority == 2 && q.At(0) == &high && q.At(1) == &clamped && q.At(2) == &low);
    NN_TEST_CHECK(q.slots[2].pHead == &high);
    NN_TEST_CHECK(q.queue.Push({0, &lowest}));
    NN_TEST_CHECK(q.At(3) == &lowest && q.slots[0].pHead == &lowest && q.queue.queued.size() == 4);
    NN_TEST_CHECK(!q.queue.Push({1, &low}));   // in the list
    NN_TEST_CHECK(!q.queue.Push({1, nullptr}));
    NN_TEST_CHECK(q.queue.queued.size() == 4 && g_Locks == g_Unlocks && g_Sends == 4);

    // the level moves up with a new first priority (MovesLevel): 0 -> 2 for a priority 2 job
    ResetCounts();
    TestQueue moving;
    moving.queue.flags = engine::JobQueue::Flag_MovesLevel;
    engine::Job first{};
    NN_TEST_CHECK(moving.queue.Push({2, &first}));
    NN_TEST_CHECK(moving.queue.level == 2 && moving.queue.nextThreshold == 2);
    NN_TEST_CHECK(g_Sends == 0);   // (level 2 has no threads)
}

// MoveLevel: up while the first job's priority is above the level's threshold, down while it is not above the one
// below; the next threshold follows the level
void TestMoveLevel() {
    ResetCounts();
    TestQueue q;
    engine::Job job{};
    bool moved = false;
    q.queue.MoveLevel(&moved, 1);   // nothing queued
    NN_TEST_CHECK(!moved && q.queue.level == 0 && q.queue.nextThreshold == 0);
    job.priority = 1;
    q.queue.queued.pushBack(&job);
    q.queue.MoveLevel(&moved, 1);   // above 0, not above 1
    NN_TEST_CHECK(moved && q.queue.level == 1 && q.queue.nextThreshold == 1);
    q.queue.MoveLevel(&moved, 1);
    NN_TEST_CHECK(!moved && q.queue.level == 1);
    job.priority = 0xff;   // (none)
    q.queue.MoveLevel(&moved, 1);
    NN_TEST_CHECK(!moved && q.queue.level == 1);
    job.priority = 9;
    q.queue.MoveLevel(&moved, 1);   // to the last level
    NN_TEST_CHECK(moved && q.queue.level == 2 && q.queue.nextThreshold == 2);

    job.priority = 1;
    q.queue.MoveLevel(&moved, 2);   // not above level 1's threshold: down to 1; level 0's is below it
    NN_TEST_CHECK(moved && q.queue.level == 1 && q.queue.nextThreshold == 1);
    q.queue.MoveLevel(&moved, 2);   // above level 0's threshold: stays
    NN_TEST_CHECK(!moved && q.queue.level == 1 && q.queue.nextThreshold == 1);
    job.priority = 0;
    q.queue.level = 2;
    q.queue.MoveLevel(nullptr, 2);   // to the lowest
    NN_TEST_CHECK(q.queue.level == 0 && q.queue.nextThreshold == 0);
    q.queue.level = 2;
    q.queue.queued.erase(&job);
    q.queue.MoveLevel(&moved, 2);   // nothing queued: the lowest
    NN_TEST_CHECK(moved && q.queue.level == 0);
    q.queue.MoveLevel(&moved, 2);
    NN_TEST_CHECK(!moved && q.queue.level == 0);

    q.levels[0].threshold = 0xfe;   // the next threshold saturates
    q.queue.level = 1;
    q.queue.MoveLevel(&moved, 3);   // neither way: only the next threshold
    NN_TEST_CHECK(!moved && q.queue.level == 1 && q.queue.nextThreshold == 0xff);
}

// WakeThreads / IsWakeable: the level's waiting threads but this one, each until it takes the wake (yielding while it
// still waits); not one with a wake (or 2, 3, its quit message) pending, nor one that takes none
void TestWakeThreads() {
    ResetCounts();
    TestQueue q;
    SetCurrentThread(&q.threads[1]);
    q.queue.WakeThreads(0, &q.threads[1]);
    NN_TEST_CHECK(g_Sends == 1 && g_pLastSent == &q.threads[0]);
    q.states[0].isActive = 0;
    q.queue.WakeThreads(0, nullptr);
    NN_TEST_CHECK(g_Sends == 2 && g_pLastSent == &q.threads[1]);
    q.states[0].isActive = 1;

    for (const u64 pending : {u64{1}, u64{2}, u64{3}, kQuit}) {
        nn::os::SendLightMessageQueue(&q.threads[0].messages, pending);
        NN_TEST_CHECK(!q.threads[0].IsWakeable());
        u64 taken = 0;
        nn::os::ReceiveLightMessageQueue(&taken, &q.threads[0].messages);
    }
    nn::os::SendLightMessageQueue(&q.threads[0].messages, 4);
    NN_TEST_CHECK(q.threads[0].IsWakeable());
    u64 taken = 0;
    nn::os::ReceiveLightMessageQueue(&taken, &q.threads[0].messages);
    q.threads[0].flags = engine::JobThread::Flag_TakesNoWake;
    NN_TEST_CHECK(!q.threads[0].IsWakeable());
    q.threads[0].flags = 0;

    // a waiting state other than 1 is not woken; the lists read under a second hold of the lock (GuardsThreads)
    ResetCounts();
    q.states[0].isActive = 3;
    q.states[1].isActive = 0;
    q.queue.flags = engine::JobQueue::Flag_GuardsThreads;
    q.queue.WakeThreads(0, nullptr);
    NN_TEST_CHECK(g_Sends == 0 && g_Locks == 1 && g_Unlocks == 1);

    // a refused wake: yields and retries while the thread waits; it stopped waiting: given up
    ResetCounts();
    q.states[0].isActive = 1;
    g_SendResult = false;
    g_pStopOnRefusal = &q.states[0];
    q.queue.WakeThread(&q.threads[0], nullptr);
    NN_TEST_CHECK(g_Sends == 1 && q.states[0].isActive == 0);

    // a thread not in the queue's list: its state read before the list (index -1, as the engine's)
    ResetCounts();
    engine::JobThreadState before = {0, 0, 0, 0};
    engine::JobThreadState* pStates[3] = {&before, &q.states[0], &q.states[1]};
    q.queue.threadStates.setBuffer(2, &pStates[1]);
    engine::JobThread stranger{};
    q.queue.WakeThread(&stranger, nullptr);
    NN_TEST_CHECK(g_Sends == 0);
}

// Signal: the idle event when no thread is busy and none is queued; each slot's with no job and no thread on its
// priority
void TestSignal() {
    ResetCounts();
    TestQueue q;
    engine::Job queued{}, running{};
    for (engine::JobSlot& slot : q.slots) nn::os::ClearLightEvent(&slot.event);
    nn::os::ClearLightEvent(&q.queue.idleEvent);
    q.queue.Signal();
    NN_TEST_CHECK(nn::os::TryWaitLightEvent(&q.queue.idleEvent));
    for (engine::JobSlot& slot : q.slots) NN_TEST_CHECK(nn::os::TryWaitLightEvent(&slot.event));
    NN_TEST_CHECK(g_Locks == 4 && g_Unlocks == 4);

    for (engine::JobSlot& slot : q.slots) nn::os::ClearLightEvent(&slot.event);
    nn::os::ClearLightEvent(&q.queue.idleEvent);
    q.threads[1].flags = engine::JobThread::Flag_Busy;
    running.priority = 2;
    q.threads[1].pJob = &running;
    q.slots[0].pHead = &queued;
    q.queue.Signal();
    NN_TEST_CHECK(!nn::os::TryWaitLightEvent(&q.queue.idleEvent));
    NN_TEST_CHECK(!nn::os::TryWaitLightEvent(&q.slots[0].event) && nn::os::TryWaitLightEvent(&q.slots[1].event));
    NN_TEST_CHECK(!nn::os::TryWaitLightEvent(&q.slots[2].event));
    q.threads[1].flags = 0;
    q.queue.queued.pushBack(&queued);   // queued: busy
    q.queue.Signal();
    NN_TEST_CHECK(!nn::os::TryWaitLightEvent(&q.queue.idleEvent));
}

/// A pool of two jobs on side 0 (the first not run yet), its mutexes recursive
struct TestPool {
    engine::JobPool pool{};
    engine::PoolJob jobs[2] = {};

    TestPool() {
        pool.lists[0].init(kPoolLink);
        pool.lists[1].init(kPoolLink);
        nn::os::InitializeMutex(&pool.takeMutex, true, 0);
        nn::os::InitializeMutex(&pool.returnMutex, false, 0);
        nn::os::InitializeLightEvent(&pool.returnedEvent, false, nn::os::EventClearMode_ManualClear);
        nn::os::InitializeLightEvent(&pool.takeEvent.event, false, nn::os::EventClearMode_AutoClear);
        pool.jobCount = 2;
        for (engine::PoolJob& job : jobs) {
            InitJob(job);
            job.pPool = &pool;
            pool.lists[0].pushBack(&job);
        }
        jobs[1].flags = engine::Job::Flag_Ran;
    }
};

// SubmitJob: a run job taken from the pool (a side without jobs flips), tied to the ticket, filled and queued; a
// waited one of a queue thread run there; one that cannot be queued back on the pool; a given job kept
void TestSubmit() {
    ResetCounts();
    TestQueue q;
    TestPool p;
    SetCurrentThread(nullptr);
    engine::JobTicket ticket{};
    engine::JobArg arg;
    arg.isWaited = 0;
    arg.signals = 0;
    arg.unk0a = 1;
    arg.priority = 1;
    arg.pThread = &q.threads[0];
    arg.tag = 0x77;
    arg.pName = "Job";
    engine::JobSubmit submit;
    submit.pArg = &arg;
    submit.pTicket = &ticket;
    engine::SubmitJob(&p.pool, submit);
    engine::PoolJob& taken = p.jobs[1];
    NN_TEST_CHECK(submit.pJob == nullptr && p.pool.lists[0].size() == 1 && taken.queueNode.isLinked());
    NN_TEST_CHECK(ticket.pJob == &taken && ticket.pQueue == &q.queue && ticket.waiters == 1);
    NN_TEST_CHECK(ticket.state == engine::JobTicket::State_Pending && taken.pTicket == &ticket);
    NN_TEST_CHECK(arg.pQueue == &q.queue && taken.pQueue == &q.queue && taken.tag == 0x77 && taken.pName == arg.pName);
    NN_TEST_CHECK(taken.flags == engine::Job::Flag_Unk10 && g_Fills == 1 && g_pFilled == &taken);
    NN_TEST_CHECK(q.At(0) == &taken && taken.state == engine::Job::State_Queued && taken.priority == 1);

    // the side has no run job left: flipped to the other, where a run one was given back
    ResetCounts();
    p.jobs[0].flags = engine::Job::Flag_Ran;
    p.pool.lists[0].erase(&p.jobs[0]);
    p.pool.Return(p.jobs[0]);   // on side 1
    engine::JobArg waited;
    waited.priority = 0;
    waited.pQueue = &q.queue;
    submit.pArg = &waited;
    submit.pTicket = nullptr;
    SetCurrentThread(&q.threads[1]);   // a queue thread: run here
    engine::SubmitJob(&p.pool, submit);
    NN_TEST_CHECK(p.pool.side == 1 && p.pool.lists[1].size() == 0 && submit.pJob == nullptr);
    NN_TEST_CHECK(g_Invokes == 1 && g_pInvoked == &p.jobs[0] && g_pInvokedOn == &q.threads[1] && g_Finishes == 1);
    NN_TEST_CHECK(p.jobs[0].state == engine::Job::State_Settling && p.jobs[0].pThread == nullptr);
    NN_TEST_CHECK(!p.jobs[0].queueNode.isLinked() && (p.jobs[0].flags & engine::Job::Flag_Synchronous) != 0);

    // a waited job of another thread: queued and waited for (a worker signals it)
    ResetCounts();
    SetCurrentThread(nullptr);
    engine::PoolJob given{};
    InitJob(given);
    g_pSignalOnSend = &given.doneEvent;
    submit.pJob = &given;
    engine::SubmitJob(&p.pool, submit);
    NN_TEST_CHECK(submit.pJob == &given && given.queueNode.isLinked() && g_Sends == 2 && g_Invokes == 0);
    NN_TEST_CHECK((given.flags & engine::Job::Flag_Signals) != 0);

    // in a list already: a given job kept; a pool's job back on the pool (the other side)
    ResetCounts();
    given.state = 0;
    engine::SubmitJob(&p.pool, submit);
    NN_TEST_CHECK(submit.pJob == &given && g_Fills == 0);
    engine::PoolJob pooled{};
    InitJob(pooled);
    pooled.pPool = &p.pool;
    pooled.flags = engine::Job::Flag_Ran;
    p.pool.lists[1].pushBack(&pooled);
    engine::JobArg nowhere;   // no thread, no queue
    submit.pJob = nullptr;
    submit.pArg = &nowhere;
    engine::SubmitJob(&p.pool, submit);
    NN_TEST_CHECK(submit.pJob == nullptr && p.pool.lists[0].size() == 1 && *p.pool.lists[0].begin() == &pooled);
    NN_TEST_CHECK(g_Fills == 0);

    // busy elsewhere (queued): not filled; no pool jobs at all: nothing
    ResetCounts();
    engine::PoolJob busy{};
    busy.state = engine::Job::State_Queued;
    submit.pJob = &busy;
    submit.pArg = &waited;
    engine::SubmitJob(&p.pool, submit);
    NN_TEST_CHECK(submit.pJob == &busy && g_Fills == 0);
    p.pool.jobCount = 0;
    submit.pJob = nullptr;
    engine::SubmitJob(&p.pool, submit);
    NN_TEST_CHECK(submit.pJob == nullptr && g_Fills == 0);
}

// TakeJob: the first job of the highest priority with jobs, its slot's first moved on; none below the next
// threshold; a held slot passed over; the picker asked for a slot's jobs (to the next lower one's first, else the
// list's end); the idle event when nothing is queued and no thread is busy; a thread off the queue's level takes none
void TestTakeJob() {
    ResetCounts();
    TestQueue q;
    SetCurrentThread(&q.threads[1]);
    q.queue.flags = 0;
    engine::Job a{}, b{}, c{};
    q.queue.Push({2, &a});
    q.queue.Push({2, &b});
    q.queue.Push({1, &c});
    engine::Job* pTaken = nullptr;
    q.queue.TakeJob(&pTaken, &q.threads[0]);
    NN_TEST_CHECK(pTaken == &a && a.state == engine::Job::State_Taken && !a.queueNode.isLinked());
    NN_TEST_CHECK(q.slots[2].pHead == &b && q.queue.queued.size() == 2 && q.At(0) == &b);
    pTaken = nullptr;
    q.queue.TakeJob(&pTaken, &q.threads[0]);
    NN_TEST_CHECK(pTaken == &b && q.slots[2].pHead == nullptr && q.slots[1].pHead == &c);

    q.queue.nextThreshold = 2;
    pTaken = nullptr;
    q.queue.TakeJob(&pTaken, &q.threads[0]);
    NN_TEST_CHECK(pTaken == nullptr && c.queueNode.isLinked());
    q.queue.nextThreshold = 0;
    engine::Job d{};
    q.queue.Push({2, &d});
    q.slots[2].flags = engine::JobSlot::Flag_Held;
    q.queue.TakeJob(&pTaken, &q.threads[0]);
    NN_TEST_CHECK(pTaken == &c && q.slots[1].pHead == nullptr && q.slots[2].pHead == &d);
    q.slots[2].flags = 0;

    engine::Job e{};
    q.queue.Push({0, &e});   // d (2), e (0)
    engine::JobPicker picker{};
    q.queue.pPicker = &picker;
    g_pPicked = &d;
    pTaken = nullptr;
    q.queue.TakeJob(&pTaken, &q.threads[0]);
    NN_TEST_CHECK(g_Picks == 1 && pTaken == &d && g_PickArg.priority == 2 && g_PickFirst.pJob == &d && g_PickEnd.pJob == &e);
    NN_TEST_CHECK(g_PickFirst.linkOffset == kQueueLink && q.slots[2].pHead == nullptr);
    g_pPicked = nullptr;
    pTaken = nullptr;
    q.queue.TakeJob(&pTaken, &q.threads[0]);
    NN_TEST_CHECK(g_Picks == 2 && pTaken == nullptr && g_PickArg.priority == 0 && g_PickFirst.pJob == &e);
    NN_TEST_CHECK(g_PickEnd.pJob == q.queue.queued.itemOf(&q.queue.queued.head) && e.queueNode.isLinked());
    q.queue.pPicker = nullptr;
    q.queue.TakeJob(&pTaken, &q.threads[0]);
    NN_TEST_CHECK(pTaken == &e && q.queue.queued.size() == 0);

    nn::os::ClearLightEvent(&q.queue.idleEvent);
    q.threads[1].flags = engine::JobThread::Flag_Busy;
    q.queue.TakeJob(&pTaken, &q.threads[0]);
    NN_TEST_CHECK(!nn::os::TryWaitLightEvent(&q.queue.idleEvent));
    q.threads[1].flags = 0;
    q.queue.TakeJob(&pTaken, &q.threads[0]);
    NN_TEST_CHECK(nn::os::TryWaitLightEvent(&q.queue.idleEvent));

    engine::Job f{};
    q.queue.Push({1, &f});
    q.queue.flags = engine::JobQueue::Flag_MovesLevel;
    q.queue.level = 1;
    pTaken = nullptr;
    q.queue.TakeJob(&pTaken, &q.threads[0]);   // the thread is on level 0
    NN_TEST_CHECK(pTaken == nullptr);
    q.states[0].level = 1;
    q.states[0].isActive = 0;
    q.queue.TakeJob(&pTaken, &q.threads[0]);
    NN_TEST_CHECK(pTaken == nullptr);
    q.states[0].isActive = 1;
    q.queue.TakeJob(&pTaken, &q.threads[0]);
    NN_TEST_CHECK(pTaken == &f);
}

// OnJobTaken / OnJobRan: a job of Flag_Unk10 pairs the thread with its partner (both active), another unpairs it (the
// partner inactive); the level's threshold raised to a taken job's priority, after a run set to the highest its
// threads run (none: 0xff); the level moved down after a take, up after a run; nothing without MovesLevel
void TestJobLevels() {
    ResetCounts();
    TestQueue q;
    SetCurrentThread(&q.threads[1]);
    q.queue.flags = engine::JobQueue::Flag_MovesLevel;
    q.states[0].partner = 1;
    q.states[1].partner = 0;
    engine::Job paired{};
    paired.flags = engine::Job::Flag_Unk10;
    paired.priority = 2;
    bool moved = true;
    s32 partner = -1;
    q.queue.OnJobTaken(&moved, &partner, &paired, &q.threads[0]);
    NN_TEST_CHECK(partner == 1 && q.states[0].isActive == 1 && q.states[0].isPaired == 1);
    NN_TEST_CHECK(q.states[1].isActive == 1 && q.states[1].isPaired == 1);
    NN_TEST_CHECK(q.levels[0].threshold == 2 && !moved && q.queue.nextThreshold == 0);
    engine::Job single{};
    single.priority = 1;
    partner = -1;
    q.queue.OnJobTaken(&moved, &partner, &single, &q.threads[0]);
    NN_TEST_CHECK(partner == -1 && q.states[0].isActive == 1 && q.states[0].isPaired == 0);
    NN_TEST_CHECK(q.states[1].isActive == 0 && q.states[1].isPaired == 0 && q.levels[0].threshold == 2);
    q.queue.level = 2;
    q.queue.OnJobTaken(&moved, &partner, nullptr, &q.threads[0]);   // nothing queued: down to 0
    NN_TEST_CHECK(moved && q.queue.level == 0 && q.queue.nextThreshold == 0);

    engine::Job running{};
    running.priority = 1;
    q.threads[1].pJob = &running;
    q.levels[0].threshold = 2;
    q.queue.OnJobRan(&moved, 2, &q.threads[0]);
    NN_TEST_CHECK(q.levels[0].threshold == 1 && !moved);
    q.threads[1].pJob = nullptr;
    q.queue.OnJobRan(&moved, 3, &q.threads[0]);   // not its threshold: kept
    NN_TEST_CHECK(q.levels[0].threshold == 1);
    q.queue.OnJobRan(&moved, 1, &q.threads[0]);
    NN_TEST_CHECK(q.levels[0].threshold == 0xff);

    engine::Job first{};
    q.queue.Push({2, &first});
    q.queue.level = 0;
    q.levels[0].threshold = 0;
    q.states[0].isPaired = 1;
    q.queue.OnJobRan(&moved, 5, &q.threads[0]);   // the first job is not of Flag_Unk10: unpaired; the level up to 2
    NN_TEST_CHECK(q.states[0].isPaired == 0 && moved && q.queue.level == 2 && q.queue.nextThreshold == 2);

    q.queue.flags = 0;
    moved = true;
    partner = -1;
    q.queue.OnJobRan(&moved, 0, &q.threads[0]);
    NN_TEST_CHECK(!moved);
    moved = true;
    q.queue.OnJobTaken(&moved, &partner, &paired, &q.threads[0]);
    NN_TEST_CHECK(moved && partner == -1);
}

namespace {
engine::PhysicsSystem g_Physics{};
}  // namespace

void* const engine::pPhysicsSystem = &g_Physics;

// Calc: each queued job taken, run (its thread set, outside the lock), told its run under the lock, completed and
// settled, until none is left (the idle event); a resubmitted job not settled; paused until resumed; a pending pause
// or quit message stops it; the resource thread's physics message
void TestCalc() {
    ResetCounts();
    TestQueue q;
    q.queue.flags = 0;
    engine::JobThread& thread = q.threads[0];
    SetCurrentThread(&thread);
    nn::os::InitializeLightEvent(&thread.pauseEvent, false, nn::os::EventClearMode_ManualClear);
    engine::JobDoneListener listener{};
    engine::Job first{}, second{};
    InitJob(first);
    InitJob(second);
    first.flags = engine::Job::Flag_Signals | engine::Job::Flag_Waited;
    first.tag = 0x55;
    first.pDoneListener = &listener;
    q.queue.Push({1, &first});
    q.queue.Push({2, &second});
    thread.unkd6 = 1;
    thread.yieldInterval = 1;
    ResetCounts();
    thread.Calc(0);
    NN_TEST_CHECK(g_Invokes == 2 && g_pInvoked == &first && g_pInvokedOn == &thread && g_OnInvokes == 2 && g_Finishes == 2);
    NN_TEST_CHECK(g_LocksAtInvoke == 0 && g_LockedAtOnInvoke == 1 && g_Locks == g_Unlocks);
    NN_TEST_CHECK(g_InvokedUnk0a == engine::Job::Flag0a_Unk0 && (first.unk0a & engine::Job::Flag0a_Unk0) == 0);
    NN_TEST_CHECK(g_DoneTells == 1 && g_DoneMessage.pJob == &first && g_DoneMessage.isWaited == 1 && g_DoneTag == 0x55);
    NN_TEST_CHECK(first.pDoneListener == nullptr && first.pRunListener == nullptr);
    NN_TEST_CHECK(first.state == engine::Job::State_Settling && second.state == engine::Job::State_Settling);
    NN_TEST_CHECK((first.flags & engine::Job::Flag_Ran) != 0 && (first.flags & engine::Job::Flag_Waited) == 0);
    NN_TEST_CHECK(nn::os::TryWaitLightEvent(&first.doneEvent) && !nn::os::TryWaitLightEvent(&second.doneEvent));
    NN_TEST_CHECK(first.pThread == nullptr && thread.pJob == nullptr && thread.flags == 0);
    NN_TEST_CHECK(q.queue.queued.size() == 0 && nn::os::TryWaitLightEvent(&q.queue.idleEvent));

    engine::Job again{};
    InitJob(again);
    again.pDoneListener = &listener;
    q.queue.Push({0, &again});
    ResetCounts();
    g_Resubmits = true;
    thread.Calc(0);
    NN_TEST_CHECK(g_Invokes == 1 && g_DoneTells == 1 && g_Finishes == 0);
    NN_TEST_CHECK(again.state == engine::Job::State_Running && (again.flags & engine::Job::Flag_Ran) == 0);

    engine::Job later{};
    InitJob(later);
    q.queue.Push({0, &later});
    ResetCounts();
    thread.Calc(engine::JobThread::Message_Pause);
    NN_TEST_CHECK((thread.flags & engine::JobThread::Flag_Paused) != 0 && nn::os::TryWaitLightEvent(&thread.pauseEvent));
    nn::os::ClearLightEvent(&thread.pauseEvent);
    thread.Calc(0);
    NN_TEST_CHECK(g_Invokes == 0 && later.queueNode.isLinked());
    thread.Calc(engine::JobThread::Message_Resume);
    NN_TEST_CHECK((thread.flags & engine::JobThread::Flag_Paused) == 0 && nn::os::TryWaitLightEvent(&thread.pauseEvent));
    NN_TEST_CHECK(g_Invokes == 1 && later.state == engine::Job::State_Settling);

    engine::Job held{};
    InitJob(held);
    q.queue.Push({0, &held});
    ResetCounts();
    for (const u64 pending : {kQuit, engine::JobThread::Message_Pause}) {
        nn::os::SendLightMessageQueue(&thread.messages, pending);
        thread.Calc(0);
        NN_TEST_CHECK(g_Invokes == 0 && g_Locks == 0 && held.queueNode.isLinked() && thread.flags == 0);
        u64 taken = 0;
        nn::os::ReceiveLightMessageQueue(&taken, &thread.messages);
    }
    nn::os::SendLightMessageQueue(&thread.messages, engine::JobThread::Message_Wake);   // a wake does not stop it
    thread.Calc(0);
    NN_TEST_CHECK(g_Invokes == 1 && held.state == engine::Job::State_Settling);

    engine::ResourceThread resource{};
    nn::os::InitializeLightEvent(&resource.physicsEvent, false, nn::os::EventClearMode_ManualClear);
    engine::PhysicsResourceMember member{};
    g_Physics.pUnk10 = &member;
    ResetCounts();
    resource.Calc(engine::ResourceThread::Message_Physics);
    NN_TEST_CHECK(g_PhysicsTells == 1 && g_pPhysicsMember == &member && nn::os::TryWaitLightEvent(&resource.physicsEvent));
}

// RunJobOnThread: run on the thread, told under the lock, completed and settled under the lock (not when
// resubmitted); a pool job's finish: its ticket settled and released (the job back on its pool), no ticket: back on
// the pool, a ticket without a queue: settled only
void TestRunOnThread() {
    ResetCounts();
    TestQueue q;
    TestPool p;
    engine::PoolJob job{};
    InitJob(job);
    job.flags = engine::Job::Flag_Signals;
    engine::RunJobOnThread(job, q.threads[1]);
    NN_TEST_CHECK(g_Invokes == 1 && g_pInvokedOn == &q.threads[1] && g_LocksAtInvoke == 0 && g_OnInvokes == 1);
    NN_TEST_CHECK(g_LockedAtOnInvoke == 1 && g_Finishes == 1 && g_Locks == 3 && g_Unlocks == 3);
    NN_TEST_CHECK(job.state == engine::Job::State_Settling && job.pThread == nullptr && (job.flags & engine::Job::Flag_Ran) != 0);
    NN_TEST_CHECK(nn::os::TryWaitLightEvent(&job.doneEvent));
    ResetCounts();
    engine::JobDoneListener listener{};
    g_Resubmits = true;
    job.pDoneListener = &listener;
    job.flags = 0;
    engine::RunJobOnThread(job, q.threads[1]);
    NN_TEST_CHECK(g_DoneTells == 1 && g_Finishes == 0 && job.state == engine::Job::State_Running && g_Locks == 2);

    ResetCounts();
    engine::PoolJob& pooled = p.jobs[0];
    p.pool.lists[0].erase(&pooled);
    engine::JobTicket ticket{};
    ticket.state = engine::JobTicket::State_Pending;
    ticket.waiters = 1;
    ticket.pJob = &pooled;
    ticket.pQueue = &q.queue;
    pooled.pTicket = &ticket;
    pooled.pQueue = &q.queue;
    pooled.SettleTicket();
    NN_TEST_CHECK(ticket.state == engine::JobTicket::State_Done && ticket.waiters == 0 && ticket.pJob == nullptr);
    NN_TEST_CHECK(pooled.pTicket == nullptr && p.pool.lists[1].size() == 1 && *p.pool.lists[1].begin() == &pooled);
    p.pool.lists[1].erase(&pooled);
    pooled.SettleTicket();
    NN_TEST_CHECK(p.pool.lists[1].size() == 1);
    p.pool.lists[1].erase(&pooled);
    engine::JobTicket lone{};
    lone.waiters = 1;
    lone.pJob = &pooled;
    pooled.pTicket = &lone;
    pooled.SettleTicket();
    NN_TEST_CHECK(lone.state == engine::JobTicket::State_Done && lone.waiters == 1 && pooled.pTicket == &lone);
    NN_TEST_CHECK(p.pool.lists[1].size() == 0);
}

// sead::Thread's send: none of message 0, while quitting or terminated, nor of the quit message; a nonblocking send
// fails on a full queue; a blocking one puts it there
void TestSendThreadMessage() {
    engine::JobThread thread{};
    u64 buffer[1] = {};
    nn::os::InitializeLightMessageQueue(&thread.messages, buffer, 1);
    thread.quitMessage = kQuit;
    NN_TEST_CHECK(!thread.SendThreadMessage(0, 1) && !thread.SendThreadMessage(kQuit, 1));
    thread.state = engine::JobThread::State_Quitting;
    NN_TEST_CHECK(!thread.SendThreadMessage(5, 1));
    thread.state = engine::JobThread::State_Terminated;
    NN_TEST_CHECK(!thread.SendThreadMessage(5, 0));
    thread.state = 2;
    NN_TEST_CHECK(thread.SendThreadMessage(5, 1) && !thread.SendThreadMessage(6, 1));
    u64 received = 0;
    NN_TEST_CHECK(nn::os::TryReceiveLightMessageQueue(&received, &thread.messages) && received == 5);
    NN_TEST_CHECK(thread.SendThreadMessage(7, 0));
    NN_TEST_CHECK(nn::os::TryReceiveLightMessageQueue(&received, &thread.messages) && received == 7);
}

// The engine queue's own lock: its mutex
void TestLockOwn() {
    engine::JobQueue queue{};
    nn::os::InitializeMutex(&queue.mutex, false, 0);
    queue.LockOwn();
    NN_TEST_CHECK(nn::os::IsMutexLockedByCurrentThread(&queue.mutex));
    queue.UnlockOwn();
    NN_TEST_CHECK(!nn::os::IsMutexLockedByCurrentThread(&queue.mutex));
}

// A job's group told its tag, priority and Flag0a_Unk0 (none without a group); a pool job's run tells it, then runs its
// own part; the function group calls its function (none: false); the member group calls the member function on the
// adjusted object, from the object's table when it is virtual (none without object or function)
void TestTellGroup() {
    ResetCounts();
    g_GroupTells = 0;
    g_OnRuns = 0;
    engine::PoolJob job{};
    job.tag = 0x77;
    job.priority = 3;
    job.unk0a = 0xff;
    job.TellGroup();
    NN_TEST_CHECK(g_GroupTells == 0);
    engine::JobGroup group{};
    job.pGroup = &group;
    job.TellGroup();
    NN_TEST_CHECK(g_GroupTells == 1 && g_pToldGroup == &group && g_GroupInfo.tag == 0x77);
    NN_TEST_CHECK(g_GroupInfo.priority == 3 && g_GroupInfo.isUnk0 == 1);
    job.Run();
    NN_TEST_CHECK(g_GroupTells == 2 && g_OnRuns == 1 && g_GroupTellsAtOnRun == 2);
    job.pGroup = nullptr;
    job.Run();
    NN_TEST_CHECK(g_GroupTells == 2 && g_OnRuns == 2);

    engine::JobRunMessage::Info info = {0x55, 1, 0};
    g_FunctionCalls = 0;
    engine::JobFunctionGroup functions{};
    NN_TEST_CHECK(!functions.Tell(info) && g_FunctionCalls == 0);
    s32 function = 0;
    functions.function = engine::GuestCode{reinterpret_cast<u64>(&function)};
    g_FunctionResult = false;
    NN_TEST_CHECK(!functions.Tell(info) && g_FunctionCalls == 1 && g_pCalledFunction == &function && g_pCalledInfo == &info);
    g_FunctionResult = true;
    NN_TEST_CHECK(functions.Tell(info) && g_FunctionCalls == 2);

    struct Object {
        const void* const* pVirtuals;
        u8 unk08[8];
    };
    s32 member = 0;
    const void* const table[3] = {nullptr, nullptr, &member};
    Object objects[2] = {};
    objects[1].pVirtuals = table;
    engine::JobMemberGroup members{};
    NN_TEST_CHECK(!members.Tell(info) && g_FunctionCalls == 2);   // no object
    members.pObject = &objects[0];
    NN_TEST_CHECK(!members.Tell(info) && g_FunctionCalls == 2);   // no function
    members.function = reinterpret_cast<u64>(&function);
    members.adjustment = static_cast<s64>(sizeof(Object)) * 2;
    NN_TEST_CHECK(members.Tell(info) && g_FunctionCalls == 3 && g_pCalledFunction == &function);
    NN_TEST_CHECK(g_pCalledObject == &objects[1] && g_pCalledInfo == &info);
    members.function = 2 * sizeof(void*);   // virtual: the adjusted object's table's third
    members.adjustment = static_cast<s64>(sizeof(Object)) * 2 + 1;
    NN_TEST_CHECK(members.Tell(info) && g_FunctionCalls == 4 && g_pCalledFunction == &member && g_pCalledObject == &objects[1]);
    members.function = 0;   // virtual at offset 0: called (its table's first)
    NN_TEST_CHECK(members.Tell(info) && g_FunctionCalls == 5 && g_pCalledFunction == nullptr);
}

int main() {
    TestSendThreadMessage();
    TestLockOwn();
    TestTellGroup();
    TestPush();
    TestMoveLevel();
    TestWakeThreads();
    TestSignal();
    TestSubmit();
    TestTakeJob();
    TestJobLevels();
    TestCalc();
    TestRunOnThread();
    if (nn::test::g_Failures != 0) {
        std::fprintf(stderr, "%d failures\n", nn::test::g_Failures);
        return 1;
    }
    return 0;
}
