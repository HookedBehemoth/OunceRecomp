// The job queue as libs code: a job queued by priority, the threads' level moved and woken, the queue's signal, and
// a submit from a pool (libs/src/engine/engine_JobQueue.cpp)
#include <cstddef>
#include <cstdio>
#include <initializer_list>

#include "engine/engine_Job.h"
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
s32 g_HereRuns = 0;
engine::Job* g_pHereJob = nullptr;
engine::JobThread* g_pHereThread = nullptr;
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
    g_HereRuns = 0;
    g_pHereJob = nullptr;
    g_pHereThread = nullptr;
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
    engine::JobThreadState states[2] = {{0, 1}, {0, 1}};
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

void InitJob(engine::Job& job) { nn::os::InitializeLightEvent(&job.doneEvent, false, nn::os::EventClearMode_ManualClear); }

}  // namespace

namespace engine {
void JobQueue::Lock() { ++g_Locks; }
void JobQueue::Unlock() { ++g_Unlocks; }
void RunJob(Job&) {}
void TellRunListener(void*, JobRunMessage&) {}
void Job::Fill(const JobArg&) {
    ++g_Fills;
    g_pFilled = this;
}
void RunJobOnThread(Job& job, JobThread& thread) {
    ++g_HereRuns;
    g_pHereJob = &job;
    g_pHereThread = &thread;
}
PoolJob* CastPoolJob(Job* pJob) { return g_CastsPool ? static_cast<PoolJob*>(pJob) : nullptr; }
bool JobThread::SendMessage(u64 message, s32 blockType) {
    ++g_Sends;
    g_pLastSent = this;
    NN_TEST_CHECK(message == Message_Wake && blockType == 1);
    if (g_pSignalOnSend != nullptr) nn::os::SignalLightEvent(g_pSignalOnSend);
    if (!g_SendResult && g_pStopOnRefusal != nullptr) g_pStopOnRefusal->isWaiting = 0;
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
    q.states[0].isWaiting = 0;
    q.queue.WakeThreads(0, nullptr);
    NN_TEST_CHECK(g_Sends == 2 && g_pLastSent == &q.threads[1]);
    q.states[0].isWaiting = 1;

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
    q.states[0].isWaiting = 3;
    q.states[1].isWaiting = 0;
    q.queue.flags = engine::JobQueue::Flag_GuardsThreads;
    q.queue.WakeThreads(0, nullptr);
    NN_TEST_CHECK(g_Sends == 0 && g_Locks == 1 && g_Unlocks == 1);

    // a refused wake: yields and retries while the thread waits; it stopped waiting: given up
    ResetCounts();
    q.states[0].isWaiting = 1;
    g_SendResult = false;
    g_pStopOnRefusal = &q.states[0];
    q.queue.WakeThread(&q.threads[0], nullptr);
    NN_TEST_CHECK(g_Sends == 1 && q.states[0].isWaiting == 0);

    // a thread not in the queue's list: its state read before the list (index -1, as the engine's)
    ResetCounts();
    engine::JobThreadState before = {0, 0};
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
    NN_TEST_CHECK(g_HereRuns == 1 && g_pHereJob == &p.jobs[0] && g_pHereThread == &q.threads[1]);
    NN_TEST_CHECK(!p.jobs[0].queueNode.isLinked() && (p.jobs[0].flags & engine::Job::Flag_Synchronous) != 0);

    // a waited job of another thread: queued and waited for (a worker signals it)
    ResetCounts();
    SetCurrentThread(nullptr);
    engine::PoolJob given{};
    InitJob(given);
    g_pSignalOnSend = &given.doneEvent;
    submit.pJob = &given;
    engine::SubmitJob(&p.pool, submit);
    NN_TEST_CHECK(submit.pJob == &given && given.queueNode.isLinked() && g_Sends == 2 && g_HereRuns == 0);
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

int main() {
    TestPush();
    TestMoveLevel();
    TestWakeThreads();
    TestSignal();
    TestSubmit();
    if (nn::test::g_Failures != 0) {
        std::fprintf(stderr, "%d failures\n", nn::test::g_Failures);
        return 1;
    }
    return 0;
}
