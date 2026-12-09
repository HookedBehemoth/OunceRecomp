// The resource system's handles and units (engine_Resource.cpp): a handle let go, its unit back on the manager's free
// ring when it was the last holder; the ticket's wait and release; the ring's positions, laps and a full ring; the
// handle's queries (settled, done, failed, ready), its update and its report; the manager's request and the handle's wait
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <new>
#include <utility>

#include "engine/engine_Calls.h"
#include "engine/engine_Resource.h"
#include "gsys/gsys_FrameTimer.h"
#include "nn/os/os_LightEvent.h"
#include "nn/os/os_Thread.h"
#include "nn/util/util_Hash.h"
#include "sead/sead_SafeString.h"
#include "test_harness.h"

namespace {

s32 g_QueueLocks = 0;     // the job queue's lock taken
s32 g_QueueUnlocks = 0;
s32 g_Wakes = 0;
engine::res::ResourceUnit* g_pClearOnWait = nullptr;   // (a handle whose unit the wait takes)
engine::res::Handle* g_pWaitHandle = nullptr;
s32 g_Reports = 0;
s32 g_LastReport = -100;
const char* g_pLastPath = nullptr;
s32 g_Creates = 0;
sead::Heap* g_pCreateHeap = nullptr;        // the resource's heap while it is made
bool g_CreateResult = true;
s32 g_SetUps = 0;
sead::Heap* g_pSetUpHeap = nullptr;
bool g_SetUpResult = true;
engine::res::BinaryResource* g_pBinary = nullptr;   // what the cast gives
engine::res::PagedHeap* g_pPagedHeap = nullptr;
u64 g_AllocatorSize = 0;
s32 g_Requests = 0;
const char* g_pRequestPath = nullptr;
engine::res::ResourceUnit* g_pRequestUnit = nullptr;
s32 g_RequestStatus = 4;                    // what the stub's job leaves in the handle with a unit
s32 g_PackUsersAfterJob = -1;               // (the manager's pack users the job leaves; -1: untouched)
engine::res::FileLoadArg g_Request;         // the request the job was given (copied)
engine::res::LoadJobArg g_Job;              // its description
engine::JobSubmit g_Submit;
engine::JobPool* g_pSubmitPool = nullptr;
s32 g_JobRuns = 0;
engine::Job* g_pRunJob = nullptr;
s32 g_QueueSignals = 0;
s32 g_LevelMoves = 0;
s32 g_LevelDirection = 0;
bool g_LevelMoved = false;                  // what the level's move answers
s32 g_ThreadWakes = 0;
u8 g_WokenLevel = 0;
void* g_pToldListener = nullptr;
engine::Job* g_pToldJob = nullptr;
u64 g_ToldTag = 0;
s32 g_ListenerRequests = 0;
s32 g_Destroys = 0;                         // the heap pool's objects destroyed
sead::Heap* g_pDestroyed = nullptr;
const char* g_pListenerPath = nullptr;
// the manager's per-thread tables (priority, hold, pack) and this thread's object of each
// (the pack table a real one: the thread pack's release finds the thread's pack in it, by its TLS slot 1)
char g_TableStorage[2];
engine::res::ThreadContextTable g_PackTable = {nn::os::TlsSlot{1}, nullptr, {}, nullptr};
engine::res::ThreadContextTable* const g_pTables[3] = {
    reinterpret_cast<engine::res::ThreadContextTable*>(&g_TableStorage[0]),
    reinterpret_cast<engine::res::ThreadContextTable*>(&g_TableStorage[1]),
    &g_PackTable,
};
void* g_pContexts[3] = {};
engine::res::ResourceListener g_Listener;
s32 g_HolderChanges = 0;                    // ChangeUnitHolders: the calls, the count, the holders it leaves
s32 g_HolderCount = 0;
s32 g_HoldersAfter = 0;
s32 g_UnitReleases = 0;                     // QueueUnitRelease
engine::res::ResourceMgr* g_pReleaseMgr = nullptr;
engine::res::ResourceUnit* g_pReleasedUnit = nullptr;
s32 g_Teardowns = 0;                        // TeardownUnit: the calls, the tag, the answer
u64 g_TeardownTag = 0;
bool g_TeardownResult = true;
s32 g_AllocatorSettles = 0;                 // SettleAllocator
void* g_pSettledAllocator = nullptr;
s32 g_CacheClears = 0;                      // ClearSourceCache: the sources in order, the count, the one that lets go
const engine::res::ResourceSource* g_pClearedSources[8] = {};
s32 g_ClearCount = 0;
const engine::res::ResourceSource* g_pFreeingSource = nullptr;

using engine::res::Handle;
using engine::res::ResourceMgr;
using engine::res::ResourceUnit;
using engine::res::HoldContext;
using engine::res::PriorityContext;
using engine::res::UnitRing;
using engine::res::LoadArg;
using engine::res::Resource;

constexpr s32 kUnits = 4;
constexpr s32 kRing = 4;

struct Fixture {
    std::unique_ptr<ResourceMgr> pMgr = std::make_unique<ResourceMgr>();
    ResourceUnit units[kUnits] = {};
    UnitRing::Cell cells[kRing] = {};
    UnitRing::Cell countCells[kRing] = {};
    char paths[kUnits][8] = {};

    Fixture() {
        std::memset(pMgr.get(), 0, sizeof(ResourceMgr));
        pMgr->units.count = kUnits;
        pMgr->units.pUnits = units;
        pMgr->freeUnits.capacity = kRing;
        pMgr->freeUnits.pCells = cells;
        for (s32 i = 0; i < kRing; ++i) cells[i].sequence = static_cast<u64>(i);   // empty: each cell's first position
        pMgr->countUnits.capacity = kRing;
        pMgr->countUnits.pCells = countCells;
        for (s32 i = 0; i < kRing; ++i) countCells[i].sequence = static_cast<u64>(i);
        for (s32 i = 0; i < kUnits; ++i) {
            std::memset(paths[i], 'p', sizeof(paths[i]));   // unterminated: the report ends it
            units[i].pPath = paths[i];
            units[i].pathCapacity = sizeof(paths[i]);
        }
        for (ResourceUnit& unit : units) {   // the jobs have run
            nn::os::InitializeLightEvent(&unit.loadJob.doneEvent, true, nn::os::EventClearMode_ManualClear);
            nn::os::InitializeLightEvent(&unit.secondJob.doneEvent, true, nn::os::EventClearMode_ManualClear);
            nn::os::InitializeLightEvent(&unit.madeEvent, true, nn::os::EventClearMode_ManualClear);
        }
        pMgr->ppPriorityContexts = &g_pTables[0];
        pMgr->ppHoldContexts = &g_pTables[1];
        pMgr->ppPackContexts = &g_pTables[2];
        pMgr->pListener = &g_Listener;
        pMgr->pJobPool = reinterpret_cast<engine::JobPool*>(uintptr_t{0x90});
        pMgr->pMainThreadJob = reinterpret_cast<engine::Job*>(uintptr_t{0xa0});
        pMgr->pMainThread = reinterpret_cast<engine::JobThread*>(uintptr_t{0x3000});
        pMgr->pLoaderThreadsBegin = reinterpret_cast<const void*>(uintptr_t{0x1000});
        pMgr->pLoaderThreadsEnd = reinterpret_cast<const void*>(uintptr_t{0x2000});
        nn::os::SetTlsValue(nn::os::TlsSlot{0}, 0);   // this thread: not a loader
        engine::res::s_pResourceMgr = pMgr.get();
    }
    ~Fixture() { engine::res::s_pResourceMgr = nullptr; }

    static void Hold(Handle& handle, ResourceUnit& unit, s32 users) {
        handle.flags = 2;   // requested
        handle.pUnit = &unit;
        unit.users = users;
    }
};

// A job queue of one slot, its jobs linked at +0x40 (the pool's at +0x50)
constexpr s32 kQueueLink = 0x40;
constexpr s32 kPoolLink = 0x50;
struct TestQueue {
    engine::JobQueue queue{};
    engine::JobSlot slot{};

    TestQueue() {
        queue.slots.setBuffer(1, &slot);
        queue.queued.init(kQueueLink);
    }
    void Push(engine::Job& job) {
        job.state = engine::Job::State_Queued;
        job.pQueue = &queue;
        if (slot.pHead == nullptr) slot.pHead = &job;
        queue.queued.pushBack(&job);
    }
};

void ResetCounts() {
    g_QueueLocks = 0;
    g_QueueUnlocks = 0;
    g_Wakes = 0;
    g_pClearOnWait = nullptr;
    g_pWaitHandle = nullptr;
    g_Reports = 0;
    g_LastReport = -100;
    g_pLastPath = nullptr;
    g_Creates = 0;
    g_pCreateHeap = nullptr;
    g_CreateResult = true;
    g_SetUps = 0;
    g_pSetUpHeap = nullptr;
    g_SetUpResult = true;
    g_pBinary = nullptr;
    g_pPagedHeap = nullptr;
    g_AllocatorSize = 0;
    g_Requests = 0;
    g_pRequestPath = nullptr;
    g_pRequestUnit = nullptr;
    g_RequestStatus = 4;
    g_PackUsersAfterJob = -1;
    g_Request = engine::res::FileLoadArg();
    g_Job = engine::res::LoadJobArg();
    g_Submit = engine::JobSubmit();
    g_pSubmitPool = nullptr;
    g_JobRuns = 0;
    g_pRunJob = nullptr;
    g_QueueSignals = 0;
    g_LevelMoves = 0;
    g_LevelDirection = 0;
    g_LevelMoved = false;
    g_ThreadWakes = 0;
    g_WokenLevel = 0;
    g_pToldListener = nullptr;
    g_pToldJob = nullptr;
    g_ToldTag = 0;
    g_ListenerRequests = 0;
    g_Destroys = 0;
    g_pDestroyed = nullptr;
    g_HolderChanges = 0;
    g_HolderCount = 0;
    g_HoldersAfter = 0;
    g_UnitReleases = 0;
    g_pReleaseMgr = nullptr;
    g_pReleasedUnit = nullptr;
    g_Teardowns = 0;
    g_TeardownTag = 0;
    g_TeardownResult = true;
    g_AllocatorSettles = 0;
    g_pSettledAllocator = nullptr;
    g_CacheClears = 0;
    g_ClearCount = 0;
    g_pFreeingSource = nullptr;
    g_pListenerPath = nullptr;
    for (void*& pContext : g_pContexts) pContext = nullptr;
}

// The last holder's unload: state released, the unit's number + 1 pushed, the cell's sequence one more
void TestUnloadLastHolder() {
    ResetCounts();
    Fixture f;
    Handle handle;
    Fixture::Hold(handle, f.units[2], 0);
    handle.Unload();
    NN_TEST_CHECK((handle.flags & Handle::StateMask) == Handle::State_Released);
    NN_TEST_CHECK((handle.flags & Handle::Flag_Requested) == 0);
    NN_TEST_CHECK(handle.pUnit == nullptr);
    NN_TEST_CHECK(f.units[2].users == -1);
    NN_TEST_CHECK(f.pMgr->freeUnits.tail == 1);
    NN_TEST_CHECK(f.cells[0].value == 3);
    NN_TEST_CHECK(f.cells[0].sequence == 1);
    NN_TEST_CHECK(g_Wakes == 1);
    NN_TEST_CHECK(g_JobRuns == 0);

    // a second unload does nothing: the handle is no longer requested
    handle.Unload();
    NN_TEST_CHECK(f.pMgr->freeUnits.tail == 1);
}

// Another holder keeps the unit: nothing pushed; a unit outside the array is never pushed
void TestUnloadSharedAndForeign() {
    ResetCounts();
    Fixture f;
    Handle shared;
    Fixture::Hold(shared, f.units[1], 1);
    shared.Unload();
    NN_TEST_CHECK(shared.pUnit == nullptr);
    NN_TEST_CHECK(f.units[1].users == 0);
    NN_TEST_CHECK(f.pMgr->freeUnits.tail == 0);

    ResourceUnit foreign = {};
    Handle outside;
    Fixture::Hold(outside, foreign, 0);
    outside.Unload();
    NN_TEST_CHECK(outside.pUnit == nullptr);
    NN_TEST_CHECK(foreign.users == -1);
    NN_TEST_CHECK(f.pMgr->freeUnits.tail == 0);
}

// The ring: positions wrap over the cells (laps), a full ring takes nothing more
void TestFreeRing() {
    ResetCounts();
    Fixture f;
    UnitRing& ring = f.pMgr->freeUnits;
    for (u64 i = 0; i < kRing; ++i) NN_TEST_CHECK(ring.Push(i + 1));
    NN_TEST_CHECK(ring.tail == kRing);
    // full: the cell of position 4 still holds position 0's value (its sequence 1 < 4), 4 - head(0) >= 4
    NN_TEST_CHECK(!ring.Push(9));
    NN_TEST_CHECK(ring.tail == kRing);

    // the unit's last holder on a full ring: the number is lost (as the game's)
    Handle handle;
    Fixture::Hold(handle, f.units[0], 0);
    handle.Unload();
    NN_TEST_CHECK(handle.pUnit == nullptr);
    NN_TEST_CHECK(ring.tail == kRing);

    // two popped (as the game's pop leaves a cell: the sequence one lap on): the next lap's positions go there
    f.cells[0].sequence = kRing;
    f.cells[1].sequence = kRing + 1;
    ring.head = 2;
    NN_TEST_CHECK(ring.Push(7));
    NN_TEST_CHECK(ring.Push(8));
    NN_TEST_CHECK(f.cells[0].value == 7 && f.cells[0].sequence == kRing + 1);
    NN_TEST_CHECK(f.cells[1].value == 8 && f.cells[1].sequence == kRing + 2);
    NN_TEST_CHECK(ring.tail == kRing + 2);
}

// The ring's pop: the first number, its cell left for the next lap's push; an empty ring answers 0 when it stops; a
// popped 0 is passed over; the remaining count is the tail less the popped position
void TestRingPop() {
    ResetCounts();
    Fixture f;
    UnitRing& ring = f.pMgr->freeUnits;
    s32 remaining = -1;
    NN_TEST_CHECK(ring.Pop(&remaining, true) == 0 && remaining == 0);
    NN_TEST_CHECK(ring.Push(3) && ring.Push(5));
    NN_TEST_CHECK(ring.Pop(&remaining, true) == 3 && remaining == 2);
    NN_TEST_CHECK(f.cells[0].value == 0 && f.cells[0].sequence == kRing && ring.head == 1);
    NN_TEST_CHECK(ring.Pop(nullptr, true) == 5 && ring.head == 2);
    remaining = -1;
    NN_TEST_CHECK(ring.Pop(&remaining, true) == 0 && remaining == 0 && ring.head == 2);
    NN_TEST_CHECK(!ring.Push(0) && ring.tail == 2);   // no number 0
    f.cells[2].sequence = 3;   // (a 0 there, as a cleared cell leaves it)
    ring.tail = 3;
    NN_TEST_CHECK(ring.Push(9));
    NN_TEST_CHECK(ring.Pop(&remaining, true) == 9 && remaining == 1 && ring.head == 4);
    NN_TEST_CHECK(f.cells[2].sequence == 2 + kRing && f.cells[3].sequence == 3 + kRing);
}

// The units' pool: a free entry's unit (the list's head one tag on, the entry cleared; a next of none sign-extended
// into the head), else a released unit off the ring (its release job settled) put back first on the list and taken;
// nothing: null
void TestUnitPool() {
    ResetCounts();
    Fixture f;
    engine::res::UnitPool& pool = f.pMgr->units;
    u64 entries[kUnits] = {1, 0xffffffff, 0, 0};
    UnitRing::Cell recycleCells[kRing] = {};
    for (s32 i = 0; i < kRing; ++i) recycleCells[i].sequence = static_cast<u64>(i);
    pool.freeList.pEntries = entries;
    pool.freeList.head = 0;
    pool.capacity = kUnits;
    pool.recycled.capacity = kRing;
    pool.recycled.pCells = recycleCells;
    NN_TEST_CHECK(pool.Take() == &f.units[0]);
    NN_TEST_CHECK(pool.freeList.head == ((u64{1} << 32) | 1) && entries[0] == 0);
    NN_TEST_CHECK(pool.Take() == &f.units[1]);
    NN_TEST_CHECK(pool.freeList.head == ~u64{0});
    NN_TEST_CHECK(pool.Take() == nullptr);

    NN_TEST_CHECK(pool.recycled.Push(3));
    f.units[2].releaseJob.state = engine::Job::State_Done;
    NN_TEST_CHECK(pool.Take() == &f.units[2]);
    NN_TEST_CHECK(pool.freeList.head == ~u64{0} && entries[2] == 0 && pool.recycled.head == 1);

    // an entry past the list's capacity: cleared, no unit
    entries[3] = 0xffffffff;
    pool.freeList.head = 3;
    pool.capacity = 3;
    NN_TEST_CHECK(pool.Take() == nullptr && entries[3] == 0);
}

// The heap pool's free: an object of the pool destroyed, its entry first on the list (the old first its next); one
// outside the pool, or a pool without a list, left
void TestHeapPool() {
    ResetCounts();
    struct Object {
        u8 bytes[0x20];
    };
    Object objects[3] = {};
    u64 entries[3] = {};
    engine::res::HeapPool pool = {};
    pool.freeList.pEntries = entries;
    pool.freeList.head = engine::res::IndexList::None;
    pool.count = 3;
    pool.stride = sizeof(Object);
    pool.pObjects = objects[0].bytes;
    sead::Heap* pThird = reinterpret_cast<sead::Heap*>(&objects[2]);
    pool.Free(pThird);
    NN_TEST_CHECK(g_Destroys == 1 && g_pDestroyed == pThird);
    NN_TEST_CHECK(pool.freeList.head == ((u64{1} << 32) | 2) && static_cast<u32>(entries[2]) == engine::res::IndexList::None);
    pool.Free(reinterpret_cast<sead::Heap*>(&objects[0] + 3));
    NN_TEST_CHECK(g_Destroys == 1 && pool.freeList.head == ((u64{1} << 32) | 2));
    pool.freeList.pEntries = nullptr;
    pool.Free(reinterpret_cast<sead::Heap*>(&objects[0]));
    NN_TEST_CHECK(g_Destroys == 1);
}

// A pending load's ticket: waited for first; when the wait leaves no unit, status 0xf; Finalize waits again and lets
// the job go when it has a queue
void TestTicket() {
    ResetCounts();
    Fixture f;
    TestQueue runner;
    engine::JobQueue& queue = runner.queue;
    engine::PoolJob job{};
    runner.Push(job);
    {
        // the only waiter: the job (still queued) run and let go (no ticket of its own: only cut)
        Handle handle;
        Fixture::Hold(handle, f.units[3], 0);
        handle.ticket.pJob = &job;
        handle.ticket.pQueue = &queue;
        handle.Unload();
        NN_TEST_CHECK(g_JobRuns == 1 && g_pRunJob == &job && job.state == engine::Job::State_Done);
        NN_TEST_CHECK(handle.ticket.pJob == nullptr && handle.ticket.waiters == 0);
        NN_TEST_CHECK(g_QueueLocks == 5 && g_QueueUnlocks == 5);
        NN_TEST_CHECK(f.pMgr->freeUnits.tail == 1);
        NN_TEST_CHECK(f.cells[0].value == 4);
        handle.Finalize();   // its job gone: nothing more
        NN_TEST_CHECK(g_JobRuns == 1);
    }

    // another waiter counted: the wait keeps the job; Finalize waits again and its release lets the job go
    ResetCounts();
    {
        Handle handle;
        handle.ticket.pJob = &job;
        handle.ticket.pQueue = &queue;
        handle.ticket.waiters = 1;
        handle.ticket.Wait();
        NN_TEST_CHECK(handle.ticket.pJob == &job && handle.ticket.waiters == 1);
        handle.Finalize();
        NN_TEST_CHECK(g_JobRuns == 0 && handle.ticket.pJob == nullptr && handle.ticket.waiters == 0);
        NN_TEST_CHECK(g_QueueLocks == g_QueueUnlocks);
    }

    ResetCounts();
    Handle cleared;
    Fixture::Hold(cleared, f.units[1], 0);
    cleared.ticket.pJob = &job;
    cleared.ticket.pQueue = &queue;
    runner.Push(job);
    g_pWaitHandle = &cleared;   // the job's run takes the unit away
    cleared.Unload();
    NN_TEST_CHECK(cleared.status == Handle::Status_NoUnit);
    NN_TEST_CHECK(f.pMgr->freeUnits.tail == 1);

    // no queue: neither waited nor let go
    ResetCounts();
    Handle noQueue;
    noQueue.ticket.pJob = &job;
    noQueue.Finalize();
    NN_TEST_CHECK(g_JobRuns == 0 && g_QueueLocks == 0 && noQueue.ticket.pJob == &job);
    noQueue.ticket.pJob = nullptr;

    // a settled ticket's job goes back on its pool's other list, the pool signalled; a pending one's is only cut
    engine::JobPool pool{};
    pool.side = 1;
    constexpr s32 kLinkOffset = kPoolLink;
    pool.lists[0].init(kLinkOffset);
    pool.lists[1].init(kLinkOffset);
    nn::os::InitializeLightEvent(&pool.returnedEvent, false, nn::os::EventClearMode_ManualClear);
    engine::JobTicket ticket{};
    job.pPool = &pool;
    job.pTicket = &ticket;
    ticket.state = engine::JobTicket::State_Pending;
    job.Release();
    NN_TEST_CHECK(job.pTicket == nullptr && pool.lists[0].size() == 0 && !nn::os::TryWaitLightEvent(&pool.returnedEvent));
    for (const s32 state : {engine::JobTicket::State_Done, engine::JobTicket::State_Failed}) {
        job.pTicket = &ticket;
        ticket.state = state;
        pool.lists[0].init(kLinkOffset);
        job.Release();
        NN_TEST_CHECK(job.pTicket == nullptr && pool.lists[0].size() == 1 && *pool.lists[0].begin() == &job);
        NN_TEST_CHECK(pool.lists[1].size() == 0 && nn::os::TryWaitLightEvent(&pool.returnedEvent));
        nn::os::ClearLightEvent(&pool.returnedEvent);
    }

    // WaitDone: waits on the job's event, then lets it go as Release does; true
    ResetCounts();
    nn::os::InitializeLightEvent(&job.doneEvent, true, nn::os::EventClearMode_ManualClear);
    job.pTicket = &ticket;
    ticket.state = engine::JobTicket::State_Done;
    ticket.pJob = &job;
    ticket.pQueue = &queue;
    pool.lists[0].init(kLinkOffset);
    NN_TEST_CHECK(ticket.WaitDone());
    NN_TEST_CHECK(ticket.pJob == nullptr && job.pTicket == nullptr && pool.lists[0].size() == 1 && g_JobRuns == 0);
    NN_TEST_CHECK(ticket.WaitDone() && g_QueueLocks == 3 && g_QueueUnlocks == 3);   // (no job: nothing)
}

// WaitJob: a queued job taken off its slot and the queue and run here, its listener told, its event signalled, the
// queue signalled; the queue's first job moves the threads' level and wakes them; a settled job is not run again
void TestWaitJob() {
    ResetCounts();
    TestQueue runner;
    engine::Job first{};
    engine::Job second{};
    runner.Push(first);
    runner.Push(second);
    first.flags = engine::Job::Flag_Signals | engine::Job::Flag_Waited;
    nn::os::InitializeLightEvent(&first.doneEvent, false, nn::os::EventClearMode_ManualClear);
    s32 listener = 0;
    first.pRunListener = &listener;
    first.tag = 0x55;
    engine::WaitJob(second);
    NN_TEST_CHECK(g_JobRuns == 1 && g_pRunJob == &second && second.state == engine::Job::State_Done);
    NN_TEST_CHECK((second.flags & engine::Job::Flag_Ran) != 0 && g_pToldListener == nullptr);
    NN_TEST_CHECK(runner.queue.queued.size() == 1 && runner.slot.pHead == &first);
    NN_TEST_CHECK(g_QueueSignals == 1 && g_LevelMoves == 0 && g_QueueLocks == 2 && g_QueueUnlocks == 2);

    runner.queue.flags = engine::JobQueue::Flag_MovesLevel;
    runner.queue.level = 3;
    g_LevelMoved = true;
    engine::WaitJob(first);
    NN_TEST_CHECK(g_JobRuns == 2 && g_pRunJob == &first && runner.queue.queued.size() == 0 && runner.slot.pHead == nullptr);
    NN_TEST_CHECK(g_pToldListener == &listener && g_pToldJob == &first && g_ToldTag == 0x55 && first.pRunListener == nullptr);
    NN_TEST_CHECK(nn::os::TryWaitLightEvent(&first.doneEvent) && first.flags == (engine::Job::Flag_Signals | engine::Job::Flag_Ran));
    NN_TEST_CHECK(g_LevelMoves == 1 && g_LevelDirection == 2 && g_ThreadWakes == 1 && g_WokenLevel == 3);

    engine::WaitJob(first);   // settled
    first.state = engine::Job::State_Settling;
    engine::WaitJob(first);
    NN_TEST_CHECK(g_JobRuns == 2 && g_QueueLocks == 6 && g_QueueUnlocks == 6);
    engine::Job unqueued{};
    engine::WaitJob(unqueued);   // no queue
    NN_TEST_CHECK(g_QueueLocks == 6);
}

// No manager: the handle keeps its unit (the game's check of the manager pointer)
void TestNoManager() {
    ResetCounts();
    ResourceUnit unit = {};
    Handle handle;
    Fixture::Hold(handle, unit, 0);
    engine::res::s_pResourceMgr = nullptr;
    handle.Unload();
    NN_TEST_CHECK(handle.pUnit == &unit);
    NN_TEST_CHECK(unit.users == 0);
    NN_TEST_CHECK((handle.flags & Handle::StateMask) == Handle::State_Released);
    handle.pUnit = nullptr;
}

// The unit settles: busy states wait, 6 settles, a reading unit waits for others than the loaders, the second state
// for a unit that has one; a pending ticket comes first
void TestSettled() {
    ResetCounts();
    Fixture f;
    ResourceUnit& unit = f.units[0];
    Handle handle;
    Fixture::Hold(handle, unit, 1);
    unit.status = ResourceUnit::Status_Read;
    NN_TEST_CHECK(handle.IsLoadDone());
    unit.loadJob.state = 2;
    NN_TEST_CHECK(!handle.IsLoadDone());
    unit.loadJob.state = engine::Job::State_Settling;
    NN_TEST_CHECK(handle.IsLoadDone());
    unit.loadJob.state = 0;
    unit.status = ResourceUnit::Status_Reading;
    NN_TEST_CHECK(!handle.IsLoadDone());
    unit.loadJob.state = engine::Job::State_Done;
    NN_TEST_CHECK(handle.IsLoadDone());
    unit.loadJob.state = 0;
    // a loader thread does not wait for the reading
    nn::os::SetTlsValue(nn::os::TlsSlot{0}, 0x1800);
    NN_TEST_CHECK(handle.IsLoadDone());
    unit.loadJob.state = 3;
    NN_TEST_CHECK(!handle.IsLoadDone());
    nn::os::SetTlsValue(nn::os::TlsSlot{0}, 0x2001);
    unit.loadJob.state = 0;
    NN_TEST_CHECK(!handle.IsLoadDone());
    // the second state instead of the status
    unit.flags04 = ResourceUnit::Flag04_SecondState;
    unit.secondJob.state = 2;
    NN_TEST_CHECK(!handle.IsLoadDone());
    unit.secondJob.state = engine::Job::State_Settling;
    NN_TEST_CHECK(handle.IsLoadDone());
    // a final handle is not done again; the ticket's pending job comes first
    handle.flags |= Handle::Flag_Done;
    NN_TEST_CHECK(!handle.IsLoadDone());
    handle.flags &= static_cast<u8>(~Handle::Flag_Done);
    engine::PoolJob job{};
    handle.ticket.pJob = &job;
    handle.ticket.state = engine::res::ResourceTicket::State_Pending;
    NN_TEST_CHECK(!handle.IsLoadDone());
    NN_TEST_CHECK(!handle.IsFailed());
    handle.ticket = {};
    handle.pUnit = nullptr;
}

// Failed: the unit's 9, 12, 15 or the handle's 5..15; ready: a final handle with a ready unit, or a read one with its
// resource (set up when it needs to be)
void TestFailedAndReady() {
    ResetCounts();
    Fixture f;
    ResourceUnit& unit = f.units[1];
    Handle handle;
    Fixture::Hold(handle, unit, 1);
    for (s32 s = 0; s < 0x12; ++s) {
        unit.status = s;
        NN_TEST_CHECK(handle.IsFailed() == (s == 9 || s == 12 || s == 15));
    }
    unit.status = ResourceUnit::Status_Ready;
    for (s32 s = 0; s < 0x12; ++s) {
        handle.status = s;
        NN_TEST_CHECK(handle.IsFailed() == (s >= 5 && s <= 15));
    }
    handle.status = 0;
    NN_TEST_CHECK(!handle.IsReady());   // not final
    handle.flags |= Handle::Flag_Done;
    NN_TEST_CHECK(handle.IsReady());
    unit.status = ResourceUnit::Status_Read;
    NN_TEST_CHECK(!handle.IsReady());   // no resource
    s32 resource = 0;
    unit.pResource = &resource;
    NN_TEST_CHECK(handle.IsReady());
    unit.flags0c = ResourceUnit::Flag0c_NeedsSetUp;
    unit.flags04 = ResourceUnit::Flag04_SetUp;
    NN_TEST_CHECK(!handle.IsReady());
    unit.flags04 = 0;
    NN_TEST_CHECK(handle.IsReady());
    unit.status = 13;
    NN_TEST_CHECK(!handle.IsReady());
    handle.flags = 1;   // not requested
    NN_TEST_CHECK(!handle.IsReady());
    NN_TEST_CHECK(!handle.IsFailed());
    handle.pUnit = nullptr;
}

// Update: a ready unit; a read one finished; failures reported and unloaded; a quiet kind not reported
void TestUpdate() {
    sead::Heap* const pHeap = reinterpret_cast<sead::Heap*>(uintptr_t{0x40});
    {
        ResetCounts();
        Fixture f;
        Handle handle;
        Fixture::Hold(handle, f.units[0], 1);
        handle.status = 4;
        f.units[0].status = ResourceUnit::Status_Ready;
        NN_TEST_CHECK(handle.Update());
        NN_TEST_CHECK(handle.status == 1);
        NN_TEST_CHECK((handle.flags & Handle::Flag_Done) != 0);
        NN_TEST_CHECK(g_Reports == 0);   // (1 is not reported)
        NN_TEST_CHECK(handle.pUnit == &f.units[0]);
        f.units[0].status = 12;
        NN_TEST_CHECK(handle.Update());   // final: nothing more
        NN_TEST_CHECK(handle.status == 1 && g_Reports == 0);
        handle.pUnit = nullptr;
    }
    {
        ResetCounts();
        Fixture f;
        Handle handle;
        Fixture::Hold(handle, f.units[0], 1);
        handle.status = 2;
        // a read binary resource that needs setting up: made with the heap, set up, its count marked
        engine::res::BinaryResource binary = {};
        f.units[0].pResource = &binary;
        f.units[0].flags0c = ResourceUnit::Flag0c_NeedsSetUp | ResourceUnit::Flag0c_Uncounted;
        f.units[0].flags04 = ResourceUnit::Flag04_SetUp;
        g_pBinary = &binary;
        f.units[0].status = ResourceUnit::Status_Read;
        NN_TEST_CHECK(handle.Update(pHeap));
        NN_TEST_CHECK(g_Creates == 1 && g_pCreateHeap == pHeap && g_SetUps == 1 && g_pSetUpHeap == pHeap);
        NN_TEST_CHECK(binary.pHeap == nullptr && f.units[0].status == ResourceUnit::Status_Ready);
        NN_TEST_CHECK((f.units[0].flags0c & ResourceUnit::Flag0c_Counted) != 0 && f.units[0].finishers == 1);
        NN_TEST_CHECK(handle.status == 2 && handle.pUnit == &f.units[0] && g_Reports == 0);
        f.units[0].status = ResourceUnit::Status_Reading;   // still reading: not settled
        handle.flags = 2;
        NN_TEST_CHECK(!handle.Update());
        handle.status = Handle::Status_None;               // nothing asked yet
        f.units[0].status = ResourceUnit::Status_Ready;
        NN_TEST_CHECK(!handle.Update());
        handle.pUnit = nullptr;
    }
    {
        // a unit that failed to be set up: 9, reported, unloaded
        ResetCounts();
        Fixture f;
        Handle handle;
        Fixture::Hold(handle, f.units[2], 0);
        handle.status = 2;
        f.units[2].status = 12;
        NN_TEST_CHECK(handle.Update());
        NN_TEST_CHECK(handle.status == Handle::Status_UnitFailed);
        NN_TEST_CHECK(g_Reports == 1 && g_LastReport == Handle::Status_UnitFailed);
        NN_TEST_CHECK(g_pLastPath == f.paths[2] && f.paths[2][7] == '\0');
        NN_TEST_CHECK(handle.pUnit == nullptr);
        NN_TEST_CHECK(f.cells[0].value == 3);
        NN_TEST_CHECK((handle.flags & Handle::StateMask) == Handle::State_Released);
        NN_TEST_CHECK((handle.flags & Handle::Flag_Done) != 0);
    }
    {
        // a unit that failed to load: the status from its flags (bit 10: 9); a quiet kind is not reported
        ResetCounts();
        Fixture f;
        Handle handle;
        Fixture::Hold(handle, f.units[1], 1);
        handle.kind = engine::res::LoadArg::Kind_Shared;
        handle.status = 2;
        f.units[1].status = 9;
        f.units[1].flags0c = (1u << 10) | (1u << 15);
        NN_TEST_CHECK(handle.Update());
        NN_TEST_CHECK(handle.status == 9);
        NN_TEST_CHECK(g_Reports == 0);
        NN_TEST_CHECK(handle.pUnit == nullptr && f.units[1].users == 0);
        NN_TEST_CHECK(f.pMgr->freeUnits.tail == 0);
    }
    {
        // the unit's load done (1) or the ticket failed: no unit (0xf)
        ResetCounts();
        Fixture f;
        Handle handle;
        Fixture::Hold(handle, f.units[3], 0);
        handle.status = 2;
        f.units[3].loadJob.state = engine::Job::State_Done;
        f.units[3].status = ResourceUnit::Status_Ready;
        NN_TEST_CHECK(handle.Update());
        NN_TEST_CHECK(handle.status == Handle::Status_NoUnit);
        NN_TEST_CHECK(g_LastReport == Handle::Status_NoUnit);
        NN_TEST_CHECK(f.cells[0].value == 4);
    }
}

// The report: 1..4 and 8 not; 7 marks the source once and the manager's failed kinds, reported unless quiet
void TestReport() {
    ResetCounts();
    Fixture f;
    engine::res::ResourceSourceInfo audio = {};
    audio.pName = "Audio/Bank";
    engine::res::ResourceSourceInfo sound = {};
    sound.pName = "Sound";
    engine::res::ResourceSourceInfo model = {};
    model.pName = "Audi";
    engine::res::ResourceSource source = {};
    source.flags = engine::res::ResourceSource::Flag_CountsKind;
    source.pInfo = &audio;
    Handle handle;
    Fixture::Hold(handle, f.units[0], 1);
    f.units[0].pSource = &source;
    for (s32 s : {1, 2, 3, 4, 8}) {
        handle.status = s;
        handle.ReportStatus();
    }
    NN_TEST_CHECK(g_Reports == 0);
    handle.status = 7;
    handle.ReportStatus();
    NN_TEST_CHECK(g_Reports == 1 && g_LastReport == 7);
    NN_TEST_CHECK(f.pMgr->failedKinds == ResourceMgr::Failed_Audio);
    NN_TEST_CHECK(source.hasFailed == 1);
    source.flags |= engine::res::ResourceSource::Flag_Quiet;
    source.pInfo = &sound;
    f.pMgr->failedKinds = 0;
    handle.ReportStatus();
    NN_TEST_CHECK(g_Reports == 1);
    NN_TEST_CHECK(f.pMgr->failedKinds == ResourceMgr::Failed_Audio);
    source.pInfo = &model;
    handle.ReportStatus();
    NN_TEST_CHECK(f.pMgr->failedKinds == (ResourceMgr::Failed_Audio | ResourceMgr::Failed_Other));
    // no unit: the path is "***"; another status is passed on as it is
    handle.pUnit = nullptr;
    handle.status = -1;
    handle.ReportStatus();
    NN_TEST_CHECK(g_Reports == 2 && g_LastReport == -1 && std::strcmp(g_pLastPath, "***") == 0);
    handle.status = 7;
    handle.ReportStatus();
    NN_TEST_CHECK(g_Reports == 3 && g_LastReport == 7);
}

// Load: the manager's request (no argument: kind 1), the resource once ready; a second load is busy (8) and ends the
// unit's path; a shared argument takes the other handle's unit (holders one more) and updates
void TestLoad() {
    ResetCounts();
    Fixture f;
    const sead::SafeString path("Model/A.bfres");
    s32 resource = 0;
    ResourceUnit& unit = f.units[0];
    unit.status = ResourceUnit::Status_Ready;
    unit.pResource = &resource;
    s32 status = -1;
    {
        Handle handle;
        handle.flags = 1 | Handle::Flag_Done;
        NN_TEST_CHECK(handle.Load(path, nullptr, &status) == nullptr);   // asked: no unit, reported and let go
        NN_TEST_CHECK(g_Requests == 1 && std::strcmp(g_pRequestPath, "Model/A.bfres") == 0 && !g_Job.isOwned);
        NN_TEST_CHECK(handle.flags == (Handle::State_Released | Handle::Flag_Done));
        NN_TEST_CHECK(handle.kind == engine::res::LoadArg::Kind_File);
        NN_TEST_CHECK(status == Handle::Status_NoUnit && g_LastReport == Handle::Status_NoUnit);
        NN_TEST_CHECK(g_ListenerRequests == 1 && g_pListenerPath == path.cstr());
        // asked again: busy, nothing asked of the manager
        handle.flags = Handle::Flag_Requested;
        handle.pUnit = &unit;
        NN_TEST_CHECK(handle.Load(path, nullptr, &status) == nullptr);
        NN_TEST_CHECK(status == Handle::Status_Busy && handle.status == Handle::Status_Busy);
        NN_TEST_CHECK(g_Requests == 1);
        NN_TEST_CHECK(f.paths[0][7] == '\0');
        handle.flags |= Handle::Flag_Done;
        NN_TEST_CHECK(handle.Load(path, nullptr, nullptr) == &resource);   // ready: the resource
        handle.pUnit = nullptr;
    }
    {
        // a request that gives a ready unit: the resource at once (the request updates the handle with the heap)
        ResetCounts();
        g_pRequestUnit = &unit;
        engine::res::OwnedLoadArg arg;
        arg.kind = engine::res::LoadArg::Kind_Owned;
        arg.pLabel = "Owned";
        arg.pHeap = reinterpret_cast<sead::Heap*>(uintptr_t{0x40});
        Handle handle;
        NN_TEST_CHECK(handle.Load(path, &arg, &status) == &resource);
        NN_TEST_CHECK(g_Job.isOwned && handle.kind == engine::res::LoadArg::Kind_Owned && status == 1);
        NN_TEST_CHECK(std::strcmp(g_pRequestPath, "Owned") == 0 && g_Request.settings.pHeap == arg.pHeap);
        handle.pUnit = nullptr;
    }
    {
        ResetCounts();
        Handle owner;
        Fixture::Hold(owner, unit, 1);
        unit.holders = 1;
        engine::res::SharedLoadArg arg;
        arg.kind = engine::res::LoadArg::Kind_Shared;
        arg.pShared = &owner;
        arg.pHeap = reinterpret_cast<sead::Heap*>(uintptr_t{0x80});
        unit.unk02 = 5;
        Handle handle;
        NN_TEST_CHECK(handle.Load(path, &arg, &status) == &resource);
        NN_TEST_CHECK(g_Requests == 0);
        NN_TEST_CHECK(handle.pUnit == &unit && unit.holders == 2 && unit.unk02 == 0);
        NN_TEST_CHECK(handle.kind == engine::res::LoadArg::Kind_Shared);
        NN_TEST_CHECK(status == 2 && (handle.flags & Handle::Flag_Done) != 0);
        // a shared argument whose handle has no unit: the manager's request, busy without a job
        Handle empty;
        arg.pShared = &empty;
        Handle other;
        other.Load(path, &arg, nullptr);
        NN_TEST_CHECK(g_Requests == 0 && other.kind == engine::res::LoadArg::Kind_Shared);
        NN_TEST_CHECK(other.status == Handle::Status_Busy);
        handle.pUnit = nullptr;
        owner.pUnit = nullptr;
    }
}

/// The handle a pack context or the manager's pack is: final with a ready unit
void MakeReady(Handle& handle, ResourceUnit& unit) {
    handle.flags = Handle::Flag_Requested | Handle::Flag_Done;
    handle.pUnit = &unit;
    unit.status = ResourceUnit::Status_Ready;
}

// FillRequest: a file argument copied whole, an owned one's heap, owner, label and priority; the label is the path when
// empty; a ready pack (the thread's, else the manager's while it has users, counted); a loader thread clears +0x1f; +0x21
// stays only on a listed thread
void TestFillRequest() {
    ResetCounts();
    Fixture f;
    ResourceMgr& mgr = *f.pMgr;
    const sead::SafeString path("Pack/B.pack");
    s32 other = 0;
    {
        engine::res::FileLoadArg arg;
        arg.priority = 3;
        arg.unk0a = 0;
        arg.pOwnerName = "Owner";
        arg.settings.unk24 = 7;
        arg.settings.unk38 = &other;   // no pack looked for
        arg.pLabel = "Label";
        engine::res::FileLoadArg request;
        ResourceMgr* pOwner = nullptr;
        mgr.FillRequest(request, &pOwner, path, &arg, false);
        NN_TEST_CHECK(request.priority == 3 && request.unk0a == 0 && std::strcmp(request.pOwnerName, "Owner") == 0);
        NN_TEST_CHECK(request.settings.unk24 == 7 && request.settings.unk38 == &other);
        NN_TEST_CHECK(std::strcmp(request.pLabel, "Label") == 0 && request.settings.pPack == nullptr && pOwner == nullptr);
        NN_TEST_CHECK(request.settings.unk1f == 1 && request.settings.unk21 == 0);   // (no list: +0x21 cleared)
        arg.pLabel = "";
        mgr.FillRequest(request, &pOwner, path, &arg, false);
        NN_TEST_CHECK(request.pLabel == path.cstr());
    }
    {
        // owned: heap, owner, label, priority; no pack
        engine::res::OwnedLoadArg arg;
        arg.kind = engine::res::LoadArg::Kind_Owned;
        arg.priority = 2;
        arg.pOwnerName = "O";
        arg.pLabel = "L";
        arg.pHeap = reinterpret_cast<sead::Heap*>(uintptr_t{0x50});
        Handle pack;
        MakeReady(pack, f.units[1]);
        g_pContexts[2] = &pack;
        engine::res::FileLoadArg request;
        ResourceMgr* pOwner = nullptr;
        mgr.FillRequest(request, &pOwner, path, &arg, false);
        NN_TEST_CHECK(request.kind == engine::res::LoadArg::Kind_File && request.priority == 2);
        NN_TEST_CHECK(request.settings.pHeap == arg.pHeap && std::strcmp(request.pLabel, "L") == 0);
        NN_TEST_CHECK(std::strcmp(request.pOwnerName, "O") == 0 && request.settings.pPack == nullptr);
        // no argument: the thread's ready pack
        engine::res::FileLoadArg fileRequest;
        mgr.FillRequest(fileRequest, &pOwner, path, nullptr, false);
        NN_TEST_CHECK(fileRequest.settings.pPack == &pack && pOwner == nullptr && fileRequest.pLabel == path.cstr());
        pack.pUnit = nullptr;
        g_pContexts[2] = nullptr;
    }
    {
        // the manager's pack: taken while it has users
        engine::res::FileLoadArg request;
        ResourceMgr* pOwner = nullptr;
        mgr.FillRequest(request, &pOwner, path, nullptr, false);
        NN_TEST_CHECK(pOwner == nullptr && request.settings.pPack == nullptr);
        mgr.packUsers = 1;
        mgr.FillRequest(request, &pOwner, path, nullptr, false);
        NN_TEST_CHECK(pOwner == &mgr && mgr.packUsers == 2 && request.settings.pPack == nullptr);   // not ready
        MakeReady(mgr.packHandle, f.units[2]);
        engine::res::FileLoadArg readyRequest;
        ResourceMgr* pReadyOwner = nullptr;
        mgr.FillRequest(readyRequest, &pReadyOwner, path, nullptr, false);
        NN_TEST_CHECK(pReadyOwner == &mgr && mgr.packUsers == 3 && readyRequest.settings.pPack == &mgr.packHandle);
        mgr.packHandle.pUnit = nullptr;
    }
    {
        // the threads: a loader clears +0x1f when asked to look; +0x21 stays on a listed thread
        const void* const threads[] = {reinterpret_cast<const void*>(uintptr_t{0x1800})};
        const engine::res::ThreadList list = {1, threads};
        mgr.pListedThreads = &list;
        mgr.checksListedThreads = 1;
        nn::os::SetTlsValue(nn::os::TlsSlot{0}, 0x1800);
        engine::res::FileLoadArg request;
        ResourceMgr* pOwner = nullptr;
        mgr.FillRequest(request, &pOwner, path, nullptr, false);
        NN_TEST_CHECK(request.settings.unk1f == 1 && request.settings.unk21 == 1);
        mgr.FillRequest(request, &pOwner, path, nullptr, true);
        NN_TEST_CHECK(request.settings.unk1f == 0 && request.settings.unk21 == 1);
        nn::os::SetTlsValue(nn::os::TlsSlot{0}, 0);
        engine::res::FileLoadArg unlisted;
        mgr.FillRequest(unlisted, &pOwner, path, nullptr, true);
        NN_TEST_CHECK(unlisted.settings.unk1f == 1 && unlisted.settings.unk21 == 0);
        mgr.pListedThreads = nullptr;
    }
}

// RequestLoad: a shared argument updates the handle and is busy; a hold that blocks makes it busy without a job; the
// job's description (priority 4 when raised or held, the main thread's own job, the ticket); a load that did not settle
// is let go (busy); the manager's pack let go by its last user
void TestRequestLoad() {
    const sead::SafeString path("Model/C.bfres");
    {
        ResetCounts();
        Fixture f;
        engine::res::SharedLoadArg arg;
        arg.kind = engine::res::LoadArg::Kind_Shared;
        Handle handle;
        NN_TEST_CHECK(f.pMgr->RequestLoad(handle, path, &arg) == Handle::Status_Busy);
        NN_TEST_CHECK(handle.status == Handle::Status_Busy && g_Requests == 0 && g_ListenerRequests == 0);
    }
    {
        ResetCounts();
        Fixture f;
        ResourceMgr& mgr = *f.pMgr;
        g_pRequestUnit = &f.units[0];
        f.units[0].status = ResourceUnit::Status_Ready;
        engine::res::FileLoadArg arg;
        arg.priority = 3;
        Handle handle;
        handle.flags = Handle::Flag_Requested;
        NN_TEST_CHECK(mgr.RequestLoad(handle, path, &arg) == 1);
        NN_TEST_CHECK(g_Requests == 1 && g_pSubmitPool == mgr.pJobPool && g_Submit.pTicket == &handle.ticket);
        NN_TEST_CHECK(g_Submit.pJob == nullptr && g_Job.priority == 3 && g_Job.pThread == mgr.pMainThread);
        NN_TEST_CHECK(g_Job.pGroup == mgr.loadJobGroup && std::strcmp(g_Job.pName, "Load(ForSync)") == 0);
        NN_TEST_CHECK(g_Job.isWaited == 1 && g_Job.signals == 1 && g_Job.pHandle == &handle && !g_Job.isOwned);
        NN_TEST_CHECK(g_ListenerRequests == 1 && (handle.flags & Handle::Flag_Done) != 0);
        // raised: priority 4; on the main thread: the manager's job
        PriorityContext raised = {};
        raised.depth = 1;
        g_pContexts[0] = &raised;
        nn::os::SetTlsValue(nn::os::TlsSlot{0}, 0x3000);
        handle.flags = Handle::Flag_Requested;
        mgr.RequestLoad(handle, path, &arg);
        NN_TEST_CHECK(g_Job.priority == 4 && g_Submit.pJob == mgr.pMainThreadJob);
        nn::os::SetTlsValue(nn::os::TlsSlot{0}, 0);
        g_pContexts[0] = nullptr;
        // held: priority 4; a hold that blocks: busy, no job, the handle updated
        HoldContext held = {};
        held.state = 1;
        g_pContexts[1] = &held;
        engine::JobThread threads[2] = {};   // the manager's threads: the second paused
        threads[1].flags = engine::JobThread::Flag_Paused;
        engine::JobThread* const pThreads[] = {&threads[0], &threads[1]};
        mgr.ppThreads = pThreads;
        mgr.threadCount = 1;
        handle.flags = Handle::Flag_Requested;
        mgr.RequestLoad(handle, path, &arg);
        NN_TEST_CHECK(g_Requests == 3 && g_Job.priority == 4);
        mgr.threadCount = 2;
        handle.flags = Handle::Flag_Requested;
        handle.status = 0;
        NN_TEST_CHECK(mgr.RequestLoad(handle, path, &arg) == Handle::Status_Busy);
        NN_TEST_CHECK(g_Requests == 3 && g_ListenerRequests == 3 && handle.status == Handle::Status_Busy);
        NN_TEST_CHECK((handle.flags & Handle::Flag_Done) != 0 && handle.pUnit == nullptr);   // busy ends it: let go
        g_pContexts[1] = nullptr;
        handle.pUnit = nullptr;
    }
    {
        // the load did not settle (its job busy) with status 2: let go, busy
        ResetCounts();
        Fixture f;
        ResourceUnit& unit = f.units[1];
        unit.loadJob.state = 3;
        unit.users = 1;
        g_pRequestUnit = &unit;
        g_RequestStatus = 2;
        Handle handle;
        handle.flags = Handle::Flag_Requested;
        NN_TEST_CHECK(f.pMgr->RequestLoad(handle, path, nullptr) == Handle::Status_Busy);
        NN_TEST_CHECK(handle.status == Handle::Status_Busy && handle.pUnit == nullptr && unit.users == 0);
        NN_TEST_CHECK((handle.flags & Handle::StateMask) == Handle::State_Released);
    }
    {
        // the manager's pack: its last user lets it go
        ResetCounts();
        Fixture f;
        ResourceMgr& mgr = *f.pMgr;
        MakeReady(mgr.packHandle, f.units[3]);
        f.units[3].users = 1;
        mgr.packUsers = 1;
        g_PackUsersAfterJob = 1;   // (the others let it go meanwhile)
        Handle handle;
        handle.flags = Handle::Flag_Requested;
        mgr.RequestLoad(handle, path, nullptr);
        NN_TEST_CHECK(mgr.packUsers == 0 && mgr.packHandle.pUnit == nullptr && f.units[3].users == 0);
        NN_TEST_CHECK(g_Request.settings.pPack == &mgr.packHandle);
    }
}

// A pool job's handle let go: on the main thread one holder less and, none left, the unit's release queued (its path
// ended); a holder left or the unit's own hold: not queued; elsewhere an "Unload(ForSync)" job for the main thread
void TestReleaseHandle() {
    ResetCounts();
    Fixture f;
    ResourceMgr& mgr = *f.pMgr;
    ResourceUnit& unit = f.units[2];
    engine::res::HandleJob job{};
    job.handle.flags = 0;   // not requested: nothing
    job.handle.pUnit = &unit;
    job.ReleaseHandle();
    NN_TEST_CHECK(job.handle.pUnit == &unit && g_HolderChanges == 0 && g_Requests == 0);

    nn::os::SetTlsValue(nn::os::TlsSlot{0}, 0x3000);   // the main thread
    Fixture::Hold(job.handle, unit, 0);
    job.ReleaseHandle();
    NN_TEST_CHECK((job.handle.flags & Handle::StateMask) == Handle::State_Released && job.handle.pUnit == nullptr);
    NN_TEST_CHECK(g_HolderChanges == 1 && g_HolderCount == -1 && g_UnitReleases == 1);
    NN_TEST_CHECK(g_pReleaseMgr == &mgr && g_pReleasedUnit == &unit && f.paths[2][7] == '\0' && g_Requests == 0);
    g_HoldersAfter = 1;   // a holder left
    Fixture::Hold(job.handle, unit, 0);
    job.ReleaseHandle();
    NN_TEST_CHECK(g_HolderChanges == 2 && g_UnitReleases == 1);
    g_HoldersAfter = 0;   // the unit's own hold
    unit.flags05 = ResourceUnit::Flag05_SelfHeld;
    Fixture::Hold(job.handle, unit, 0);
    job.ReleaseHandle();
    NN_TEST_CHECK(g_HolderChanges == 3 && g_UnitReleases == 1);
    unit.flags05 = 0;
    job.handle.flags = Handle::Flag_Requested;   // no unit: only marked
    job.handle.pUnit = nullptr;
    job.ReleaseHandle();
    NN_TEST_CHECK(g_HolderChanges == 3 && (job.handle.flags & Handle::StateMask) == Handle::State_Released);

    nn::os::SetTlsValue(nn::os::TlsSlot{0}, 0);   // another thread: a job
    Fixture::Hold(job.handle, unit, 0);
    job.ReleaseHandle();
    NN_TEST_CHECK(job.handle.pUnit == nullptr && g_HolderChanges == 3 && g_Requests == 1 && g_pSubmitPool == mgr.pJobPool);
    NN_TEST_CHECK(g_Submit.pJob == nullptr && g_Submit.pTicket == nullptr && g_Job.priority == 5 && g_Job.signals == 1);
    NN_TEST_CHECK(g_Job.isWaited == 1 && g_Job.pThread == mgr.pMainThread && g_Job.pQueue == nullptr);
    NN_TEST_CHECK(g_Job.pGroup == mgr.unloadGroup && g_Job.pDoneListener == mgr.unloadDoneListener && g_Job.pRunListener == nullptr);
    NN_TEST_CHECK(g_Job.tag == reinterpret_cast<u64>(&unit) && std::strcmp(g_Job.pName, "Unload(ForSync)") == 0);
    NN_TEST_CHECK(g_Job.pLabel == engine::pEmptyString && g_Job.pHandle == nullptr && g_Job.pRequest == nullptr && !g_Job.isOwned);
    NN_TEST_CHECK(g_Job.pVirtuals == engine::res::s_LoadJobArgVirtuals);
}

// The count ring drained: each unit with an allocator told, marked and counted; then the message's tag torn down, its
// answer given back
void TestDrainCountRing() {
    ResetCounts();
    Fixture f;
    ResourceMgr& mgr = *f.pMgr;
    engine::res::ResourceSource source = {};
    s32 allocator = 0;
    f.units[1].pSource = &source;
    f.units[1].pAllocator = &allocator;
    f.units[3].pSource = &source;   // no allocator: untouched
    g_AllocatorSize = 0x40;
    NN_TEST_CHECK(mgr.countUnits.Push(2) && mgr.countUnits.Push(4));
    engine::JobRunMessage::Info info = {0x1234, 3, 1};
    g_TeardownResult = false;
    NN_TEST_CHECK(!mgr.DrainCountRing(info));
    NN_TEST_CHECK(g_AllocatorSettles == 1 && g_pSettledAllocator == &allocator && f.paths[1][7] == '\0');
    NN_TEST_CHECK((f.units[1].flags0c & ResourceUnit::Flag0c_Counted) != 0 && source.countedSizes[0] == 0x40);
    NN_TEST_CHECK(f.units[3].flags0c == 0 && f.paths[3][7] == 'p' && g_Teardowns == 1 && g_TeardownTag == 0x1234);
    NN_TEST_CHECK(mgr.countUnits.Pop(nullptr, true) == 0);
    g_TeardownResult = true;
    NN_TEST_CHECK(mgr.DrainCountRing(info) && g_Teardowns == 2 && g_AllocatorSettles == 1);
}

// The free ring's units: their users (swapped out) handed to the holders; a unit no one holds (nor itself) has its path
// ended and its release queued to the global manager; an empty ring: nothing
void TestDrainFreeUnits() {
    ResetCounts();
    Fixture f;
    ResourceMgr& mgr = *f.pMgr;
    nn::os::InitializeMutex(&engine::res::s_UnitTreeMutex, true, 0);
    mgr.DrainFreeUnits();
    NN_TEST_CHECK(g_HolderChanges == 0);
    f.units[1].users = -1;
    NN_TEST_CHECK(mgr.freeUnits.Push(2));
    g_HoldersAfter = 1;
    mgr.DrainFreeUnits();
    NN_TEST_CHECK(g_HolderChanges == 1 && g_HolderCount == -1 && f.units[1].users == 0);
    NN_TEST_CHECK(g_UnitReleases == 0 && f.paths[1][7] == 'p');
    f.units[2].users = -1;
    f.units[3].users = 2;
    f.units[3].flags05 = ResourceUnit::Flag05_SelfHeld;
    NN_TEST_CHECK(mgr.freeUnits.Push(3) && mgr.freeUnits.Push(4));
    g_HoldersAfter = 0;
    mgr.DrainFreeUnits();
    NN_TEST_CHECK(g_HolderChanges == 3 && g_HolderCount == 2 && f.units[3].users == 0);
    NN_TEST_CHECK(g_UnitReleases == 1 && g_pReleasedUnit == &f.units[2] && g_pReleaseMgr == &mgr);
    NN_TEST_CHECK(f.paths[2][7] == '\0' && f.paths[3][7] == 'p');
    NN_TEST_CHECK(mgr.freeUnits.Pop(nullptr, true) == 0 && !nn::os::IsMutexLockedByCurrentThread(&engine::res::s_UnitTreeMutex));
}

// The "ClearCaches" job: the count ring drained, then the sources of the tag's name (any for an empty one; a source
// without a description is of every name) cleared, the quiet ones first, until one lets a unit go
void TestClearCaches() {
    struct TestSource {
        engine::res::ResourceSource source;
        sead::ListNode node;
    };
    ResetCounts();
    Fixture f;
    ResourceMgr& mgr = *f.pMgr;
    nn::os::InitializeMutex(&mgr.sourcesMutex, false, 0);
    mgr.sources.init(static_cast<s32>(offsetof(TestSource, node)));
    TestSource s[4] = {};
    engine::res::ResourceSourceInfo infos[4] = {};
    const char* const names[4] = {"Audio", "Model", "Audio", "Model"};
    for (s32 i = 0; i < 4; ++i) {
        infos[i].pName = names[i];
        s[i].source.pInfo = &infos[i];
        mgr.sources.pushBack(&s[i].source);
    }
    s[1].source.flags = engine::res::ResourceSource::Flag_Quiet;
    s[2].source.flags = engine::res::ResourceSource::Flag_Quiet;
    s[3].source.pInfo = nullptr;
    char audio[] = "Audio";   // the same bytes, another string
    engine::res::ClearCachesTag tag = {nullptr, 7, audio};
    engine::JobRunMessage::Info info = {reinterpret_cast<u64>(&tag)};
    engine::res::ResourceSource counted = {};
    s32 allocator = 0;
    f.units[0].pSource = &counted;
    f.units[0].pAllocator = &allocator;
    NN_TEST_CHECK(mgr.countUnits.Push(1));
    NN_TEST_CHECK(mgr.ClearCaches(info) && g_AllocatorSettles == 1 && mgr.countUnits.Pop(nullptr, true) == 0);
    NN_TEST_CHECK(g_CacheClears == 3 && g_ClearCount == 7 && g_pClearedSources[0] == &s[2].source);
    NN_TEST_CHECK(g_pClearedSources[1] == &s[0].source && g_pClearedSources[2] == &s[3].source);
    g_CacheClears = 0;
    g_pFreeingSource = &s[2].source;
    NN_TEST_CHECK(mgr.ClearCaches(info) && g_CacheClears == 1);
    g_CacheClears = 0;
    g_pFreeingSource = &s[3].source;
    tag.pName = "";
    NN_TEST_CHECK(mgr.ClearCaches(info) && g_CacheClears == 4 && g_pClearedSources[0] == &s[1].source);
    NN_TEST_CHECK(g_pClearedSources[1] == &s[2].source && g_pClearedSources[2] == &s[0].source && g_pClearedSources[3] == &s[3].source);
    NN_TEST_CHECK(!nn::os::IsMutexLockedByCurrentThread(&mgr.sourcesMutex));
}

// The unit table of a path: its first extension (after a dot, no space or slash in it) when the table has it, else a
// later dot's rest; the found index + 1, 0 when none
void TestFindUnitTableIndex() {
    Fixture f;
    ResourceMgr& mgr = *f.pMgr;
    const char* names[3] = {"bfres", "bntx", "sarc"};
    engine::res::ExtensionTable table = {};
    table.tableNames.mSize = 3;
    table.tableNames.mBuffer = names;
    mgr.pExtensions = &table;
    auto find = [&](const char* pPath) { return mgr.FindUnitTableIndex(&pPath); };
    NN_TEST_CHECK(find("") == 0 && find("noext") == 0 && find("file.") == 0);
    NN_TEST_CHECK(find("Model/Link.bfres") == 1 && find("tex.bntx") == 2 && find("a/b.sarc") == 3);
    NN_TEST_CHECK(find("x.zs") == 0 && find("x.bfres.zs") == 0 && find("x.zs.bfres") == 1);
    NN_TEST_CHECK(find("dir.name/file.sarc") == 3 && find("a.b c.bntx") == 2);
    table.tableNames.mSize = 1;
    NN_TEST_CHECK(find("x.bfres") == 1 && find("x.sarc") == 0);
    table.tableNames.mSize = 0;
    NN_TEST_CHECK(find("x.bfres") == 0);
}

/// A unit tree's check: in order by hash (above previous), each node's parent its own, no red node under a red one,
/// as many black nodes on every path; the black nodes' count on a path, -1 when broken (the nodes counted)
s32 CheckUnitTree(const sead::TreeNode* pNode, const sead::TreeNode* pParent, u32& previous, s32& count) {
    if (pNode == nullptr) return 1;
    if (pNode->GetParent() != pParent) return -1;
    if (!pNode->IsBlack() && pParent != nullptr && !pParent->IsBlack()) return -1;
    const s32 less = CheckUnitTree(pNode->pLess, pNode, previous, count);
    const u32 hash = static_cast<const engine::res::UnitTreeNode*>(pNode)->hash;
    if (less < 0 || hash <= previous) return -1;
    previous = hash;
    ++count;
    const s32 greater = CheckUnitTree(pNode->pGreater, pNode, previous, count);
    if (greater != less) return -1;
    return less + (pNode->IsBlack() ? 1 : 0);
}

// The units' tree's erase: any node (a leaf, one child, two: the next in order takes its place) unlinked, the tree
// still ordered and balanced, its count one less, the node's links and tree cleared
void TestEraseUnitNode() {
    constexpr s32 kNodes = 64;
    engine::res::UnitTree tree = {};
    engine::res::UnitTree* pTree = &tree;
    engine::res::UnitTreeNode nodes[kNodes] = {};
    for (s32 i = 0; i < kNodes; ++i) {
        engine::res::UnitTreeNode& node = nodes[(i * 37) % kNodes];
        node.hash = static_cast<u32>((i * 37) % kNodes) + 1;
        node.pKey = "unit";
        node.pTree = &tree;
        engine::res::InsertUnitNode(&tree.pRoot, &node, &pTree);
        tree.pRoot->SetBlack(true);
        ++tree.count;
    }
    u32 previous = 0;
    s32 count = 0;
    NN_TEST_CHECK(CheckUnitTree(tree.pRoot, nullptr, previous, count) > 0 && count == kNodes);
    bool isValid = true;
    for (s32 i = 0; i < kNodes; ++i) {
        engine::res::UnitTreeNode& node = nodes[(i * 23 + 5) % kNodes];
        engine::res::EraseUnitNode(&tree.pRoot, &node, &pTree);
        previous = 0;
        count = 0;
        if (CheckUnitTree(tree.pRoot, nullptr, previous, count) < 0) isValid = false;
        if (count != kNodes - 1 - i || tree.count != count) isValid = false;
        if (node.pTree != nullptr || node.pLess != nullptr || node.pGreater != nullptr) isValid = false;
    }
    NN_TEST_CHECK(isValid && tree.pRoot == nullptr && tree.count == 0);
}

// The calling thread's object of a table: the TLS slot's when cached, else the tree's node of the thread (cached when
// it has one); none for a thread not in the tree or a node without one
void TestThreadContextFind() {
    using engine::res::ThreadContextNode;
    engine::res::ThreadContextTable table = {nn::os::TlsSlot{1}, gsys::s_pThreadRegistry, {}, nullptr};
    nn::os::InitializeMutex(&table.mutex, false, 0);
    s32 contexts[3] = {};
    ThreadContextNode nodes[3] = {};
    for (s32 i = 0; i < 3; ++i) {
        nodes[i].thread = static_cast<uintptr_t>(0x1000 + 0x2000 * i);
        nodes[i].pContext = &contexts[i];
    }
    nodes[1].pLess = &nodes[0];
    nodes[1].pGreater = &nodes[2];
    table.pRoot = &nodes[1];
    nn::os::SetTlsValue(nn::os::TlsSlot{1}, 0);
    nn::os::SetTlsValue(nn::os::TlsSlot{0}, 0x5000);
    NN_TEST_CHECK(table.Find() == &contexts[2] && nn::os::GetTlsValue(nn::os::TlsSlot{1}) == reinterpret_cast<u64>(&contexts[2]));
    nodes[2].pContext = nullptr;   // cached: the slot's
    NN_TEST_CHECK(table.Find() == &contexts[2]);
    nn::os::SetTlsValue(nn::os::TlsSlot{1}, 0);
    NN_TEST_CHECK(table.Find() == nullptr && nn::os::GetTlsValue(nn::os::TlsSlot{1}) == 0);
    nn::os::SetTlsValue(nn::os::TlsSlot{0}, 0x2000);   // not in the tree
    NN_TEST_CHECK(table.Find() == nullptr);
    nn::os::SetTlsValue(nn::os::TlsSlot{0}, 0x1000);
    NN_TEST_CHECK(table.Find() == &contexts[0]);
    nn::os::SetTlsValue(nn::os::TlsSlot{0}, 0);
    nn::os::SetTlsValue(nn::os::TlsSlot{1}, 0);
    nn::os::FinalizeMutex(&table.mutex);
}

/// The thread's pack for the tests: the table's mock (GetThreadContext) and its TLS slot (ThreadContextTable::Find)
void SetThreadPack(Handle* pPack) {
    g_pContexts[2] = pPack;
    nn::os::SetTlsValue(nn::os::TlsSlot{1}, reinterpret_cast<u64>(pPack));
}

// The thread's pack replaced for a scope: a ready one kept in the scope (a shared load) and let go, the thread's pack
// a shared load of the given one; at the end the thread's let go, the kept one given back and unloaded. Without a
// ready pack nothing is kept, and the end only lets the thread's go
void TestThreadPackScope() {
    ResetCounts();
    Fixture f;
    ResourceMgr& mgr = *f.pMgr;
    g_PackTable.pRegistry = gsys::s_pThreadRegistry;
    nn::os::InitializeMutex(&g_PackTable.mutex, false, 0);
    Handle threadPack;
    MakeReady(threadPack, f.units[1]);
    Handle unitPack;
    MakeReady(unitPack, f.units[2]);
    SetThreadPack(&threadPack);
    {
        engine::res::ThreadPackScope scope;
        scope.Enter(&unitPack);
        NN_TEST_CHECK(scope.pMgr == &mgr && scope.saved.pUnit == &f.units[1] && scope.saved.kind == LoadArg::Kind_Shared);
        NN_TEST_CHECK(threadPack.pUnit == &f.units[2] && threadPack.kind == LoadArg::Kind_Shared);
        scope.Enter(&threadPack);   // held already: nothing
        NN_TEST_CHECK(threadPack.pUnit == &f.units[2] && scope.saved.pUnit == &f.units[1]);
        scope.Leave();
        NN_TEST_CHECK(scope.pMgr == nullptr && threadPack.pUnit == &f.units[1] && scope.saved.pUnit == nullptr);
        scope.Leave();   // not held: nothing
        NN_TEST_CHECK(threadPack.pUnit == &f.units[1]);
        threadPack.Unload();
        scope.saved.Finalize();
    }
    {
        Handle none;   // no ready pack: none kept
        SetThreadPack(&none);
        engine::res::ThreadPackScope scope;
        scope.Enter(&unitPack);
        NN_TEST_CHECK(scope.pMgr == &mgr && scope.saved.pUnit == nullptr && scope.saved.flags == 1);
        NN_TEST_CHECK(none.pUnit == &f.units[2]);
        scope.Leave();
        NN_TEST_CHECK(scope.pMgr == nullptr && none.pUnit == nullptr && scope.saved.flags == 1);
    }
    SetThreadPack(nullptr);
    unitPack.pUnit = nullptr;
    nn::os::FinalizeMutex(&g_PackTable.mutex);
}

// A unit made once: a later finisher waits and reads the status (12 and 15 failed); the first makes it. The second job
// makes it (no heap) under the unit's pack as the thread's, then lets the pack go
void TestMakeAndSecondJob() {
    ResetCounts();
    Fixture f;
    g_PackTable.pRegistry = gsys::s_pThreadRegistry;
    nn::os::InitializeMutex(&g_PackTable.mutex, false, 0);
    ResourceUnit& unit = f.units[0];
    unit.finishers = 1;
    unit.status = ResourceUnit::Status_SetUpFailed;
    NN_TEST_CHECK(!unit.Make(nullptr) && unit.finishers == 2 && f.paths[0][7] == '\0');
    unit.status = ResourceUnit::Status_MakeFailed;
    NN_TEST_CHECK(!unit.Make(nullptr));
    unit.status = ResourceUnit::Status_Ready;
    NN_TEST_CHECK(unit.Make(nullptr) && unit.finishers == 4);
    unit.finishers = 0;   // the first: made (no resource: failed)
    unit.status = ResourceUnit::Status_Read;
    NN_TEST_CHECK(!unit.Make(nullptr) && unit.status == ResourceUnit::Status_MakeFailed && unit.finishers == 1);

    Handle threadPack;
    MakeReady(threadPack, f.units[1]);
    SetThreadPack(&threadPack);
    ResourceUnit& second = f.units[3];
    MakeReady(second.packHandle, f.units[2]);
    second.pPackResource = reinterpret_cast<Resource*>(uintptr_t{0x70});
    second.status = ResourceUnit::Status_Read;
    engine::JobRunMessage::Info info = {reinterpret_cast<u64>(&second), 0, 0};
    NN_TEST_CHECK(engine::res::RunSecondJobOfTag(info));
    NN_TEST_CHECK(second.finishers == 1 && second.status == ResourceUnit::Status_MakeFailed && second.pPackResource == nullptr);
    NN_TEST_CHECK(second.packHandle.pUnit == nullptr && threadPack.pUnit == &f.units[1]);   // the thread's pack given back
    second.finishers = 1;   // without a pack resource: no scope
    NN_TEST_CHECK(second.RunSecondJob() && second.finishers == 2 && threadPack.pUnit == &f.units[1]);
    threadPack.Unload();
    SetThreadPack(nullptr);
    nn::os::FinalizeMutex(&g_PackTable.mutex);
}

// WaitLoad: a pending ticket waited; the unit's path ended; a loader thread runs the second job, the others wait for it
void TestWaitLoad() {
    ResetCounts();
    Fixture f;
    ResourceUnit& unit = f.units[0];
    Handle handle;
    NN_TEST_CHECK(handle.WaitLoad() && g_QueueLocks == 0);
    TestQueue runner;
    engine::JobQueue& queue = runner.queue;
    engine::PoolJob job{};
    job.pQueue = &queue;
    nn::os::InitializeLightEvent(&job.doneEvent, true, nn::os::EventClearMode_ManualClear);
    handle.ticket.pJob = &job;
    handle.ticket.pQueue = &queue;
    handle.ticket.state = engine::res::ResourceTicket::State_Pending;
    handle.pUnit = &unit;
    NN_TEST_CHECK(handle.WaitLoad());
    NN_TEST_CHECK(handle.ticket.pJob == nullptr && g_QueueLocks == 3 && g_JobRuns == 0 && f.paths[0][7] == '\0');
    handle.ticket.state = 0;
    nn::os::SetTlsValue(nn::os::TlsSlot{0}, 0x1800);
    runner.Push(unit.secondJob);   // a loader thread runs the second job
    NN_TEST_CHECK(handle.WaitLoad());
    NN_TEST_CHECK(g_QueueLocks == 5 && g_JobRuns == 1 && g_pRunJob == &unit.secondJob);
    nn::os::SetTlsValue(nn::os::TlsSlot{0}, 0);
    handle.pUnit = nullptr;
    handle.ticket.pJob = nullptr;
}

// FinishUnit: no unit (reported unless shared); a later finisher waits and takes the first's outcome (12 and 15 fail, 13
// does not); a resource that is not binary is done as it is; a failed make counts (or queues) the memory, lets its holder
// go and fails the handle (9, reported, unloaded); a failed set-up (15); the unit's own heap for its kinds
void TestFinishUnit() {
    sead::Heap* const pHeap = reinterpret_cast<sead::Heap*>(uintptr_t{0x40});
    sead::Heap* const pOwnHeap = reinterpret_cast<sead::Heap*>(uintptr_t{0x48});
    {
        ResetCounts();
        Fixture f;
        Handle handle;
        handle.status = 0x10;
        handle.FinishUnit(pHeap);
        NN_TEST_CHECK(g_Reports == 1 && g_LastReport == 0x10);
        handle.kind = engine::res::LoadArg::Kind_Shared;
        handle.FinishUnit(pHeap);
        NN_TEST_CHECK(g_Reports == 1);
    }
    {
        // a later finisher: the first's outcome
        ResetCounts();
        Fixture f;
        ResourceUnit& unit = f.units[0];
        unit.finishers = 1;
        unit.status = ResourceUnit::Status_SettingUp;
        Handle handle;
        Fixture::Hold(handle, unit, 1);
        handle.status = 4;
        handle.FinishUnit(pHeap);
        NN_TEST_CHECK(handle.status == 1 && handle.pUnit == &unit && unit.finishers == 2 && f.paths[0][7] == '\0');
        unit.status = ResourceUnit::Status_SetUpFailed;
        handle.status = 4;
        handle.FinishUnit(pHeap);
        NN_TEST_CHECK(handle.status == Handle::Status_UnitFailed && g_LastReport == Handle::Status_UnitFailed);
        NN_TEST_CHECK(handle.pUnit == nullptr && (handle.flags & Handle::StateMask) == Handle::State_Released);
    }
    {
        // the first finisher: a resource that is not binary is done as it is; none fails (12)
        ResetCounts();
        Fixture f;
        ResourceUnit& unit = f.units[0];
        unit.status = ResourceUnit::Status_Read;
        Handle handle;
        Fixture::Hold(handle, unit, 1);
        handle.FinishUnit(pHeap);   // no resource
        NN_TEST_CHECK(unit.status == ResourceUnit::Status_MakeFailed && handle.status == Handle::Status_UnitFailed);
        s32 plain = 0;
        unit.pResource = &plain;
        unit.status = ResourceUnit::Status_Read;
        unit.flags04 = ResourceUnit::Flag04_SetUp;
        unit.flags0c = ResourceUnit::Flag0c_NeedsSetUp;
        unit.finishers = 0;
        Handle other;
        Fixture::Hold(other, unit, 1);
        other.status = 4;
        other.FinishUnit(pHeap);
        NN_TEST_CHECK(unit.status == ResourceUnit::Status_Read && other.status == 1 && g_Creates == 0);
        other.pUnit = nullptr;
    }
    {
        // a failed make: queued for counting (CountLater), its holder let go, 12, the handle failed
        ResetCounts();
        Fixture f;
        ResourceUnit& unit = f.units[2];
        engine::res::BinaryResource binary = {};
        g_pBinary = &binary;
        g_CreateResult = false;
        unit.pResource = &binary;
        unit.status = ResourceUnit::Status_Read;
        unit.flags04 = ResourceUnit::Flag04_SetUp;
        unit.flags0c = ResourceUnit::Flag0c_NeedsSetUp | ResourceUnit::Flag0c_CountLater | ResourceUnit::Flag0c_Holds;
        unit.holders = 2;
        unit.kind = ResourceUnit::Kind_OwnHeapB;
        unit.pOwnHeap = pOwnHeap;
        Handle handle;
        Fixture::Hold(handle, unit, 1);
        handle.FinishUnit(pHeap);
        NN_TEST_CHECK(g_Creates == 1 && g_pCreateHeap == pOwnHeap && unit.status == ResourceUnit::Status_MakeFailed);
        NN_TEST_CHECK(f.countCells[0].value == 3 && unit.holders == 1 && (unit.flags0c & ResourceUnit::Flag0c_Holds) == 0);
        NN_TEST_CHECK(handle.status == Handle::Status_UnitFailed && handle.pUnit == nullptr);
    }
    {
        // a failed set-up: 15; its memory counted (the allocator's size, twice)
        ResetCounts();
        Fixture f;
        ResourceUnit& unit = f.units[1];
        engine::res::ResourceSource source = {};
        engine::res::BinaryResource binary = {};
        g_pBinary = &binary;
        g_SetUpResult = false;
        g_AllocatorSize = 0x3000;
        s32 allocator = 0;
        unit.pAllocator = &allocator;
        unit.pSource = &source;
        unit.pResource = &binary;
        unit.status = ResourceUnit::Status_Making;   // (made already: set up only)
        unit.flags04 = ResourceUnit::Flag04_SetUp;
        unit.flags0c = ResourceUnit::Flag0c_NeedsSetUp;
        Handle handle;
        Fixture::Hold(handle, unit, 1);
        handle.FinishUnit(pHeap);
        NN_TEST_CHECK(g_Creates == 0 && g_SetUps == 1 && unit.status == ResourceUnit::Status_SetUpFailed);
        NN_TEST_CHECK(source.countedSizes[0] == 0x3000 && source.countedSizes[1] == 0x3000);
        NN_TEST_CHECK((unit.flags0c & (ResourceUnit::Flag0c_CountedFirst | ResourceUnit::Flag0c_CountedSecond)) ==
                      (ResourceUnit::Flag0c_CountedFirst | ResourceUnit::Flag0c_CountedSecond));
        NN_TEST_CHECK(handle.status == Handle::Status_UnitFailed);
    }
}

// CountMemory: each count once, the second not for a unit marked (+2 bit 0); the owner's paged heap's block: a page's
// cells (a nibble a cell; none, or past the page: 0), else the tree's block; QueueCount: a unit of the array only
void TestCountMemory() {
    ResetCounts();
    Fixture f;
    ResourceUnit& unit = f.units[0];
    engine::res::ResourceSource source = {};
    unit.pSource = &source;
    unit.CountMemory();   // no allocator: 0, marked
    NN_TEST_CHECK(unit.flags0c == (ResourceUnit::Flag0c_CountedFirst | ResourceUnit::Flag0c_CountedSecond));
    s32 allocator = 0;
    unit.pAllocator = &allocator;
    g_AllocatorSize = 0x100;
    unit.flags0c = 0;
    unit.unk02 = 1;
    unit.CountMemory();
    NN_TEST_CHECK(source.countedSizes[0] == 0x100 && source.countedSizes[1] == 0);
    unit.CountMemory();
    NN_TEST_CHECK(source.countedSizes[0] == 0x100);

    // the paged heap
    auto* pPages = static_cast<u8*>(std::aligned_alloc(0x10000, 0x20000));
    std::memset(pPages, 0, 0x20000);
    const uintptr_t page = reinterpret_cast<uintptr_t>(pPages);
    auto pHeap = std::make_unique<engine::res::PagedHeap>();
    std::memset(pHeap.get(), 0, sizeof(engine::res::PagedHeap));
    pHeap->flags = engine::res::PagedHeap::Flag_Locked;
    g_pPagedHeap = pHeap.get();
    engine::res::ResourceOwner owner = {};
    owner.flags = engine::res::ResourceOwner::Flag_PagedHeap;
    unit.pOwner = &owner;
    pPages[0x14 + 1] = 0x20;   // cell 3 (the high nibble of byte 1): 2 cells
    unit.pAllocator = reinterpret_cast<void*>(page + 0x3000);
    NN_TEST_CHECK(unit.GetMemorySize() == 0x2000);
    unit.pAllocator = reinterpret_cast<void*>(page + 0x2000);   // cell 2: none
    NN_TEST_CHECK(unit.GetMemorySize() == 0);
    pPages[0x14 + 7] = 0x22;   // cells 14 and 15: 2 each
    unit.pAllocator = reinterpret_cast<void*>(page + 0xe000);
    NN_TEST_CHECK(unit.GetMemorySize() == 0x2000);
    unit.pAllocator = reinterpret_cast<void*>(page + 0xf000);   // past the page
    NN_TEST_CHECK(unit.GetMemorySize() == 0);
    // a page's start: the tree
    engine::res::PagedHeap::Block found = {};
    found.address = page;
    found.size = 0x50000;
    engine::res::PagedHeap::Block smaller = {};
    smaller.address = page - 0x10000;
    smaller.pRight = &found;
    engine::res::PagedHeap::Block larger = {};
    larger.address = page + 0x100000;
    larger.pLeft = &smaller;
    pHeap->pBlocks = &larger;
    unit.pAllocator = pPages;
    NN_TEST_CHECK(unit.GetMemorySize() == 0x50000);
    unit.flags0c = ResourceUnit::Flag0c_CountedFirst;
    unit.unk02 = 0;
    unit.CountMemory();
    NN_TEST_CHECK(source.countedSizes[0] == 0x100 && source.countedSizes[1] == 0x50000);
    std::free(pPages);

    // the count ring
    ResourceUnit outside = {};
    f.pMgr->QueueCount(outside);
    NN_TEST_CHECK(f.countCells[0].value == 0 && f.pMgr->countUnits.tail == 0);
    f.pMgr->QueueCount(f.units[3]);
    NN_TEST_CHECK(f.countCells[0].value == 4 && f.pMgr->countUnits.tail == 1);
}

// The units' tree: nodes linked by hash, then path (some hashes shared), in several orders; after each insert (and
// the caller's blackened root) the tree is ordered, its parents right, no red node has a red child and every path has
// as many black nodes; an equal path's node replaces the old one, which is cut out
struct TreeCheck {
    s32 nodes = 0;
    bool isValid = true;

    /// The black height below the node (0 for none), checking it and its children
    s32 Walk(const sead::TreeNode* pNode, const sead::TreeNode* pParent, const engine::res::UnitTreeNode* pLow,
             const engine::res::UnitTreeNode* pHigh) {
        if (pNode == nullptr) return 1;
        ++nodes;
        const auto* pUnit = static_cast<const engine::res::UnitTreeNode*>(pNode);
        const auto before = [](const engine::res::UnitTreeNode* a, const engine::res::UnitTreeNode* b) {
            return a->hash != b->hash ? a->hash < b->hash : std::strcmp(a->pKey, b->pKey) < 0;
        };
        if (pNode->GetParent() != pParent) isValid = false;
        if ((pLow != nullptr && !before(pLow, pUnit)) || (pHigh != nullptr && !before(pUnit, pHigh))) isValid = false;
        if (!pNode->IsBlack()) {
            for (const sead::TreeNode* pChild : {pNode->pLess, pNode->pGreater}) {
                if (pChild != nullptr && !pChild->IsBlack()) isValid = false;
            }
        }
        const s32 less = Walk(pNode->pLess, pNode, pLow, pUnit);
        const s32 greater = Walk(pNode->pGreater, pNode, pUnit, pHigh);
        if (less != greater) isValid = false;
        return less + (pNode->IsBlack() ? 1 : 0);
    }
};

void TestUnitTreeInsert() {
    constexpr s32 kNodes = 64;
    static char keys[kNodes][8];
    for (s32 i = 0; i < kNodes; ++i) std::snprintf(keys[i], sizeof(keys[i]), "k%03d", i);
    for (u32 seed = 1; seed <= 12; ++seed) {
        engine::res::UnitTreeNode nodes[kNodes] = {};
        engine::res::UnitTree tree = {};
        s32 order[kNodes];
        for (s32 i = 0; i < kNodes; ++i) order[i] = i;
        u32 random = seed;
        for (s32 i = kNodes - 1; i > 0; --i) {   // a seeded shuffle; seed 1 keeps the sorted order
            random = random * 1103515245u + 12345u;
            if (seed != 1) std::swap(order[i], order[(random >> 8) % static_cast<u32>(i + 1)]);
        }
        bool isValid = true;
        for (s32 i = 0; i < kNodes; ++i) {
            engine::res::UnitTreeNode& node = nodes[order[i]];
            node.hash = static_cast<u32>(order[i] % 5);   // shared hashes: the paths order them
            node.pKey = keys[order[i]];
            node.pTree = &tree;
            engine::res::UnitTree* pTree = &tree;
            ++tree.count;
            engine::res::InsertUnitNode(&tree.pRoot, &node, &pTree);
            tree.pRoot->parentAndBlack = 1;
            TreeCheck check;
            check.Walk(tree.pRoot, nullptr, nullptr, nullptr);
            isValid = isValid && check.isValid && check.nodes == i + 1;
        }
        NN_TEST_CHECK(isValid && tree.count == kNodes);

        // an equal path (another string) replaces its node in place
        char copy[8];
        std::strcpy(copy, keys[7]);
        engine::res::UnitTreeNode replacement = {};
        replacement.hash = 7 % 5;
        replacement.pKey = copy;
        replacement.pTree = &tree;
        engine::res::UnitTreeNode& old = nodes[7];
        const sead::TreeNode* pOldParent = old.GetParent();
        const bool wasBlack = old.IsBlack();
        engine::res::UnitTree* pTree = &tree;
        ++tree.count;
        engine::res::InsertUnitNode(&tree.pRoot, &replacement, &pTree);
        tree.pRoot->parentAndBlack = 1;
        TreeCheck check;
        check.Walk(tree.pRoot, nullptr, nullptr, nullptr);
        NN_TEST_CHECK(check.isValid && check.nodes == kNodes && tree.count == kNodes);
        NN_TEST_CHECK(old.pTree == nullptr && old.pLess == nullptr && old.pGreater == nullptr);
        NN_TEST_CHECK(replacement.GetParent() == pOldParent && (replacement.IsBlack() == wasBlack || pOldParent == nullptr));
        // the same node again: nothing changes
        ++tree.count;
        engine::res::InsertUnitNode(&tree.pRoot, &replacement, &pTree);
        NN_TEST_CHECK(tree.count == kNodes + 1);
    }

    // an empty tree takes the node as its root, as it is
    engine::res::UnitTree tree = {};
    engine::res::UnitTreeNode node = {};
    engine::res::UnitTree* pTree = &tree;
    engine::res::InsertUnitNode(&tree.pRoot, &node, &pTree);
    NN_TEST_CHECK(tree.pRoot == &node && tree.count == 0);
}

// The extensions: the pack's group's entry first, else the default group's; a pack without the extension, an unknown
// pack or no pack name looks in the default group; none: null
void TestFindExtension() {
    engine::res::ExtensionEntry defaults[5] = {};
    const char* const defaultNames[5] = {"bars", "bfres", "bntx", "sarc", "zs"};
    for (s32 i = 0; i < 5; ++i) {
        defaults[i].name.copy(defaultNames[i]);
        defaults[i].unk20 = i + 1;
    }
    engine::res::ExtensionEntry packEntries[2] = {};
    packEntries[0].name.copy("bfres");
    packEntries[0].unk20 = 9;
    packEntries[1].name.copy("byml");
    packEntries[1].unk20 = 8;
    engine::res::ExtensionGroup groups[3] = {};
    groups[0].name.copy("Alpha");
    groups[1].name.copy("Pack1");
    groups[1].entries.setBuffer(2, packEntries);
    groups[2].name.copy("Zeta");
    engine::res::ExtensionGroup defaultGroup = {};
    defaultGroup.entries.setBuffer(5, defaults);
    engine::res::ExtensionTable table = {};
    table.groups.setBuffer(3, groups);
    table.pDefault = &defaultGroup;

    const auto find = [&table](const char* pPack, const char* pExtension) {
        const sead::SafeString pack(pPack);
        const sead::SafeString extension(pExtension);
        const engine::res::ExtensionEntry* pEntry = engine::res::FindExtension(&table, &pack, &extension);
        return pEntry != nullptr ? pEntry->unk20 : -1;
    };
    NN_TEST_CHECK(find("Pack1", "bfres") == 9 && find("Pack1", "byml") == 8);
    NN_TEST_CHECK(find("Pack1", "sarc") == 4);   // not the pack's: the default group's
    NN_TEST_CHECK(find("Alpha", "bntx") == 3 && find("Other", "bars") == 1 && find("", "zs") == 5);
    for (s32 i = 0; i < 5; ++i) NN_TEST_CHECK(find("Zeta", defaultNames[i]) == i + 1);
    NN_TEST_CHECK(find("Pack1", "txt") == -1 && find("", "") == -1 && find("", "bfresx") == -1);
    NN_TEST_CHECK(find("", "a-very-long-extension") == -1);   // cut to 15 characters: still none
    table.pDefault = nullptr;
    NN_TEST_CHECK(find("Pack1", "bfres") == 9 && find("Pack1", "sarc") == -1);
}

// A registered factory: its class's bytes (the extension at +0x40), whether it is of the resource factory class
struct FakeFactory {
    alignas(8) u8 bytes[0x88] = {};
    char name[16] = {};
    bool isResource = true;

    engine::res::ResourceFactory& Get() { return *reinterpret_cast<engine::res::ResourceFactory*>(bytes); }
    void Set(const char* pName, u32 unk7c, s32 alignment, u8 noSetUp) {
        new (&Get().name) sead::BufferedSafeString(name, sizeof(name));
        Get().name.copy(pName);
        name[sizeof(name) - 1] = 'x';   // the table ends it in its buffer itself
        Get().unk7c = unk7c;
        Get().alignment = alignment;
        Get().unk84 = 3;
        Get().unk85 = 4;
        Get().noSetUp = noSetUp;
    }
};

// A table of the registry's factories: the pool, the entries' and the indexes' buffers
struct FactoryFixture {
    static constexpr s32 cEntries = 8;
    engine::res::FactoryEntry pool[cEntries] = {};
    engine::res::FactoryEntry* entries[cEntries] = {};
    engine::res::FactoryHashEntry hashes[cEntries] = {};
    engine::res::FactoryNameEntry names[4];
    engine::res::FactoryRegistryNode nodes[cEntries] = {};
    engine::res::FactoryRegistry registry = {};
    engine::res::FactoryTable table = {};

    explicit FactoryFixture(s32 capacity) {
        for (s32 i = 0; i < cEntries; ++i) *reinterpret_cast<engine::res::FactoryEntry**>(&pool[i]) = i + 1 < cEntries ? &pool[i + 1] : nullptr;
        table.pFreeEntries = &pool[0];
        table.entryCapacity = capacity;
        table.ppEntries = entries;
        table.hashes.setBuffer(cEntries, hashes);
        table.names.setBuffer(4, names);
        table.pRegistry = &registry;
        registry.list.prev = registry.list.next = &registry.list;
    }
    void Register(s32 i, const void* pFactory) {
        nodes[i].pFactory = pFactory;
        nodes[i].node.prev = registry.list.prev;
        nodes[i].node.next = &registry.list;
        registry.list.prev->next = &nodes[i].node;
        registry.list.prev = &nodes[i].node;
    }
    const engine::res::FactoryEntry* Find(const char* pPath) {
        const sead::SafeString path(pPath);
        return engine::res::FindFactory(&table, &path);
    }
};

// The table rebuilt from the registry: an entry each (the pool's, while the capacity lasts; a replaced factory's
// replacement; another class's the defaults), the hashes sorted, a hash's later names in the names' index; a path's
// entry by its extensions, the later dots', else no extension's
void TestFactories() {
    // two extensions of one hash: the second is found by its name
    NN_TEST_CHECK(nn::util::CalculateMurmur3Hash32("e104b", 0) == nn::util::CalculateMurmur3Hash32("e11w2", 0));
    static FakeFactory factories[7];
    const char* const extensions[7] = {"bfres", "sarc", "zs", "e104b", "e11w2", "", "pack"};
    for (s32 i = 0; i < 7; ++i) factories[i].Set(extensions[i], 0x10 + i, 0x100 << i, i == 1);
    factories[2].isResource = false;
    static FakeFactory replacement;
    replacement.Set("pack", 0x40, 0x1000, 1);

    FactoryFixture f(7);
    for (s32 i = 0; i < 7; ++i) f.Register(i, &factories[i]);
    f.table.pReplacedFactory = &factories[6];
    f.table.pReplacement = &replacement;
    f.table.lastHash = 1;
    f.table.pLastEntry = &f.pool[7];
    engine::res::RebuildFactories(&f.table);
    NN_TEST_CHECK(f.table.entryCount == 7 && f.table.lastHash == ~u32{0} && f.table.pLastEntry == nullptr);
    NN_TEST_CHECK(f.table.hashCount == 6 && f.table.nameCount == 1);
    for (s32 i = 0; i + 1 < 6; ++i) NN_TEST_CHECK(f.hashes[i].hash < f.hashes[i + 1].hash);
    for (s32 i = 0; i < 6; ++i) NN_TEST_CHECK(f.hashes[i].isCollided == (f.hashes[i].index == 3 ? 1 : 0));
    NN_TEST_CHECK(std::strcmp(f.names[0].name.cstr(), "e11w2") == 0 && f.names[0].index == 4);
    for (s32 i = 0; i < 7; ++i) NN_TEST_CHECK(f.entries[i] == &f.pool[i]);
    const engine::res::FactoryEntry& bfres = *f.entries[0];
    NN_TEST_CHECK(bfres.pFactory == &factories[0] && bfres.unk08 == 0x10 && bfres.alignment == 0x100);
    NN_TEST_CHECK(bfres.unk10 == 3 && bfres.unk11 == 4 && bfres.noSetUp == 0 && f.entries[1]->noSetUp == 1);
    const engine::res::FactoryEntry& zs = *f.entries[2];   // not a resource factory: the defaults
    NN_TEST_CHECK(zs.pFactory == &factories[2] && zs.unk08 == 8 && zs.alignment == 0 && zs.unk10 == 2 && zs.unk11 == 0);
    NN_TEST_CHECK(f.entries[6]->pFactory == &replacement && f.entries[6]->alignment == 0x1000);

    NN_TEST_CHECK(f.Find("Model/Link.bfres") == f.entries[0]);
    NN_TEST_CHECK(f.table.lastHash == nn::util::CalculateMurmur3Hash32("bfres", 0) && f.table.pLastEntry == f.entries[0]);
    NN_TEST_CHECK(f.Find("Pack/Title.pack") == f.entries[6]);
    NN_TEST_CHECK(f.Find("Model/Link.bfres.zs") == f.entries[2]);   // "bfres.zs" is none: the later dot's "zs"
    NN_TEST_CHECK(f.Find("Pack.d/Title.sarc") == f.entries[1]);     // "d/Title.sarc" holds a slash: not one
    NN_TEST_CHECK(f.Find("a.b c.sarc") == f.entries[1]);
    NN_TEST_CHECK(f.Find("x.e11w2") == f.entries[4]);
    NN_TEST_CHECK(f.table.pLastEntry == f.entries[1]);   // a name's entry is not cached
    NN_TEST_CHECK(f.Find("x.e104b") == f.entries[3] && f.table.pLastEntry == f.entries[3]);
    NN_TEST_CHECK(f.Find("x.e11w2") == f.entries[3]);    // as the engine: the cache is by hash alone
    NN_TEST_CHECK(f.Find("Makefile") == f.entries[5] && f.Find("Map.d/x") == f.entries[5]);
    NN_TEST_CHECK(f.Find("Model/Link.txt") == f.entries[5] && f.Find("trailing.") == f.entries[5]);

    // rebuilt again: the same entries from the pool; a capacity of 3: the first three, the rest of the paths none
    engine::res::RebuildFactories(&f.table);
    NN_TEST_CHECK(f.table.entryCount == 7 && f.table.hashCount == 6 && f.table.nameCount == 1);
    NN_TEST_CHECK(f.Find("x.e11w2")->pFactory == &factories[4]);
    f.table.entryCapacity = 3;
    engine::res::RebuildFactories(&f.table);
    NN_TEST_CHECK(f.table.entryCount == 3 && f.table.hashCount == 3 && f.table.nameCount == 0);
    NN_TEST_CHECK(f.Find("a.sarc") == f.entries[1] && f.Find("a.e104b") == nullptr && f.Find("Makefile") == nullptr);

    // the names' index heap-sorted up to the last
    FactoryFixture s(1);
    const char* const unsorted[4] = {"delta", "alpha", "charlie", "bravo"};
    for (s32 i = 0; i < 4; ++i) {
        s.names[i].name.copy(unsorted[i]);
        s.names[i].index = static_cast<u8>(i);
    }
    engine::res::SortFactoryNames(s.table.names, 3);
    const char* const sorted[4] = {"alpha", "bravo", "charlie", "delta"};
    const u8 indexes[4] = {1, 3, 2, 0};
    for (s32 i = 0; i < 4; ++i) NN_TEST_CHECK(std::strcmp(s.names[i].name.cstr(), sorted[i]) == 0 && s.names[i].index == indexes[i]);
    engine::res::SortFactoryNames(s.table.names, 4);   // past the buffer: unsorted
    engine::res::SortFactoryNames(s.table.names, 0);
    NN_TEST_CHECK(std::strcmp(s.names[0].name.cstr(), "alpha") == 0);
}

}  // namespace

engine::res::ResourceMgr* engine::res::s_pResourceMgr = nullptr;
static engine::res::ResourceListener s_TestListener;
engine::res::ResourceListener* engine::res::s_pResourceListener = &s_TestListener;

namespace engine {
void WaitForChange(std::atomic_ref<u64>, u64&, u64) {}
void WakeWaiters(std::atomic_ref<u64>, u64&) { ++g_Wakes; }
}  // namespace engine
namespace engine::res {
const ResourceFactory* CastFactory(const void* pFactory) {
    const auto* pFake = static_cast<const FakeFactory*>(pFactory);
    return pFake->isResource ? reinterpret_cast<const ResourceFactory*>(pFake->bytes) : nullptr;
}
void* GetThreadContext(ThreadContextTable* pTable) {
    for (s32 i = 0; i < 3; ++i) {
        if (pTable == g_pTables[i]) return g_pContexts[i];
    }
    NN_TEST_CHECK(false);
    return nullptr;
}
void ResourceListener::OnRequest(const sead::SafeString& path, const FileLoadArg&) {
    ++g_ListenerRequests;
    g_pListenerPath = path.cstr();
}
void DestroyPoolObject(sead::Heap* pObject) {
    ++g_Destroys;
    g_pDestroyed = pObject;
}
BinaryResource* CastBinaryResource(Resource* pResource) {
    return g_pBinary != nullptr && pResource == g_pBinary ? g_pBinary : nullptr;
}
PagedHeap* CastPagedHeap(void*) { return g_pPagedHeap; }
u64 GetAllocatorSize(void*) { return g_AllocatorSize; }
bool Resource::SetUp() {
    ++g_SetUps;
    g_pSetUpHeap = pHeap;
    return g_SetUpResult;
}
bool BinaryResource::Create(void* pFileData, u32 fileSize, void*) {
    ++g_Creates;
    g_pCreateHeap = pHeap;
    NN_TEST_CHECK(pFileData == pData && fileSize == size);
    return g_CreateResult;
}
void ResourceListener::OnStatus(s32 status, const char* const* ppPath, s32) {
    ++g_Reports;
    g_LastReport = status;
    g_pLastPath = *ppPath;
}
}  // namespace engine::res
// the job queue: the load job runs at once; it gives the handle the test's unit, else no unit
namespace engine {
void SubmitJob(JobPool* pPool, JobSubmit& submit) {
    ++g_Requests;
    g_pSubmitPool = pPool;
    g_Submit = submit;
    const auto& job = static_cast<const engine::res::LoadJobArg&>(*submit.pArg);
    g_Job = job;
    if (job.pHandle == nullptr) return;   // (an unload: no request)
    g_Request = *job.pRequest;
    g_pRequestPath = job.pLabel;
    Handle& handle = *job.pHandle;
    if (g_pRequestUnit != nullptr) {
        handle.pUnit = g_pRequestUnit;
        handle.status = g_RequestStatus;
    } else {
        handle.status = Handle::Status_NoUnit;
    }
    if (g_PackUsersAfterJob >= 0) engine::res::s_pResourceMgr->packUsers = g_PackUsersAfterJob;
}
void RunJob(Job& job) {
    ++g_JobRuns;
    g_pRunJob = &job;
    if (g_pWaitHandle != nullptr) g_pWaitHandle->pUnit = nullptr;
}
void TellRunListener(void* pListener, JobRunMessage& message) {
    g_pToldListener = pListener;
    g_pToldJob = message.pJob;
    g_ToldTag = message.pInfo->tag;
}
void JobQueue::Signal() { ++g_QueueSignals; }
void JobQueue::MoveLevel(bool* pMoved, s32 direction) {
    ++g_LevelMoves;
    g_LevelDirection = direction;
    *pMoved = g_LevelMoved;
}
void JobQueue::WakeThreads(s8 threadLevel, const JobThread*) {
    ++g_ThreadWakes;
    g_WokenLevel = threadLevel;
}
void JobQueue::Lock() { ++g_QueueLocks; }
void JobQueue::Unlock() { ++g_QueueUnlocks; }
}  // namespace engine
namespace engine::res {
void ChangeUnitHolders(ResourceUnit& unit, s32 count) {
    ++g_HolderChanges;
    g_HolderCount = count;
    unit.holders = g_HoldersAfter;
}
void QueueUnitRelease(ResourceMgr& mgr, ResourceUnit& unit) {
    ++g_UnitReleases;
    g_pReleaseMgr = &mgr;
    g_pReleasedUnit = &unit;
}
bool TeardownUnit(u64 tag) {
    ++g_Teardowns;
    g_TeardownTag = tag;
    return g_TeardownResult;
}
void SettleAllocator(void* pAllocator) {
    ++g_AllocatorSettles;
    g_pSettledAllocator = pAllocator;
}
s32 ClearSourceCache(ResourceSource& source, s32 count) {
    if (g_CacheClears < 8) g_pClearedSources[g_CacheClears] = &source;
    ++g_CacheClears;
    g_ClearCount = count;
    return &source == g_pFreeingSource ? 1 : 0;
}
nn::os::MutexType s_UnitTreeMutex;
}  // namespace engine::res
const char engine::pEmptyString[] = "";

int main() {
    TestUnloadLastHolder();
    TestUnloadSharedAndForeign();
    TestFreeRing();
    TestRingPop();
    TestUnitPool();
    TestHeapPool();
    TestTicket();
    TestWaitJob();
    TestNoManager();
    TestSettled();
    TestFailedAndReady();
    TestUpdate();
    TestReport();
    TestLoad();
    TestFillRequest();
    TestRequestLoad();
    TestReleaseHandle();
    TestDrainCountRing();
    TestDrainFreeUnits();
    TestClearCaches();
    TestFindUnitTableIndex();
    TestEraseUnitNode();
    TestThreadContextFind();
    TestThreadPackScope();
    TestMakeAndSecondJob();
    TestWaitLoad();
    TestFinishUnit();
    TestCountMemory();
    TestUnitTreeInsert();
    TestFindExtension();
    TestFactories();
    return nn::test::g_Failures == 0 ? 0 : 1;
}
