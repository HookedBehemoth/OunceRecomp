// The resource system's handles and units (engine_Resource.cpp): a handle let go, its unit back on the manager's free
// ring when it was the last holder; the ticket's wait and release; the ring's positions, laps and a full ring
#include <atomic>
#include <cstring>
#include <memory>

#include "engine/engine_Resource.h"
#include "test_harness.h"

namespace {

s32 g_TicketWaits = 0;
s32 g_TicketReleases = 0;
s32 g_Wakes = 0;
engine::res::ResourceUnit* g_pClearOnWait = nullptr;   // (a handle whose unit the wait takes)
engine::res::Handle* g_pWaitHandle = nullptr;

using engine::res::Handle;
using engine::res::ResourceMgr;
using engine::res::ResourceUnit;
using engine::res::UnitRing;

constexpr s32 kUnits = 4;
constexpr s32 kRing = 4;

struct Fixture {
    std::unique_ptr<ResourceMgr> pMgr = std::make_unique<ResourceMgr>();
    ResourceUnit units[kUnits] = {};
    UnitRing::Cell cells[kRing] = {};

    Fixture() {
        std::memset(pMgr.get(), 0, sizeof(ResourceMgr));
        pMgr->unitCount = kUnits;
        pMgr->pUnits = units;
        pMgr->freeUnits.capacity = kRing;
        pMgr->freeUnits.pCells = cells;
        for (s32 i = 0; i < kRing; ++i) cells[i].sequence = static_cast<u64>(i);   // empty: each cell's first position
        engine::res::s_pResourceMgr = pMgr.get();
    }
    ~Fixture() { engine::res::s_pResourceMgr = nullptr; }

    static void Hold(Handle& handle, ResourceUnit& unit, s32 users) {
        handle.flags = 2;   // requested
        handle.pUnit = &unit;
        unit.users = users;
    }
};

void ResetCounts() {
    g_TicketWaits = 0;
    g_TicketReleases = 0;
    g_Wakes = 0;
    g_pClearOnWait = nullptr;
    g_pWaitHandle = nullptr;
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
    NN_TEST_CHECK(g_TicketWaits == 0);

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

// A pending load's ticket: waited for first; when the wait leaves no unit, status 0xf; Finalize waits again and lets
// the job go when it has a queue
void TestTicket() {
    ResetCounts();
    Fixture f;
    s32 job = 0;
    s32 queue = 0;
    {
        Handle handle;
        Fixture::Hold(handle, f.units[3], 0);
        handle.ticket.pJob = &job;
        handle.ticket.pQueue = &queue;
        handle.Unload();
        NN_TEST_CHECK(g_TicketWaits == 1);
        NN_TEST_CHECK(f.pMgr->freeUnits.tail == 1);
        NN_TEST_CHECK(f.cells[0].value == 4);
        handle.Finalize();
        NN_TEST_CHECK(g_TicketWaits == 2);
        NN_TEST_CHECK(g_TicketReleases == 1);
        handle.ticket.pJob = nullptr;   // (the destructor's Finalize: nothing more)
    }
    NN_TEST_CHECK(g_TicketWaits == 2);

    ResetCounts();
    Handle cleared;
    Fixture::Hold(cleared, f.units[1], 0);
    cleared.ticket.pJob = &job;
    g_pWaitHandle = &cleared;   // the job's end takes the unit away
    cleared.Unload();
    NN_TEST_CHECK(cleared.status == Handle::Status_NoUnit);
    NN_TEST_CHECK(f.pMgr->freeUnits.tail == 1);
    cleared.ticket.pJob = nullptr;

    // no queue: waited, not released
    ResetCounts();
    Handle noQueue;
    noQueue.ticket.pJob = &job;
    noQueue.Finalize();
    NN_TEST_CHECK(g_TicketWaits == 1);
    NN_TEST_CHECK(g_TicketReleases == 0);
    noQueue.ticket.pJob = nullptr;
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

}  // namespace

engine::res::ResourceMgr* engine::res::s_pResourceMgr = nullptr;

namespace engine {
void WaitForChange(std::atomic_ref<u64>, u64&, u64) {}
void WakeWaiters(std::atomic_ref<u64>, u64&) { ++g_Wakes; }
}  // namespace engine
namespace engine::res {
void WaitTicket(ResourceTicket&) {
    ++g_TicketWaits;
    if (g_pWaitHandle != nullptr) g_pWaitHandle->pUnit = nullptr;
}
void ReleaseTicket(ResourceTicket&) { ++g_TicketReleases; }
}  // namespace engine::res

int main() {
    TestUnloadLastHolder();
    TestUnloadSharedAndForeign();
    TestFreeRing();
    TestTicket();
    TestNoManager();
    return nn::test::g_Failures == 0 ? 0 : 1;
}
