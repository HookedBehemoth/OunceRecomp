// The resource system's handles and units (engine_Resource.cpp): a handle let go, its unit back on the manager's free
// ring when it was the last holder; the ticket's wait and release; the ring's positions, laps and a full ring; the
// handle's queries (settled, done, failed, ready), its update and its report; the manager's request and the handle's wait
#include <algorithm>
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
#include "sead/sead_Heap.h"
#include "sead/sead_SafeString.h"
#include "test_harness.h"

namespace {

s32 g_QueueLocks = 0;     // the job queue's lock taken
s32 g_QueueUnlocks = 0;
s32 g_Wakes = 0;
engine::res::ResourceUnit* g_pClearOnWait = nullptr;   // (a handle whose unit the wait takes)
engine::res::Handle* g_pWaitHandle = nullptr;
s32 g_Reports = 0;
constexpr engine::res::HandleStatus kNoReport = static_cast<engine::res::HandleStatus>(-100);
engine::res::HandleStatus g_LastReport = kNoReport;
const char* g_pLastPath = nullptr;
s32 g_Creates = 0;
engine::res::UnitHeap* g_pCreateHeap = nullptr;        // the resource's heap while it is made
bool g_CreateResult = true;
s32 g_SetUps = 0;
engine::res::UnitHeap* g_pSetUpHeap = nullptr;
bool g_SetUpResult = true;
engine::res::BinaryResource* g_pBinary = nullptr;   // what the cast gives
engine::res::PagedHeap* g_pPagedHeap = nullptr;
u64 g_AllocatorSize = 0;
s32 g_Requests = 0;
const char* g_pRequestPath = nullptr;
engine::res::ResourceUnit* g_pRequestUnit = nullptr;
engine::res::HandleStatus g_RequestStatus = engine::res::HandleStatus::Queued;                    // what the stub's job leaves in the handle with a unit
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
engine::res::UnitHeap* g_pDestroyed = nullptr;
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
s32 g_TakeBacks = 0;                        // ResourceUnit::TakeBack, LeaveTree
s32 g_TreeLeaves = 0;
engine::res::ResourceMgr* g_pReleaseMgr = nullptr;
engine::res::ResourceUnit* g_pReleasedUnit = nullptr;
s32 g_AllocatorSettles = 0;                 // SettleAllocator
void* g_pSettledAllocator = nullptr;
s32 g_SourceCasts = 0;                      // CastSourceHeap: the heaps in order (a cache clear of a source of the flag)
const void* g_pCastHeaps[8] = {};
u64 g_Allocatable = 0;                      // GetAllocatableSize's answer and the alignment asked
s32 g_AllocatableAlignment = 0;
s32 g_Cancels = 0;                          // CancelJob: the calls and the answer
s32 g_CancelAnswer = 0;
s32 g_CleanUps = 0;                         // the resource's clean-up: the calls and the answer
bool g_CleanUpResult = true;
s32 g_Finalizes = 0;                        // the resource's finalize and destroy: the calls and the current heap then
sead::Heap* g_pFinalizeHeap = nullptr;
s32 g_ResourceDestroys = 0;
sead::Heap* g_pDestroyHeap = nullptr;
s32 g_HeapDestroys = 0;                     // DestroyHeap
bool g_HeapHoldsAnswer = false;             // HeapHolds
s32 g_HeapReleases = 0;                     // HeapRelease: the calls, the allocator, the answer
void* g_pReleasedAllocator = nullptr;
u64 g_HeapReleaseAnswer = 0;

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
    UnitRing::Cell recycledCells[kRing] = {};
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
        pMgr->units.recycled.capacity = kRing;
        pMgr->units.recycled.pCells = recycledCells;
        for (s32 i = 0; i < kRing; ++i) recycledCells[i].sequence = static_cast<u64>(i);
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
        pMgr->pLoaderThreadsBegin = reinterpret_cast<const gsys::ThreadObject*>(uintptr_t{0x1000});
        pMgr->pLoaderThreadsEnd = reinterpret_cast<const gsys::ThreadObject*>(uintptr_t{0x2000});
        nn::os::SetTlsValue(nn::os::TlsSlot{0}, 0);   // this thread: not a loader
        engine::res::s_pResourceMgr = pMgr.get();
    }
    ~Fixture() { engine::res::s_pResourceMgr = nullptr; }

    static void Hold(Handle& handle, ResourceUnit& unit, s32 users) {
        handle.flags = engine::res::HandleFlag::Requested;   // requested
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
        job.state = engine::JobState::Queued;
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
    g_LastReport = kNoReport;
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
    g_RequestStatus = engine::res::HandleStatus::Queued;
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
    g_TakeBacks = 0;
    g_TreeLeaves = 0;
    g_pReleaseMgr = nullptr;
    g_pReleasedUnit = nullptr;
    g_AllocatorSettles = 0;
    g_pSettledAllocator = nullptr;
    g_SourceCasts = 0;
    g_Allocatable = 0;
    g_AllocatableAlignment = 0;
    g_Cancels = 0;
    g_CancelAnswer = 0;
    g_CleanUps = 0;
    g_CleanUpResult = true;
    g_Finalizes = 0;
    g_pFinalizeHeap = nullptr;
    g_ResourceDestroys = 0;
    g_pDestroyHeap = nullptr;
    g_HeapDestroys = 0;
    g_HeapHoldsAnswer = false;
    g_HeapReleases = 0;
    g_pReleasedAllocator = nullptr;
    g_HeapReleaseAnswer = 0;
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
    NN_TEST_CHECK((handle.flags & engine::res::HandleFlag::StateMask) == engine::res::HandleFlag::Released);
    NN_TEST_CHECK(!NN_UTIL_HAS_ANY(handle.flags, engine::res::HandleFlag::Requested));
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
    f.units[2].releaseJob.state = engine::JobState::Done;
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
    engine::res::UnitHeap* pThird = reinterpret_cast<engine::res::UnitHeap*>(&objects[2]);
    pool.Free(pThird);
    NN_TEST_CHECK(g_Destroys == 1 && g_pDestroyed == pThird);
    NN_TEST_CHECK(pool.freeList.head == ((u64{1} << 32) | 2) && static_cast<u32>(entries[2]) == engine::res::IndexList::None);
    pool.Free(reinterpret_cast<engine::res::UnitHeap*>(&objects[0] + 3));
    NN_TEST_CHECK(g_Destroys == 1 && pool.freeList.head == ((u64{1} << 32) | 2));
    pool.freeList.pEntries = nullptr;
    pool.Free(reinterpret_cast<engine::res::UnitHeap*>(&objects[0]));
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
        NN_TEST_CHECK(g_JobRuns == 1 && g_pRunJob == &job && job.state == engine::JobState::Done);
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
    NN_TEST_CHECK(cleared.status == engine::res::HandleStatus::NoUnit);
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
    ticket.state = engine::JobTicketState::Pending;
    job.Release();
    NN_TEST_CHECK(job.pTicket == nullptr && pool.lists[0].size() == 0 && !nn::os::TryWaitLightEvent(&pool.returnedEvent));
    for (const engine::JobTicketState state : {engine::JobTicketState::Done, engine::JobTicketState::Failed}) {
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
    ticket.state = engine::JobTicketState::Done;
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
    first.flags = engine::JobFlag::Signals | engine::JobFlag::Waited;
    nn::os::InitializeLightEvent(&first.doneEvent, false, nn::os::EventClearMode_ManualClear);
    engine::JobRunListener listener{};
    first.pRunListener = &listener;
    first.tag = 0x55;
    engine::WaitJob(second);
    NN_TEST_CHECK(g_JobRuns == 1 && g_pRunJob == &second && second.state == engine::JobState::Done);
    NN_TEST_CHECK(NN_UTIL_HAS_ANY(second.flags, engine::JobFlag::Ran) && g_pToldListener == nullptr);
    NN_TEST_CHECK(runner.queue.queued.size() == 1 && runner.slot.pHead == &first);
    NN_TEST_CHECK(g_QueueSignals == 1 && g_LevelMoves == 0 && g_QueueLocks == 2 && g_QueueUnlocks == 2);

    runner.queue.flags = engine::JobQueueFlag::MovesLevel;
    runner.queue.level = 3;
    g_LevelMoved = true;
    engine::WaitJob(first);
    NN_TEST_CHECK(g_JobRuns == 2 && g_pRunJob == &first && runner.queue.queued.size() == 0 && runner.slot.pHead == nullptr);
    NN_TEST_CHECK(g_pToldListener == &listener && g_pToldJob == &first && g_ToldTag == 0x55 && first.pRunListener == nullptr);
    NN_TEST_CHECK(nn::os::TryWaitLightEvent(&first.doneEvent) && first.flags == (engine::JobFlag::Signals | engine::JobFlag::Ran));
    NN_TEST_CHECK(g_LevelMoves == 1 && g_LevelDirection == 2 && g_ThreadWakes == 1 && g_WokenLevel == 3);

    engine::WaitJob(first);   // settled
    first.state = engine::JobState::Settling;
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
    NN_TEST_CHECK((handle.flags & engine::res::HandleFlag::StateMask) == engine::res::HandleFlag::Released);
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
    unit.status = engine::res::UnitStatus::Read;
    NN_TEST_CHECK(handle.IsLoadDone());
    unit.loadJob.state = engine::JobState::Queued;
    NN_TEST_CHECK(!handle.IsLoadDone());
    unit.loadJob.state = engine::JobState::Settling;
    NN_TEST_CHECK(handle.IsLoadDone());
    unit.loadJob.state = engine::JobState::None;
    unit.status = engine::res::UnitStatus::Reading;
    NN_TEST_CHECK(!handle.IsLoadDone());
    unit.loadJob.state = engine::JobState::Done;
    NN_TEST_CHECK(handle.IsLoadDone());
    unit.loadJob.state = engine::JobState::None;
    // a loader thread does not wait for the reading
    nn::os::SetTlsValue(nn::os::TlsSlot{0}, 0x1800);
    NN_TEST_CHECK(handle.IsLoadDone());
    unit.loadJob.state = engine::JobState::Taken;
    NN_TEST_CHECK(!handle.IsLoadDone());
    nn::os::SetTlsValue(nn::os::TlsSlot{0}, 0x2001);
    unit.loadJob.state = engine::JobState::None;
    NN_TEST_CHECK(!handle.IsLoadDone());
    // the second state instead of the status
    unit.loadFlags = engine::res::UnitLoadFlag::SecondState;
    unit.secondJob.state = engine::JobState::Queued;
    NN_TEST_CHECK(!handle.IsLoadDone());
    unit.secondJob.state = engine::JobState::Settling;
    NN_TEST_CHECK(handle.IsLoadDone());
    // a final handle is not done again; the ticket's pending job comes first
    handle.flags = handle.flags | engine::res::HandleFlag::Done;
    NN_TEST_CHECK(!handle.IsLoadDone());
    handle.flags = handle.flags & ~engine::res::HandleFlag::Done;
    engine::PoolJob job{};
    handle.ticket.pJob = &job;
    handle.ticket.state = engine::JobTicketState::Pending;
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
        unit.status = static_cast<engine::res::UnitStatus>(s);   // (every value, the unnamed ones too)
        NN_TEST_CHECK(handle.IsFailed() == (s == 9 || s == 12 || s == 15));
    }
    unit.status = engine::res::UnitStatus::Ready;
    for (s32 s = 0; s < 0x12; ++s) {
        handle.status = static_cast<engine::res::HandleStatus>(s);
        NN_TEST_CHECK(handle.IsFailed() == (s >= 5 && s <= 15));
    }
    handle.status = engine::res::HandleStatus::None;
    NN_TEST_CHECK(!handle.IsReady());   // not final
    handle.flags = handle.flags | engine::res::HandleFlag::Done;
    NN_TEST_CHECK(handle.IsReady());
    unit.status = engine::res::UnitStatus::Read;
    NN_TEST_CHECK(!handle.IsReady());   // no resource
    s32 resource = 0;
    unit.pResource = reinterpret_cast<engine::res::Resource*>(&resource);
    NN_TEST_CHECK(handle.IsReady());
    unit.unitFlags = engine::res::UnitFlag::NeedsSetUp;
    unit.loadFlags = engine::res::UnitLoadFlag::SetUp;
    NN_TEST_CHECK(!handle.IsReady());
    unit.loadFlags = engine::res::UnitLoadFlag::None;
    NN_TEST_CHECK(handle.IsReady());
    unit.status = engine::res::UnitStatus::SettingUp;
    NN_TEST_CHECK(!handle.IsReady());
    handle.flags = engine::res::HandleFlag::Idle;   // not requested
    NN_TEST_CHECK(!handle.IsReady());
    NN_TEST_CHECK(!handle.IsFailed());
    handle.pUnit = nullptr;
}

// Update: a ready unit; a read one finished; failures reported and unloaded; a quiet kind not reported
void TestUpdate() {
    engine::res::UnitHeap* const pHeap = reinterpret_cast<engine::res::UnitHeap*>(uintptr_t{0x40});
    {
        ResetCounts();
        Fixture f;
        Handle handle;
        Fixture::Hold(handle, f.units[0], 1);
        handle.status = engine::res::HandleStatus::Queued;
        f.units[0].status = engine::res::UnitStatus::Ready;
        NN_TEST_CHECK(handle.Update());
        NN_TEST_CHECK(handle.status == engine::res::HandleStatus::Loaded);
        NN_TEST_CHECK(NN_UTIL_HAS_ANY(handle.flags, engine::res::HandleFlag::Done));
        NN_TEST_CHECK(g_Reports == 0);   // (1 is not reported)
        NN_TEST_CHECK(handle.pUnit == &f.units[0]);
        f.units[0].status = engine::res::UnitStatus::MakeFailed;
        NN_TEST_CHECK(handle.Update());   // final: nothing more
        NN_TEST_CHECK(handle.status == engine::res::HandleStatus::Loaded && g_Reports == 0);
        handle.pUnit = nullptr;
    }
    {
        ResetCounts();
        Fixture f;
        Handle handle;
        Fixture::Hold(handle, f.units[0], 1);
        handle.status = engine::res::HandleStatus::Shared;
        // a read binary resource that needs setting up: made with the heap, set up, its count marked
        engine::res::BinaryResource binary = {};
        f.units[0].pResource = &binary;
        f.units[0].unitFlags = engine::res::UnitFlag::NeedsSetUp | engine::res::UnitFlag::Uncounted;
        f.units[0].loadFlags = engine::res::UnitLoadFlag::SetUp;
        g_pBinary = &binary;
        f.units[0].status = engine::res::UnitStatus::Read;
        NN_TEST_CHECK(handle.Update(pHeap));
        NN_TEST_CHECK(g_Creates == 1 && g_pCreateHeap == pHeap && g_SetUps == 1 && g_pSetUpHeap == pHeap);
        NN_TEST_CHECK(binary.pHeap == nullptr && f.units[0].status == engine::res::UnitStatus::Ready);
        NN_TEST_CHECK(NN_UTIL_HAS_ANY(f.units[0].unitFlags, engine::res::UnitFlag::Counted) && f.units[0].finishers == 1);
        NN_TEST_CHECK(handle.status == engine::res::HandleStatus::Shared && handle.pUnit == &f.units[0] && g_Reports == 0);
        f.units[0].status = engine::res::UnitStatus::Reading;   // still reading: not settled
        handle.flags = engine::res::HandleFlag::Requested;
        NN_TEST_CHECK(!handle.Update());
        handle.status = engine::res::HandleStatus::None;               // nothing asked yet
        f.units[0].status = engine::res::UnitStatus::Ready;
        NN_TEST_CHECK(!handle.Update());
        handle.pUnit = nullptr;
    }
    {
        // a unit that failed to be set up: 9, reported, unloaded
        ResetCounts();
        Fixture f;
        Handle handle;
        Fixture::Hold(handle, f.units[2], 0);
        handle.status = engine::res::HandleStatus::Shared;
        f.units[2].status = engine::res::UnitStatus::MakeFailed;
        NN_TEST_CHECK(handle.Update());
        NN_TEST_CHECK(handle.status == engine::res::HandleStatus::UnitFailed);
        NN_TEST_CHECK(g_Reports == 1 && g_LastReport == engine::res::HandleStatus::UnitFailed);
        NN_TEST_CHECK(g_pLastPath == f.paths[2] && f.paths[2][7] == '\0');
        NN_TEST_CHECK(handle.pUnit == nullptr);
        NN_TEST_CHECK(f.cells[0].value == 3);
        NN_TEST_CHECK((handle.flags & engine::res::HandleFlag::StateMask) == engine::res::HandleFlag::Released);
        NN_TEST_CHECK(NN_UTIL_HAS_ANY(handle.flags, engine::res::HandleFlag::Done));
    }
    {
        // a unit that failed to load: the status from its flags (bit 10: 9); a quiet kind is not reported
        ResetCounts();
        Fixture f;
        Handle handle;
        Fixture::Hold(handle, f.units[1], 1);
        handle.kind = engine::res::LoadArgKind::Shared;
        handle.status = engine::res::HandleStatus::Shared;
        f.units[1].status = engine::res::UnitStatus::Failed;
        f.units[1].unitFlags = engine::res::UnitFlag::UnkReason10 | engine::res::UnitFlag::UnkReason15;
        NN_TEST_CHECK(handle.Update());
        NN_TEST_CHECK(handle.status == engine::res::HandleStatus::UnitFailed);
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
        handle.status = engine::res::HandleStatus::Shared;
        f.units[3].loadJob.state = engine::JobState::Done;
        f.units[3].status = engine::res::UnitStatus::Ready;
        NN_TEST_CHECK(handle.Update());
        NN_TEST_CHECK(handle.status == engine::res::HandleStatus::NoUnit);
        NN_TEST_CHECK(g_LastReport == engine::res::HandleStatus::NoUnit);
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
    source.flags = engine::res::ResourceSourceFlag::CountsKind;
    source.pHeap = reinterpret_cast<sead::Heap*>(&audio);
    Handle handle;
    Fixture::Hold(handle, f.units[0], 1);
    f.units[0].pSource = &source;
    for (s32 s : {1, 2, 3, 4, 8}) {
        handle.status = static_cast<engine::res::HandleStatus>(s);
        handle.ReportStatus();
    }
    NN_TEST_CHECK(g_Reports == 0);
    handle.status = engine::res::HandleStatus::NoMemory;
    handle.ReportStatus();
    NN_TEST_CHECK(g_Reports == 1 && g_LastReport == engine::res::HandleStatus::NoMemory);
    NN_TEST_CHECK(f.pMgr->failedKinds == engine::res::FailedKind::Audio);
    NN_TEST_CHECK(source.hasFailed == 1);
    source.flags = source.flags | engine::res::ResourceSourceFlag::Quiet;
    source.pHeap = reinterpret_cast<sead::Heap*>(&sound);
    f.pMgr->failedKinds = engine::res::FailedKind::None;
    handle.ReportStatus();
    NN_TEST_CHECK(g_Reports == 1);
    NN_TEST_CHECK(f.pMgr->failedKinds == engine::res::FailedKind::Audio);
    source.pHeap = reinterpret_cast<sead::Heap*>(&model);
    handle.ReportStatus();
    NN_TEST_CHECK(f.pMgr->failedKinds == (engine::res::FailedKind::Audio | engine::res::FailedKind::Other));
    // no unit: the path is "***"; another status is passed on as it is
    handle.pUnit = nullptr;
    handle.status = engine::res::HandleStatus::NoReason;
    handle.ReportStatus();
    NN_TEST_CHECK(g_Reports == 2 && g_LastReport == engine::res::HandleStatus::NoReason && std::strcmp(g_pLastPath, "***") == 0);
    handle.status = engine::res::HandleStatus::NoMemory;
    handle.ReportStatus();
    NN_TEST_CHECK(g_Reports == 3 && g_LastReport == engine::res::HandleStatus::NoMemory);
}

// Load: the manager's request (no argument: kind 1), the resource once ready; a second load is busy (8) and ends the
// unit's path; a shared argument takes the other handle's unit (holders one more) and updates
void TestLoad() {
    ResetCounts();
    Fixture f;
    const sead::SafeString path("Model/A.bfres");
    s32 resource = 0;
    ResourceUnit& unit = f.units[0];
    unit.status = engine::res::UnitStatus::Ready;
    unit.pResource = reinterpret_cast<engine::res::Resource*>(&resource);
    engine::res::HandleStatus status = engine::res::HandleStatus::NoReason;
    {
        Handle handle;
        handle.flags = engine::res::HandleFlag::Idle | engine::res::HandleFlag::Done;
        NN_TEST_CHECK(handle.Load(path, nullptr, &status) == nullptr);   // asked: no unit, reported and let go
        NN_TEST_CHECK(g_Requests == 1 && std::strcmp(g_pRequestPath, "Model/A.bfres") == 0 && !g_Job.isOwned);
        NN_TEST_CHECK(handle.flags == (engine::res::HandleFlag::Released | engine::res::HandleFlag::Done));
        NN_TEST_CHECK(handle.kind == engine::res::LoadArgKind::File);
        NN_TEST_CHECK(status == engine::res::HandleStatus::NoUnit && g_LastReport == engine::res::HandleStatus::NoUnit);
        NN_TEST_CHECK(g_ListenerRequests == 1 && g_pListenerPath == path.cstr());
        // asked again: busy, nothing asked of the manager
        handle.flags = engine::res::HandleFlag::Requested;
        handle.pUnit = &unit;
        NN_TEST_CHECK(handle.Load(path, nullptr, &status) == nullptr);
        NN_TEST_CHECK(status == engine::res::HandleStatus::Busy && handle.status == engine::res::HandleStatus::Busy);
        NN_TEST_CHECK(g_Requests == 1);
        NN_TEST_CHECK(f.paths[0][7] == '\0');
        handle.flags = handle.flags | engine::res::HandleFlag::Done;
        NN_TEST_CHECK(handle.Load(path, nullptr, nullptr) == &resource);   // ready: the resource
        handle.pUnit = nullptr;
    }
    {
        // a request that gives a ready unit: the resource at once (the request updates the handle with the heap)
        ResetCounts();
        g_pRequestUnit = &unit;
        engine::res::OwnedLoadArg arg;
        arg.kind = engine::res::LoadArgKind::Owned;
        arg.pLabel = "Owned";
        arg.pHeap = reinterpret_cast<engine::res::UnitHeap*>(uintptr_t{0x40});
        Handle handle;
        NN_TEST_CHECK(handle.Load(path, &arg, &status) == &resource);
        NN_TEST_CHECK(g_Job.isOwned && handle.kind == engine::res::LoadArgKind::Owned && status == engine::res::HandleStatus::Loaded);
        NN_TEST_CHECK(std::strcmp(g_pRequestPath, "Owned") == 0 && g_Request.settings.pHeap == arg.pHeap);
        handle.pUnit = nullptr;
    }
    {
        ResetCounts();
        Handle owner;
        Fixture::Hold(owner, unit, 1);
        unit.holders = 1;
        engine::res::SharedLoadArg arg;
        arg.kind = engine::res::LoadArgKind::Shared;
        arg.pShared = &owner;
        arg.pHeap = reinterpret_cast<engine::res::UnitHeap*>(uintptr_t{0x80});
        unit.isReleased = 5;
        Handle handle;
        NN_TEST_CHECK(handle.Load(path, &arg, &status) == &resource);
        NN_TEST_CHECK(g_Requests == 0);
        NN_TEST_CHECK(handle.pUnit == &unit && unit.holders == 2 && unit.isReleased == 0);
        NN_TEST_CHECK(handle.kind == engine::res::LoadArgKind::Shared);
        NN_TEST_CHECK(status == engine::res::HandleStatus::Shared && NN_UTIL_HAS_ANY(handle.flags, engine::res::HandleFlag::Done));
        // a shared argument whose handle has no unit: the manager's request, busy without a job
        Handle empty;
        arg.pShared = &empty;
        Handle other;
        other.Load(path, &arg, nullptr);
        NN_TEST_CHECK(g_Requests == 0 && other.kind == engine::res::LoadArgKind::Shared);
        NN_TEST_CHECK(other.status == engine::res::HandleStatus::Busy);
        handle.pUnit = nullptr;
        owner.pUnit = nullptr;
    }
}

/// The handle a pack context or the manager's pack is: final with a ready unit
void MakeReady(Handle& handle, ResourceUnit& unit) {
    handle.flags = engine::res::HandleFlag::Requested | engine::res::HandleFlag::Done;
    handle.pUnit = &unit;
    unit.status = engine::res::UnitStatus::Ready;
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
        arg.settings.sizeExtra = 7;
        arg.settings.pDevice = reinterpret_cast<sead::FileDevice*>(&other);   // no pack looked for
        arg.pLabel = "Label";
        engine::res::FileLoadArg request;
        ResourceMgr* pOwner = nullptr;
        mgr.FillRequest(request, &pOwner, path, &arg, false);
        NN_TEST_CHECK(request.priority == 3 && request.unk0a == 0 && std::strcmp(request.pOwnerName, "Owner") == 0);
        NN_TEST_CHECK(request.settings.sizeExtra == 7 && request.settings.pDevice == reinterpret_cast<sead::FileDevice*>(&other));
        NN_TEST_CHECK(std::strcmp(request.pLabel, "Label") == 0 && request.settings.pPack == nullptr && pOwner == nullptr);
        NN_TEST_CHECK(request.settings.usesSecondQueue == 1 && request.settings.holds == 0);   // (no list: holds cleared)
        arg.pLabel = "";
        mgr.FillRequest(request, &pOwner, path, &arg, false);
        NN_TEST_CHECK(request.pLabel == path.cstr());
    }
    {
        // owned: heap, owner, label, priority; no pack
        engine::res::OwnedLoadArg arg;
        arg.kind = engine::res::LoadArgKind::Owned;
        arg.priority = 2;
        arg.pOwnerName = "O";
        arg.pLabel = "L";
        arg.pHeap = reinterpret_cast<engine::res::UnitHeap*>(uintptr_t{0x50});
        Handle pack;
        MakeReady(pack, f.units[1]);
        g_pContexts[2] = &pack;
        engine::res::FileLoadArg request;
        ResourceMgr* pOwner = nullptr;
        mgr.FillRequest(request, &pOwner, path, &arg, false);
        NN_TEST_CHECK(request.kind == engine::res::LoadArgKind::File && request.priority == 2);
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
        NN_TEST_CHECK(request.settings.usesSecondQueue == 1 && request.settings.holds == 1);
        mgr.FillRequest(request, &pOwner, path, nullptr, true);
        NN_TEST_CHECK(request.settings.usesSecondQueue == 0 && request.settings.holds == 1);
        nn::os::SetTlsValue(nn::os::TlsSlot{0}, 0);
        engine::res::FileLoadArg unlisted;
        mgr.FillRequest(unlisted, &pOwner, path, nullptr, true);
        NN_TEST_CHECK(unlisted.settings.usesSecondQueue == 1 && unlisted.settings.holds == 0);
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
        arg.kind = engine::res::LoadArgKind::Shared;
        Handle handle;
        NN_TEST_CHECK(f.pMgr->RequestLoad(handle, path, &arg) == engine::res::HandleStatus::Busy);
        NN_TEST_CHECK(handle.status == engine::res::HandleStatus::Busy && g_Requests == 0 && g_ListenerRequests == 0);
    }
    {
        ResetCounts();
        Fixture f;
        ResourceMgr& mgr = *f.pMgr;
        g_pRequestUnit = &f.units[0];
        f.units[0].status = engine::res::UnitStatus::Ready;
        engine::res::FileLoadArg arg;
        arg.priority = 3;
        Handle handle;
        handle.flags = engine::res::HandleFlag::Requested;
        NN_TEST_CHECK(mgr.RequestLoad(handle, path, &arg) == engine::res::HandleStatus::Loaded);
        NN_TEST_CHECK(g_Requests == 1 && g_pSubmitPool == mgr.pJobPool && g_Submit.pTicket == &handle.ticket);
        NN_TEST_CHECK(g_Submit.pJob == nullptr && g_Job.priority == 3 && g_Job.pThread == mgr.pMainThread);
        NN_TEST_CHECK(g_Job.pGroup == &mgr.loadJobGroup && std::strcmp(g_Job.pName, "Load(ForSync)") == 0);
        NN_TEST_CHECK(g_Job.isWaited == 1 && g_Job.signals == 1 && g_Job.pHandle == &handle && !g_Job.isOwned);
        NN_TEST_CHECK(g_ListenerRequests == 1 && NN_UTIL_HAS_ANY(handle.flags, engine::res::HandleFlag::Done));
        // raised: priority 4; on the main thread: the manager's job
        PriorityContext raised = {};
        raised.depth = 1;
        g_pContexts[0] = &raised;
        nn::os::SetTlsValue(nn::os::TlsSlot{0}, 0x3000);
        handle.flags = engine::res::HandleFlag::Requested;
        mgr.RequestLoad(handle, path, &arg);
        NN_TEST_CHECK(g_Job.priority == 4 && g_Submit.pJob == mgr.pMainThreadJob);
        nn::os::SetTlsValue(nn::os::TlsSlot{0}, 0);
        g_pContexts[0] = nullptr;
        // held: priority 4; a hold that blocks: busy, no job, the handle updated
        HoldContext held = {};
        held.state = 1;
        g_pContexts[1] = &held;
        engine::JobThread threads[2] = {};   // the manager's threads: the second paused
        threads[1].flags = engine::JobThreadFlag::Paused;
        engine::JobThread* const pThreads[] = {&threads[0], &threads[1]};
        mgr.ppThreads = pThreads;
        mgr.threadCount = 1;
        handle.flags = engine::res::HandleFlag::Requested;
        mgr.RequestLoad(handle, path, &arg);
        NN_TEST_CHECK(g_Requests == 3 && g_Job.priority == 4);
        mgr.threadCount = 2;
        handle.flags = engine::res::HandleFlag::Requested;
        handle.status = engine::res::HandleStatus::None;
        NN_TEST_CHECK(mgr.RequestLoad(handle, path, &arg) == engine::res::HandleStatus::Busy);
        NN_TEST_CHECK(g_Requests == 3 && g_ListenerRequests == 3 && handle.status == engine::res::HandleStatus::Busy);
        NN_TEST_CHECK(NN_UTIL_HAS_ANY(handle.flags, engine::res::HandleFlag::Done) && handle.pUnit == nullptr);   // busy ends it: let go
        g_pContexts[1] = nullptr;
        handle.pUnit = nullptr;
    }
    {
        // the load did not settle (its job busy) with status 2: let go, busy
        ResetCounts();
        Fixture f;
        ResourceUnit& unit = f.units[1];
        unit.loadJob.state = engine::JobState::Taken;
        unit.users = 1;
        g_pRequestUnit = &unit;
        g_RequestStatus = engine::res::HandleStatus::Shared;
        Handle handle;
        handle.flags = engine::res::HandleFlag::Requested;
        NN_TEST_CHECK(f.pMgr->RequestLoad(handle, path, nullptr) == engine::res::HandleStatus::Busy);
        NN_TEST_CHECK(handle.status == engine::res::HandleStatus::Busy && handle.pUnit == nullptr && unit.users == 0);
        NN_TEST_CHECK((handle.flags & engine::res::HandleFlag::StateMask) == engine::res::HandleFlag::Released);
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
        handle.flags = engine::res::HandleFlag::Requested;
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
    job.handle.flags = engine::res::HandleFlag::None;   // not requested: nothing
    job.handle.pUnit = &unit;
    job.ReleaseHandle();
    NN_TEST_CHECK(job.handle.pUnit == &unit && g_HolderChanges == 0 && g_Requests == 0);

    nn::os::SetTlsValue(nn::os::TlsSlot{0}, 0x3000);   // the main thread
    Fixture::Hold(job.handle, unit, 0);
    job.ReleaseHandle();
    NN_TEST_CHECK((job.handle.flags & engine::res::HandleFlag::StateMask) == engine::res::HandleFlag::Released && job.handle.pUnit == nullptr);
    NN_TEST_CHECK(g_HolderChanges == 1 && g_HolderCount == -1 && g_UnitReleases == 1);
    NN_TEST_CHECK(g_pReleaseMgr == &mgr && g_pReleasedUnit == &unit && f.paths[2][7] == '\0' && g_Requests == 0);
    g_HoldersAfter = 1;   // a holder left
    Fixture::Hold(job.handle, unit, 0);
    job.ReleaseHandle();
    NN_TEST_CHECK(g_HolderChanges == 2 && g_UnitReleases == 1);
    g_HoldersAfter = 0;   // the unit's own hold
    unit.holdFlags = engine::res::UnitHoldFlag::SelfHeld;
    Fixture::Hold(job.handle, unit, 0);
    job.ReleaseHandle();
    NN_TEST_CHECK(g_HolderChanges == 3 && g_UnitReleases == 1);
    unit.holdFlags = engine::res::UnitHoldFlag::None;
    job.handle.flags = engine::res::HandleFlag::Requested;   // no unit: only marked
    job.handle.pUnit = nullptr;
    job.ReleaseHandle();
    NN_TEST_CHECK(g_HolderChanges == 3 && (job.handle.flags & engine::res::HandleFlag::StateMask) == engine::res::HandleFlag::Released);

    nn::os::SetTlsValue(nn::os::TlsSlot{0}, 0);   // another thread: a job
    Fixture::Hold(job.handle, unit, 0);
    job.ReleaseHandle();
    NN_TEST_CHECK(job.handle.pUnit == nullptr && g_HolderChanges == 3 && g_Requests == 1 && g_pSubmitPool == mgr.pJobPool);
    NN_TEST_CHECK(g_Submit.pJob == nullptr && g_Submit.pTicket == nullptr && g_Job.priority == 5 && g_Job.signals == 1);
    NN_TEST_CHECK(g_Job.isWaited == 1 && g_Job.pThread == mgr.pMainThread && g_Job.pQueue == nullptr);
    NN_TEST_CHECK(g_Job.pGroup == &mgr.unloadGroup && g_Job.pDoneListener == &mgr.unloadDoneListener && g_Job.pRunListener == nullptr);
    NN_TEST_CHECK(g_Job.tag == reinterpret_cast<u64>(&unit) && std::strcmp(g_Job.pName, "Unload(ForSync)") == 0);
    NN_TEST_CHECK(g_Job.pLabel == engine::pEmptyString && g_Job.pHandle == nullptr && g_Job.pRequest == nullptr && !g_Job.isOwned);
    NN_TEST_CHECK(g_Job.pVirtuals == engine::res::s_LoadJobArgVirtuals);
}

// The units' mutexes (the trees' a recursive one), the manager's cache and the source's lists (nodes in the unit's
// unknown bytes at +0x2b0)
constexpr s32 kSourceUnitsLink = static_cast<s32>(NN_OFFSETOF(ResourceUnit, unk2b0));
constexpr s32 kSourceUnheldLink = kSourceUnitsLink + static_cast<s32>(sizeof(sead::ListNode));
void InitUnitLocks(ResourceMgr& mgr) {
    nn::os::InitializeMutex(&engine::res::s_UnitTreeMutex, true, 0);
    nn::os::InitializeMutex(&mgr.takenMutex, false, 0);
    nn::os::InitializeMutex(&mgr.cacheMutex, false, 0);
    mgr.cache.init(static_cast<s32>(NN_OFFSETOF(ResourceUnit, cacheNode)));
}
void InitSource(engine::res::ResourceSource& source) {
    nn::os::InitializeMutex(&source.mutex, false, 0);
    source.units.init(kSourceUnitsLink);
    source.unheld.init(kSourceUnheldLink);
}
// A cached unit no one holds, its file read
void MakeCached(ResourceUnit& unit, engine::res::UnitTable& table) {
    unit.isReleased = 1;
    unit.status = engine::res::UnitStatus::Read;
    unit.pTable = &table;
}

// The count ring drained: each unit with an allocator told, marked and counted; then the message's unit torn down, its
// answer given back
void TestDrainCountRing() {
    ResetCounts();
    Fixture f;
    ResourceMgr& mgr = *f.pMgr;
    InitUnitLocks(mgr);
    engine::res::ResourceSource source = {};
    engine::res::HeapHeader allocator = {};
    f.units[1].pSource = &source;
    f.units[1].pAllocator = reinterpret_cast<sead::Heap*>(&allocator);
    f.units[3].pSource = &source;   // no allocator: untouched
    g_AllocatorSize = 0x40;
    NN_TEST_CHECK(mgr.countUnits.Push(2) && mgr.countUnits.Push(4));
    // the unit: kept with no holder, its second job running (not done)
    ResourceUnit& unit = f.units[0];
    unit.unitFlags = engine::res::UnitFlag::KeptUnheld;
    unit.holdFlags = engine::res::UnitHoldFlag::Kept;
    unit.cacheFlags = engine::res::UnitCacheFlag::KeepsResource;
    unit.secondJob.pQueue = reinterpret_cast<engine::JobQueue*>(uintptr_t{0x40});
    g_CancelAnswer = 2;
    engine::JobRunMessage::Info info = {reinterpret_cast<u64>(&unit), 3, 1};
    NN_TEST_CHECK(!mgr.DrainCountRing(info) && g_Cancels == 1 && unit.cacheFlags == engine::res::UnitCacheFlag::None && unit.isReleased == 1);
    NN_TEST_CHECK(g_AllocatorSettles == 1 && g_pSettledAllocator == &allocator && f.paths[1][7] == '\0');
    NN_TEST_CHECK(NN_UTIL_HAS_ANY(f.units[1].unitFlags, engine::res::UnitFlag::Counted) && source.countedSizes[0] == 0x40);
    NN_TEST_CHECK(f.units[3].unitFlags == engine::res::UnitFlag::None && f.paths[3][7] == 'p');
    NN_TEST_CHECK(mgr.countUnits.Pop(nullptr, true) == 0);
    // not kept: its status cleared, then (out of its tree) dropped and unloaded
    unit.status = engine::res::UnitStatus::Failed;
    g_CancelAnswer = 0;
    NN_TEST_CHECK(mgr.DrainCountRing(info) && unit.status == engine::res::UnitStatus::Unloaded && g_AllocatorSettles == 1);
    NN_TEST_CHECK(NN_UTIL_HAS_ANY(unit.unitFlags, engine::res::UnitFlag::Dropped) && g_Cancels == 3 && unit.isReleased == 1);
}

// A source's cache cleared: count of its cached units let go (one no longer marked cached only taken off), all of
// them for a negative count, or (0) until its heap has the wanted free size, the marks then left
void TestClearSourceCache() {
    ResetCounts();
    Fixture f;
    ResourceMgr& mgr = *f.pMgr;
    InitUnitLocks(mgr);
    engine::res::UnitTable table = {};
    engine::res::ResourceSource source = {};
    InitSource(source);
    for (s32 i = 0; i < 3; ++i) {
        MakeCached(f.units[i], table);
        source.unheld.pushBack(&f.units[i]);
    }
    f.units[0].isReleased = 0;
    NN_TEST_CHECK(source.ClearCache(0) == 0 && source.unheld.size() == 3);   // no count, no wanted size: nothing
    NN_TEST_CHECK(source.ClearCache(1) == 1 && f.units[0].status == engine::res::UnitStatus::Read && source.unheld.size() == 1);
    NN_TEST_CHECK(f.units[1].status == engine::res::UnitStatus::Unloaded && NN_UTIL_HAS_ANY(f.units[1].unitFlags, engine::res::UnitFlag::Dropped));
    NN_TEST_CHECK(mgr.units.recycled.Pop(nullptr, true) == 2 && f.paths[1][7] == '\0' && g_TakeBacks == 1 && g_TreeLeaves == 2);
    NN_TEST_CHECK(source.ClearCache(-1) == 1 && f.units[2].status == engine::res::UnitStatus::Unloaded && source.unheld.size() == 0);
    NN_TEST_CHECK(mgr.units.recycled.Pop(nullptr, true) == 3 && !nn::os::IsMutexLockedByCurrentThread(&source.mutex));

    // (0): the heap's free size against the marks
    u8 heap[0x10] = {};
    source.pHeap = reinterpret_cast<sead::Heap*>(heap);
    source.wantedFree = 0x100;
    source.highFree = 0x200;
    g_Allocatable = 0x180;
    NN_TEST_CHECK(source.ClearCache(0) == 0 && g_AllocatableAlignment == 8);
    NN_TEST_CHECK(source.flags == (engine::res::ResourceSourceFlag::HasWanted | engine::res::ResourceSourceFlag::BelowHigh));
    g_Allocatable = 0x80;   // too little and none to let go
    NN_TEST_CHECK(source.ClearCache(0) == 0 && source.flags == engine::res::ResourceSourceFlag::BelowHigh);
    // a paged heap: its pages' free sizes, one with the wanted size (above the high mark)
    struct TestPage {
        engine::res::PagedHeap::Page page;
        sead::ListNode node;
    };
    auto pPaged = std::make_unique<engine::res::PagedHeap>();
    std::memset(pPaged.get(), 0, sizeof(engine::res::PagedHeap));
    pPaged->flags = engine::res::HeapFlag::Locked;
    nn::os::InitializeMutex(&pPaged->mutex, false, 0);
    TestPage pages[2] = {};
    pages[0].page.freeSize = 0x80;
    pages[1].page.freeSize = 0x300;
    // (read from the last: the first page last)
    pPaged->pages.init(static_cast<s32>(NN_OFFSETOF(TestPage, node)));
    pPaged->pages.pushBack(&pages[1].page);
    pPaged->pages.pushBack(&pages[0].page);
    g_pPagedHeap = pPaged.get();
    source.pHeap = pPaged.get();
    NN_TEST_CHECK(source.ClearCache(0) == 0 && source.flags == engine::res::ResourceSourceFlag::HasWanted);
    NN_TEST_CHECK(!nn::os::IsMutexLockedByCurrentThread(&pPaged->mutex));
    // none has it: a cached unit let go, then unmarked
    pages[1].page.freeSize = 0x90;
    MakeCached(f.units[3], table);
    source.unheld.pushBack(&f.units[3]);
    source.freeSize = 0x55;
    NN_TEST_CHECK(source.ClearCache(0) == 0 && f.units[3].status == engine::res::UnitStatus::Unloaded && source.freeSize == 0);
    NN_TEST_CHECK(source.flags == engine::res::ResourceSourceFlag::BelowHigh && !nn::os::IsMutexLockedByCurrentThread(&source.mutex));
    g_pPagedHeap = nullptr;
}

// A unit's resource let go: not while held or once unloaded; a set-up resource cleaned up (not yet: status 5), its
// count dropped, finalized and destroyed with the allocator current, its own heap destroyed, its memory uncounted and
// its allocator given back to its owner's heap; a running second job puts it back in the manager's cache
void TestUnloadResource() {
    ResetCounts();
    Fixture f;
    ResourceMgr& mgr = *f.pMgr;
    InitUnitLocks(mgr);
    gsys::ThreadObject thread;
    nn::os::SetTlsValue(nn::os::TlsSlot{0}, reinterpret_cast<uintptr_t>(&thread));
    ResourceUnit& unit = f.units[1];
    unit.holders = 1;
    NN_TEST_CHECK(!unit.UnloadResource() && f.paths[1][7] == '\0');
    unit.holders = 0;
    unit.status = engine::res::UnitStatus::Unloaded;
    NN_TEST_CHECK(!unit.UnloadResource());

    engine::res::HeapHeader allocator = {};
    engine::res::ResourceSource counted = {};
    engine::res::ResourceSource owner = {};
    InitSource(owner);
    u8 ownerHeap = 0;
    owner.pHeap = reinterpret_cast<sead::Heap*>(&ownerHeap);
    owner.units.pushBack(&unit);
    Resource resource = {};
    u8 ownHeap = 0;
    unit.status = engine::res::UnitStatus::Ready;
    unit.pResource = &resource;
    unit.unitFlags = engine::res::UnitFlag::NeedsSetUp | engine::res::UnitFlag::CountedFirst;
    unit.loadFlags = engine::res::UnitLoadFlag::SetUp;
    unit.pAllocator = reinterpret_cast<sead::Heap*>(&allocator);
    unit.pSource = &counted;
    unit.pOwner = &owner;
    unit.kind = engine::res::UnitKind::OwnHeapB;
    unit.pOwnHeap = reinterpret_cast<engine::res::UnitHeap*>(&ownHeap);
    unit.finishers = 3;
    counted.countedSizes[0] = 0x100;
    g_AllocatorSize = 0x40;
    NN_TEST_CHECK(mgr.countUnits.Push(2) && mgr.countUnits.Push(3));
    g_CleanUpResult = false;
    NN_TEST_CHECK(!unit.UnloadResource() && unit.status == engine::res::UnitStatus::CleanUpPending && g_CleanUps == 1);
    NN_TEST_CHECK(f.countCells[0].value == 0 && f.countCells[1].value == 3 && unit.finishers == 3);
    g_CleanUpResult = true;
    g_HeapHoldsAnswer = true;
    g_HeapReleaseAnswer = 0x500;
    NN_TEST_CHECK(unit.UnloadResource() && unit.status == engine::res::UnitStatus::Unloaded && g_CleanUps == 2 && unit.finishers == 0);
    sead::Heap* const pAllocatorHeap = reinterpret_cast<sead::Heap*>(&allocator);
    NN_TEST_CHECK(g_Finalizes == 1 && g_pFinalizeHeap == pAllocatorHeap && thread.pCurrentHeap == nullptr);
    NN_TEST_CHECK(g_ResourceDestroys == 1 && g_pDestroyHeap == pAllocatorHeap && g_HeapDestroys == 1);
    NN_TEST_CHECK(unit.pResource == nullptr && unit.pOwnHeap == nullptr && unit.kind == engine::res::UnitKind::NoHeap);
    NN_TEST_CHECK(NN_UTIL_HAS_ANY(allocator.flags, engine::res::HeapFlag::Disposing) && counted.countedSizes[0] == 0xc0);
    NN_TEST_CHECK(!NN_UTIL_HAS_ANY(unit.unitFlags, engine::res::UnitFlag::CountedFirst) && unit.pAllocator == nullptr);
    NN_TEST_CHECK(g_HeapReleases == 1 && g_pReleasedAllocator == &allocator && owner.freeSize == 0x500 && owner.units.size() == 0);

    // the second job runs: back in the manager's cache
    unit.status = engine::res::UnitStatus::Read;
    unit.secondJob.pQueue = reinterpret_cast<engine::JobQueue*>(uintptr_t{0x40});
    g_CancelAnswer = 2;
    NN_TEST_CHECK(!unit.UnloadResource() && mgr.cache.size() == 1 && unit.cacheNode.isLinked());
    nn::os::SetTlsValue(nn::os::TlsSlot{0}, 0);
}

// A unit torn down: its second count dropped; one in its tree and kept with no holder cleaned up, left made, and put
// last in its owner's cache; its clean-up or second job not done: false
void TestTeardown() {
    ResetCounts();
    Fixture f;
    ResourceMgr& mgr = *f.pMgr;
    InitUnitLocks(mgr);
    gsys::ThreadObject thread;
    nn::os::SetTlsValue(nn::os::TlsSlot{0}, reinterpret_cast<uintptr_t>(&thread));
    engine::res::ResourceSource counted = {};
    engine::res::ResourceSource owner = {};
    InitSource(owner);
    Resource resource = {};
    ResourceUnit& unit = f.units[2];
    unit.treeFlags = engine::res::UnitTreeFlag::InTree;
    unit.unitFlags = engine::res::UnitFlag::KeptUnheld | engine::res::UnitFlag::NeedsSetUp | engine::res::UnitFlag::CountedSecond;
    unit.loadFlags = engine::res::UnitLoadFlag::SetUp;
    unit.holdFlags = engine::res::UnitHoldFlag::Kept;
    unit.cacheFlags = engine::res::UnitCacheFlag::KeepsResource;
    unit.status = engine::res::UnitStatus::Ready;
    unit.pResource = &resource;
    unit.pSource = &counted;
    unit.pOwner = &owner;
    engine::res::HeapHeader allocator = {};
    unit.pAllocator = reinterpret_cast<sead::Heap*>(&allocator);
    counted.countedSizes[1] = 0x100;
    g_AllocatorSize = 0x40;
    owner.units.pushBack(&unit);
    owner.unheld.pushBack(&f.units[0]);
    g_CleanUpResult = false;
    NN_TEST_CHECK(!unit.Teardown() && unit.status == engine::res::UnitStatus::CleanUpPending && counted.countedSizes[1] == 0xc0);
    NN_TEST_CHECK(!NN_UTIL_HAS_ANY(unit.unitFlags, engine::res::UnitFlag::CountedSecond) && owner.unheld.size() == 1);
    unit.status = engine::res::UnitStatus::Ready;
    g_CleanUpResult = true;
    NN_TEST_CHECK(unit.Teardown() && unit.status == engine::res::UnitStatus::Made && unit.isReleased == 1 && unit.cacheFlags == engine::res::UnitCacheFlag::KeepsResource);
    NN_TEST_CHECK(counted.countedSizes[1] == 0xc0 && g_Finalizes == 0 && owner.unheld.size() == 2);
    NN_TEST_CHECK(owner.unheld.head.prev == owner.unheld.nodeOf(&unit));
    NN_TEST_CHECK(unit.Teardown() && owner.unheld.size() == 2 && owner.unheld.head.prev == owner.unheld.nodeOf(&unit));
    // set up and failed: cleaned up, finalized and cleared; no longer kept
    unit.status = engine::res::UnitStatus::SetUpFailed;
    NN_TEST_CHECK(unit.Teardown() && unit.status == engine::res::UnitStatus::None && unit.cacheFlags == engine::res::UnitCacheFlag::None && g_Finalizes == 1);
    NN_TEST_CHECK(g_pFinalizeHeap == reinterpret_cast<sead::Heap*>(&allocator) && unit.pAllocator == reinterpret_cast<sead::Heap*>(&allocator));
    nn::os::SetTlsValue(nn::os::TlsSlot{0}, 0);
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
    f.units[3].holdFlags = engine::res::UnitHoldFlag::SelfHeld;
    NN_TEST_CHECK(mgr.freeUnits.Push(3) && mgr.freeUnits.Push(4));
    g_HoldersAfter = 0;
    mgr.DrainFreeUnits();
    NN_TEST_CHECK(g_HolderChanges == 3 && g_HolderCount == 2 && f.units[3].users == 0);
    NN_TEST_CHECK(g_UnitReleases == 1 && g_pReleasedUnit == &f.units[2] && g_pReleaseMgr == &mgr);
    NN_TEST_CHECK(f.paths[2][7] == '\0' && f.paths[3][7] == 'p');
    NN_TEST_CHECK(mgr.freeUnits.Pop(nullptr, true) == 0 && !nn::os::IsMutexLockedByCurrentThread(&engine::res::s_UnitTreeMutex));
}

// The "ClearCaches" job: the count ring drained, then the sources of the tag's name (any for an empty one; a source
// without a heap is of every name) cleared, the quiet ones first, until one lets a unit go (each clear seen by its
// heap's cast)
void TestClearCaches() {
    struct TestSource {
        engine::res::ResourceSource source;
        sead::ListNode node;
    };
    ResetCounts();
    Fixture f;
    ResourceMgr& mgr = *f.pMgr;
    InitUnitLocks(mgr);
    nn::os::InitializeMutex(&mgr.sourcesMutex, false, 0);
    mgr.sources.init(static_cast<s32>(NN_OFFSETOF(TestSource, node)));
    TestSource s[4] = {};
    engine::res::ResourceSourceInfo infos[4] = {};
    const char* const names[4] = {"Audio", "Model", "Audio", "Model"};
    for (s32 i = 0; i < 4; ++i) {
        infos[i].pName = names[i];
        s[i].source.pHeap = reinterpret_cast<sead::Heap*>(&infos[i]);
        s[i].source.flags = engine::res::ResourceSourceFlag::CastsHeap;
        InitSource(s[i].source);
        mgr.sources.pushBack(&s[i].source);
    }
    s[1].source.flags = s[1].source.flags | engine::res::ResourceSourceFlag::Quiet;
    s[2].source.flags = s[2].source.flags | engine::res::ResourceSourceFlag::Quiet;
    s[3].source.pHeap = nullptr;
    char audio[] = "Audio";   // the same bytes, another string
    engine::res::ClearCachesTag tag = {nullptr, 7, audio};
    engine::JobRunMessage::Info info = {reinterpret_cast<u64>(&tag)};
    engine::res::ResourceSource counted = {};
    engine::res::HeapHeader allocator = {};
    f.units[0].pSource = &counted;
    f.units[0].pAllocator = reinterpret_cast<sead::Heap*>(&allocator);
    NN_TEST_CHECK(mgr.countUnits.Push(1));
    NN_TEST_CHECK(mgr.ClearCaches(info) && g_AllocatorSettles == 1 && mgr.countUnits.Pop(nullptr, true) == 0);
    NN_TEST_CHECK(g_SourceCasts == 3 && g_pCastHeaps[0] == &infos[2] && g_pCastHeaps[1] == &infos[0] && g_pCastHeaps[2] == nullptr);
    // the first quiet one lets a unit go: the last cleared
    engine::res::UnitTable table = {};
    MakeCached(f.units[1], table);
    s[2].source.unheld.pushBack(&f.units[1]);
    g_SourceCasts = 0;
    NN_TEST_CHECK(mgr.ClearCaches(info) && g_SourceCasts == 1 && f.units[1].status == engine::res::UnitStatus::Unloaded);
    // any name: every one, the quiet first, until the last lets a unit go
    MakeCached(f.units[2], table);
    s[3].source.unheld.pushBack(&f.units[2]);
    g_SourceCasts = 0;
    tag.pName = "";
    NN_TEST_CHECK(mgr.ClearCaches(info) && g_SourceCasts == 4 && g_pCastHeaps[0] == &infos[1] && g_pCastHeaps[1] == &infos[2]);
    NN_TEST_CHECK(g_pCastHeaps[2] == &infos[0] && g_pCastHeaps[3] == nullptr && f.units[2].status == engine::res::UnitStatus::Unloaded);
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
        NN_TEST_CHECK(scope.pMgr == &mgr && scope.saved.pUnit == &f.units[1] && scope.saved.kind == engine::res::LoadArgKind::Shared);
        NN_TEST_CHECK(threadPack.pUnit == &f.units[2] && threadPack.kind == engine::res::LoadArgKind::Shared);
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
        NN_TEST_CHECK(scope.pMgr == &mgr && scope.saved.pUnit == nullptr && scope.saved.flags == engine::res::HandleFlag::Idle);
        NN_TEST_CHECK(none.pUnit == &f.units[2]);
        scope.Leave();
        NN_TEST_CHECK(scope.pMgr == nullptr && none.pUnit == nullptr && scope.saved.flags == engine::res::HandleFlag::Idle);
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
    unit.status = engine::res::UnitStatus::SetUpFailed;
    NN_TEST_CHECK(!unit.Make(nullptr) && unit.finishers == 2 && f.paths[0][7] == '\0');
    unit.status = engine::res::UnitStatus::MakeFailed;
    NN_TEST_CHECK(!unit.Make(nullptr));
    unit.status = engine::res::UnitStatus::Ready;
    NN_TEST_CHECK(unit.Make(nullptr) && unit.finishers == 4);
    unit.finishers = 0;   // the first: made (no resource: failed)
    unit.status = engine::res::UnitStatus::Read;
    NN_TEST_CHECK(!unit.Make(nullptr) && unit.status == engine::res::UnitStatus::MakeFailed && unit.finishers == 1);

    Handle threadPack;
    MakeReady(threadPack, f.units[1]);
    SetThreadPack(&threadPack);
    ResourceUnit& second = f.units[3];
    MakeReady(second.packHandle, f.units[2]);
    second.pPackResource = reinterpret_cast<engine::res::PackResource*>(uintptr_t{0x70});
    second.status = engine::res::UnitStatus::Read;
    engine::JobRunMessage::Info info = {reinterpret_cast<u64>(&second), 0, 0};
    NN_TEST_CHECK(engine::res::RunSecondJobOfTag(info));
    NN_TEST_CHECK(second.finishers == 1 && second.status == engine::res::UnitStatus::MakeFailed && second.pPackResource == nullptr);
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
    handle.ticket.state = engine::JobTicketState::Pending;
    handle.pUnit = &unit;
    NN_TEST_CHECK(handle.WaitLoad());
    NN_TEST_CHECK(handle.ticket.pJob == nullptr && g_QueueLocks == 3 && g_JobRuns == 0 && f.paths[0][7] == '\0');
    handle.ticket.state = engine::JobTicketState::None;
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
    engine::res::UnitHeap* const pHeap = reinterpret_cast<engine::res::UnitHeap*>(uintptr_t{0x40});
    engine::res::UnitHeap* const pOwnHeap = reinterpret_cast<engine::res::UnitHeap*>(uintptr_t{0x48});
    {
        ResetCounts();
        Fixture f;
        Handle handle;
        handle.status = static_cast<engine::res::HandleStatus>(0x10);   // (past NoUnit: reported as it is)
        handle.FinishUnit(pHeap);
        NN_TEST_CHECK(g_Reports == 1 && g_LastReport == static_cast<engine::res::HandleStatus>(0x10));
        handle.kind = engine::res::LoadArgKind::Shared;
        handle.FinishUnit(pHeap);
        NN_TEST_CHECK(g_Reports == 1);
    }
    {
        // a later finisher: the first's outcome
        ResetCounts();
        Fixture f;
        ResourceUnit& unit = f.units[0];
        unit.finishers = 1;
        unit.status = engine::res::UnitStatus::SettingUp;
        Handle handle;
        Fixture::Hold(handle, unit, 1);
        handle.status = engine::res::HandleStatus::Queued;
        handle.FinishUnit(pHeap);
        NN_TEST_CHECK(handle.status == engine::res::HandleStatus::Loaded && handle.pUnit == &unit && unit.finishers == 2 && f.paths[0][7] == '\0');
        unit.status = engine::res::UnitStatus::SetUpFailed;
        handle.status = engine::res::HandleStatus::Queued;
        handle.FinishUnit(pHeap);
        NN_TEST_CHECK(handle.status == engine::res::HandleStatus::UnitFailed && g_LastReport == engine::res::HandleStatus::UnitFailed);
        NN_TEST_CHECK(handle.pUnit == nullptr && (handle.flags & engine::res::HandleFlag::StateMask) == engine::res::HandleFlag::Released);
    }
    {
        // the first finisher: a resource that is not binary is done as it is; none fails (12)
        ResetCounts();
        Fixture f;
        ResourceUnit& unit = f.units[0];
        unit.status = engine::res::UnitStatus::Read;
        Handle handle;
        Fixture::Hold(handle, unit, 1);
        handle.FinishUnit(pHeap);   // no resource
        NN_TEST_CHECK(unit.status == engine::res::UnitStatus::MakeFailed && handle.status == engine::res::HandleStatus::UnitFailed);
        s32 plain = 0;
        unit.pResource = reinterpret_cast<engine::res::Resource*>(&plain);
        unit.status = engine::res::UnitStatus::Read;
        unit.loadFlags = engine::res::UnitLoadFlag::SetUp;
        unit.unitFlags = engine::res::UnitFlag::NeedsSetUp;
        unit.finishers = 0;
        Handle other;
        Fixture::Hold(other, unit, 1);
        other.status = engine::res::HandleStatus::Queued;
        other.FinishUnit(pHeap);
        NN_TEST_CHECK(unit.status == engine::res::UnitStatus::Read && other.status == engine::res::HandleStatus::Loaded && g_Creates == 0);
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
        unit.status = engine::res::UnitStatus::Read;
        unit.loadFlags = engine::res::UnitLoadFlag::SetUp;
        unit.unitFlags = engine::res::UnitFlag::NeedsSetUp | engine::res::UnitFlag::CountLater | engine::res::UnitFlag::Holds;
        unit.holders = 2;
        unit.kind = engine::res::UnitKind::OwnHeapB;
        unit.pOwnHeap = pOwnHeap;
        Handle handle;
        Fixture::Hold(handle, unit, 1);
        handle.FinishUnit(pHeap);
        NN_TEST_CHECK(g_Creates == 1 && g_pCreateHeap == pOwnHeap && unit.status == engine::res::UnitStatus::MakeFailed);
        NN_TEST_CHECK(f.countCells[0].value == 3 && unit.holders == 1 && !NN_UTIL_HAS_ANY(unit.unitFlags, engine::res::UnitFlag::Holds));
        NN_TEST_CHECK(handle.status == engine::res::HandleStatus::UnitFailed && handle.pUnit == nullptr);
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
        engine::res::HeapHeader allocator = {};
        unit.pAllocator = reinterpret_cast<sead::Heap*>(&allocator);
        unit.pSource = &source;
        unit.pResource = &binary;
        unit.status = engine::res::UnitStatus::Making;   // (made already: set up only)
        unit.loadFlags = engine::res::UnitLoadFlag::SetUp;
        unit.unitFlags = engine::res::UnitFlag::NeedsSetUp;
        Handle handle;
        Fixture::Hold(handle, unit, 1);
        handle.FinishUnit(pHeap);
        NN_TEST_CHECK(g_Creates == 0 && g_SetUps == 1 && unit.status == engine::res::UnitStatus::SetUpFailed);
        NN_TEST_CHECK(source.countedSizes[0] == 0x3000 && source.countedSizes[1] == 0x3000);
        NN_TEST_CHECK((unit.unitFlags & (engine::res::UnitFlag::CountedFirst | engine::res::UnitFlag::CountedSecond)) ==
                      (engine::res::UnitFlag::CountedFirst | engine::res::UnitFlag::CountedSecond));
        NN_TEST_CHECK(handle.status == engine::res::HandleStatus::UnitFailed);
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
    NN_TEST_CHECK(unit.unitFlags == (engine::res::UnitFlag::CountedFirst | engine::res::UnitFlag::CountedSecond));
    engine::res::HeapHeader allocator = {};
    unit.pAllocator = reinterpret_cast<sead::Heap*>(&allocator);
    g_AllocatorSize = 0x100;
    unit.unitFlags = engine::res::UnitFlag::None;
    unit.isReleased = 1;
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
    pHeap->flags = engine::res::HeapFlag::Locked;
    g_pPagedHeap = pHeap.get();
    engine::res::ResourceSource owner = {};
    owner.flags = engine::res::ResourceSourceFlag::PagedHeap;
    unit.pOwner = &owner;
    pPages[0x14 + 1] = 0x20;   // cell 3 (the high nibble of byte 1): 2 cells
    unit.pAllocator = reinterpret_cast<sead::Heap*>(page + 0x3000);
    NN_TEST_CHECK(unit.GetMemorySize() == 0x2000);
    unit.pAllocator = reinterpret_cast<sead::Heap*>(page + 0x2000);   // cell 2: none
    NN_TEST_CHECK(unit.GetMemorySize() == 0);
    pPages[0x14 + 7] = 0x22;   // cells 14 and 15: 2 each
    unit.pAllocator = reinterpret_cast<sead::Heap*>(page + 0xe000);
    NN_TEST_CHECK(unit.GetMemorySize() == 0x2000);
    unit.pAllocator = reinterpret_cast<sead::Heap*>(page + 0xf000);   // past the page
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
    unit.pAllocator = reinterpret_cast<sead::Heap*>(pPages);
    NN_TEST_CHECK(unit.GetMemorySize() == 0x50000);
    unit.unitFlags = engine::res::UnitFlag::CountedFirst;
    unit.isReleased = 0;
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
        defaults[i].compression = i + 1;
    }
    engine::res::ExtensionEntry packEntries[2] = {};
    packEntries[0].name.copy("bfres");
    packEntries[0].compression = 9;
    packEntries[1].name.copy("byml");
    packEntries[1].compression = 8;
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
        return pEntry != nullptr ? pEntry->compression : -1;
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
    void Set(const char* pName, s32 sizeExtra, s32 alignment, u8 noSetUp) {
        new (&Get().name) sead::BufferedSafeString(name, sizeof(name));
        Get().name.copy(pName);
        name[sizeof(name) - 1] = 'x';   // the table ends it in its buffer itself
        Get().sizeExtra = sizeExtra;
        Get().alignment = alignment;
        Get().heapKind = 3;
        Get().secondPairsThread = 4;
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
        registry.list.init();
    }
    void Register(s32 i, const void* pFactory) {
        nodes[i].data = static_cast<const engine::res::Factory*>(pFactory);
        registry.list.pushBack(nodes[i]);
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
    f.table.pReplacedFactory = reinterpret_cast<const engine::res::Factory*>(&factories[6]);
    f.table.pReplacement = reinterpret_cast<const engine::res::Factory*>(&replacement);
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
    NN_TEST_CHECK(bfres.pFactory == reinterpret_cast<const engine::res::Factory*>(&factories[0]) && bfres.sizeExtra == 0x10 && bfres.alignment == 0x100);
    NN_TEST_CHECK(bfres.heapKind == 3 && bfres.secondPairsThread == 4 && bfres.noSetUp == 0 && f.entries[1]->noSetUp == 1);
    const engine::res::FactoryEntry& zs = *f.entries[2];   // not a resource factory: the defaults
    NN_TEST_CHECK(zs.pFactory == reinterpret_cast<const engine::res::Factory*>(&factories[2]) && zs.sizeExtra == 8 && zs.alignment == 0 && zs.heapKind == 2 && zs.secondPairsThread == 0);
    NN_TEST_CHECK(f.entries[6]->pFactory == reinterpret_cast<const engine::res::Factory*>(&replacement) && f.entries[6]->alignment == 0x1000);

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
    NN_TEST_CHECK(f.Find("x.e11w2")->pFactory == reinterpret_cast<const engine::res::Factory*>(&factories[4]));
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

void TestPathString() {
    engine::res::FixedPathString<8> path;
    NN_TEST_CHECK(path.length == 0 && path.capacity == 8 && path.pString[0] == '\0');
    path.Assign("Pack/T");
    NN_TEST_CHECK(path.length == 6 && std::strcmp(path.pString, "Pack/T") == 0);
    path.Append(".szs");   // cut to the capacity
    NN_TEST_CHECK(path.length == 7 && std::strcmp(path.pString, "Pack/T.") == 0);
    path.Cut(1);
    NN_TEST_CHECK(path.length == 6 && std::strcmp(path.pString, "Pack/T") == 0);
    path.Assign("a/very/long/path");
    NN_TEST_CHECK(path.length == 7 && std::strcmp(path.pString, "a/very/") == 0);
    path.Assign("");
    NN_TEST_CHECK(path.length == 0 && path.pString[0] == '\0');
    path.AssignBounded("xyz");
    NN_TEST_CHECK(path.length == 3 && std::strcmp(path.pString, "xyz") == 0);
    path.AssignBounded("");   // an empty path: the string as it was
    NN_TEST_CHECK(path.length == 3);
}

void TestFileSizeTable() {
    auto crc = [](const char* p) {
        u32 value = nn::util::Crc32InitialValue;
        for (; *p != '\0'; ++p) value = nn::util::UpdateCrc32(value, static_cast<u8>(*p));
        return ~value;
    };
    const char* const hashed[3] = {"Model/Link.bfres", "Pack/Title.pack", "Map/Field.bcett"};
    engine::res::FileSizeTable::HashEntry hashes[3];
    for (s32 i = 0; i < 3; ++i) hashes[i] = {crc(hashed[i]), 0x100 * (i + 1)};
    std::sort(hashes, hashes + 3, [](const auto& a, const auto& b) { return a.hash < b.hash; });
    engine::res::FileSizeTable::NameEntry names[3] = {};
    std::strcpy(names[0].name, "Collided/A.bin");
    names[0].size = 0x40;
    std::strcpy(names[1].name, "Collided/B.bin");
    names[1].size = -5;
    std::strcpy(names[2].name, "Collided/C.bin");
    names[2].size = 0x80;
    engine::res::FileSizeTable table = {};
    table.hashCount = 3;
    table.pHashes = hashes;
    table.nameCount = 3;
    table.pNames = names;
    auto find = [&](const char* pPath) { return table.Find(&pPath); };
    NN_TEST_CHECK(find("Model/Link.bfres") == 0x100 && find("Pack/Title.pack") == 0x200 && find("Map/Field.bcett") == 0x300);
    NN_TEST_CHECK(find("Collided/A.bin") == 0x40 && find("Collided/C.bin") == 0x80);
    NN_TEST_CHECK(find("Collided/B.bin") == 0);   // a negative size: none
    NN_TEST_CHECK(find("Missing/File") == 0 && find("") == 0);
    table.hashCount = 1;
    table.nameCount = 1;
    NN_TEST_CHECK(find(hashed[0]) == (hashes[0].hash == crc(hashed[0]) ? hashes[0].size : 0));
    NN_TEST_CHECK(find("Collided/A.bin") == 0x40 && find("Collided/C.bin") == 0);
    table.hashCount = 0;
    table.nameCount = 0;
    NN_TEST_CHECK(find("Collided/A.bin") == 0);
}

void TestFindOwnSource() {
    engine::res::ResourceListener listener = {};
    engine::res::ResourceSource sources[5] = {};
    engine::res::SourceQuery query = {"x", 0x80000, 0};
    NN_TEST_CHECK(listener.FindOwnSource(query) == nullptr);
    listener.pDefaultSource = &sources[0];
    NN_TEST_CHECK(listener.FindOwnSource(query) == &sources[0]);
    listener.pLargeSource = &sources[1];
    NN_TEST_CHECK(listener.FindOwnSource(query) == &sources[0]);   // the large one alone: the default
    listener.pSmallSource = &sources[2];
    NN_TEST_CHECK(listener.FindOwnSource(query) == &sources[2]);
    query.size = 0x80001;
    NN_TEST_CHECK(listener.FindOwnSource(query) == &sources[1]);
    query.prefersAlt = 1;
    NN_TEST_CHECK(listener.FindOwnSource(query) == &sources[1]);   // no alternative: as the others
    listener.pAltSource = &sources[3];
    NN_TEST_CHECK(listener.FindOwnSource(query) == &sources[3]);
    query.prefersAlt = 0;
    listener.pSource = &sources[4];
    NN_TEST_CHECK(listener.FindOwnSource(query) == &sources[4]);
}

}  // namespace

engine::res::ResourceMgr* engine::res::s_pResourceMgr = nullptr;
static engine::res::ResourceListener s_TestListener;
engine::res::ResourceListener* engine::res::s_pResourceListener = &s_TestListener;

namespace engine {
void WaitForChange(nn::os::AtomicRef<u64>, u64&, u64) {}
void WakeWaiters(nn::os::AtomicRef<u64>, u64&) { ++g_Wakes; }
}  // namespace engine
namespace engine::res {
const ResourceFactory* CastFactory(const Factory* pFactory) {
    const auto* pFake = reinterpret_cast<const FakeFactory*>(pFactory);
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
void UnitHeap::Finalize() {
    ++g_Destroys;
    g_pDestroyed = this;
}
BinaryResource* CastBinaryResource(Resource* pResource) {
    return g_pBinary != nullptr && pResource == g_pBinary ? g_pBinary : nullptr;
}
BinaryResource* CastUnitResource(Resource* pResource) { return CastBinaryResource(pResource); }
PagedHeap* CastPagedHeap(sead::Heap*) { return g_pPagedHeap; }
PagedHeap* CastSourcePagedHeap(sead::Heap*) { return g_pPagedHeap; }
bool BinaryResource::SetUp() {
    ++g_SetUps;
    g_pSetUpHeap = pHeap;
    return g_SetUpResult;
}
bool BinaryResource::Create(void* pFileData, u32 fileSize, sead::Heap*) {
    ++g_Creates;
    g_pCreateHeap = pHeap;
    NN_TEST_CHECK(pFileData == pData && fileSize == size);
    return g_CreateResult;
}
void ResourceListener::OnStatus(HandleStatus status, const char* const* ppPath, s32) {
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
        handle.status = engine::res::HandleStatus::NoUnit;
    }
    if (g_PackUsersAfterJob >= 0) engine::res::s_pResourceMgr->packUsers = g_PackUsersAfterJob;
}
void Job::RunQueued() {
    ++g_JobRuns;
    g_pRunJob = this;
    if (g_pWaitHandle != nullptr) g_pWaitHandle->pUnit = nullptr;
}
void JobRunListener::Tell(JobRunMessage& message) {
    g_pToldListener = this;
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
bool ChangeUnitHolders(ResourceUnit& unit, s32 count) {
    ++g_HolderChanges;
    g_HolderCount = count;
    unit.holders = g_HoldersAfter;
    return true;
}
void QueueUnitRelease(ResourceMgr& mgr, ResourceUnit& unit) {
    ++g_UnitReleases;
    g_pReleaseMgr = &mgr;
    g_pReleasedUnit = &unit;
}
bool ResourceUnit::TakeBack() {
    ++g_TakeBacks;
    return false;
}
void ResourceUnit::LeaveTree() { ++g_TreeLeaves; }
s32 CancelJob(engine::JobQueue*, engine::Job*, bool) {
    ++g_Cancels;
    return g_CancelAnswer;
}
bool BinaryResource::CleanUp() {
    ++g_CleanUps;
    return g_CleanUpResult;
}
void BinaryResource::Finalize() {
    ++g_Finalizes;
    g_pFinalizeHeap = sead::GetCurrentHeap();
}
void Resource::Destroy() {
    ++g_ResourceDestroys;
    g_pDestroyHeap = sead::GetCurrentHeap();
}
void UnitHeap::Destroy() { ++g_HeapDestroys; }
sead::Heap* CastSourceHeap(sead::Heap* pHeap) {
    if (g_SourceCasts < 8) g_pCastHeaps[g_SourceCasts] = pHeap;
    ++g_SourceCasts;
    return nullptr;
}
nn::os::MutexType s_UnitTreeMutex;
}  // namespace engine::res
namespace sead {
u64 Heap::GetSize() const { return g_AllocatorSize; }
bool Heap::IsInside(const void*) { return g_HeapHoldsAnswer; }
u64 Heap::DestroyToParent(s32) {
    ++g_HeapReleases;
    g_pReleasedAllocator = this;
    return g_HeapReleaseAnswer;
}
u64 Heap::GetMaxAllocatableSize(s32 alignment) {
    g_AllocatableAlignment = alignment;
    return g_Allocatable;
}
u64 Heap::Adjust() {
    ++g_AllocatorSettles;
    g_pSettledAllocator = this;
    return 0;
}
}  // namespace sead
const char engine::pEmptyString[] = "";
const char engine::pUnloadJobName[] = "Unload";
const char engine::pUnloadForSyncJobName[] = "Unload(ForSync)";
const char engine::pLoadForSyncJobName[] = "Load(ForSync)";
const char engine::pClearCacheJobName[] = "ClearCache";
const char engine::pClearCachesJobName[] = "ClearCaches";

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
    TestClearSourceCache();
    TestUnloadResource();
    TestTeardown();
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
    TestPathString();
    TestFileSizeTable();
    TestFindOwnSource();
    TestFactories();
    return nn::test::g_Failures == 0 ? 0 : 1;
}
