// The resource system's handles and units (engine_Resource.cpp): a handle let go, its unit back on the manager's free
// ring when it was the last holder; the ticket's wait and release; the ring's positions, laps and a full ring; the
// handle's queries (settled, done, failed, ready), its update and its report
#include <atomic>
#include <cstring>
#include <memory>

#include "engine/engine_Resource.h"
#include "nn/os/os_Thread.h"
#include "sead/sead_SafeString.h"
#include "test_harness.h"

namespace {

s32 g_TicketWaits = 0;
s32 g_TicketReleases = 0;
s32 g_Wakes = 0;
engine::res::ResourceUnit* g_pClearOnWait = nullptr;   // (a handle whose unit the wait takes)
engine::res::Handle* g_pWaitHandle = nullptr;
s32 g_Reports = 0;
s32 g_LastReport = -100;
const char* g_pLastPath = nullptr;
s32 g_Finishes = 0;
s32 g_Requests = 0;
const char* g_pRequestPath = nullptr;
const engine::res::LoadArg* g_pRequestArg = nullptr;
engine::res::ResourceUnit* g_pRequestUnit = nullptr;
sead::Heap* g_pFinishHeap = nullptr;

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
    char paths[kUnits][8] = {};

    Fixture() {
        std::memset(pMgr.get(), 0, sizeof(ResourceMgr));
        pMgr->unitCount = kUnits;
        pMgr->pUnits = units;
        pMgr->freeUnits.capacity = kRing;
        pMgr->freeUnits.pCells = cells;
        for (s32 i = 0; i < kRing; ++i) cells[i].sequence = static_cast<u64>(i);   // empty: each cell's first position
        for (s32 i = 0; i < kUnits; ++i) {
            std::memset(paths[i], 'p', sizeof(paths[i]));   // unterminated: the report ends it
            units[i].pPath = paths[i];
            units[i].pathCapacity = sizeof(paths[i]);
        }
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

void ResetCounts() {
    g_TicketWaits = 0;
    g_TicketReleases = 0;
    g_Wakes = 0;
    g_pClearOnWait = nullptr;
    g_pWaitHandle = nullptr;
    g_Reports = 0;
    g_LastReport = -100;
    g_pLastPath = nullptr;
    g_Finishes = 0;
    g_pFinishHeap = nullptr;
    g_Requests = 0;
    g_pRequestPath = nullptr;
    g_pRequestArg = nullptr;
    g_pRequestUnit = nullptr;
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
    unit.loadState = 2;
    NN_TEST_CHECK(!handle.IsLoadDone());
    unit.loadState = ResourceUnit::Load_Settling;
    NN_TEST_CHECK(handle.IsLoadDone());
    unit.loadState = 0;
    unit.status = ResourceUnit::Status_Reading;
    NN_TEST_CHECK(!handle.IsLoadDone());
    unit.loadState = ResourceUnit::Load_Done;
    NN_TEST_CHECK(handle.IsLoadDone());
    unit.loadState = 0;
    // a loader thread does not wait for the reading
    nn::os::SetTlsValue(nn::os::TlsSlot{0}, 0x1800);
    NN_TEST_CHECK(handle.IsLoadDone());
    unit.loadState = 3;
    NN_TEST_CHECK(!handle.IsLoadDone());
    nn::os::SetTlsValue(nn::os::TlsSlot{0}, 0x2001);
    unit.loadState = 0;
    NN_TEST_CHECK(!handle.IsLoadDone());
    // the second state instead of the status
    unit.flags04 = ResourceUnit::Flag04_SecondState;
    unit.secondState = 2;
    NN_TEST_CHECK(!handle.IsLoadDone());
    unit.secondState = ResourceUnit::Load_Settling;
    NN_TEST_CHECK(handle.IsLoadDone());
    // a final handle is not done again; the ticket's pending job comes first
    handle.flags |= Handle::Flag_Done;
    NN_TEST_CHECK(!handle.IsLoadDone());
    handle.flags &= static_cast<u8>(~Handle::Flag_Done);
    s32 job = 0;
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
        f.units[0].status = ResourceUnit::Status_Read;
        NN_TEST_CHECK(handle.Update(pHeap));
        NN_TEST_CHECK(g_Finishes == 1 && g_pFinishHeap == pHeap);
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
        f.units[3].loadState = ResourceUnit::Load_Done;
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
        NN_TEST_CHECK(handle.Load(path, nullptr, &status) == nullptr);   // asked: not final yet
        NN_TEST_CHECK(g_Requests == 1 && std::strcmp(g_pRequestPath, "Model/A.bfres") == 0 && g_pRequestArg == nullptr);
        NN_TEST_CHECK(handle.flags == (Handle::Flag_Requested | 0));
        NN_TEST_CHECK(handle.kind == engine::res::LoadArg::Kind_File);
        NN_TEST_CHECK(status == Handle::Status_NoUnit);
        // asked again: busy, nothing asked of the manager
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
        // a request that gives a ready unit: the resource at once once final (the manager's request updates it)
        ResetCounts();
        g_pRequestUnit = &unit;
        engine::res::LoadArg arg;
        arg.kind = 2;
        Handle handle;
        NN_TEST_CHECK(handle.Load(path, &arg, &status) == nullptr);   // (the stub does not make it final)
        NN_TEST_CHECK(g_pRequestArg == &arg && handle.kind == 2 && status == 4);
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
        // a shared argument whose handle has no unit: the manager's request
        Handle empty;
        arg.pShared = &empty;
        Handle other;
        other.Load(path, &arg, nullptr);
        NN_TEST_CHECK(g_Requests == 1 && other.kind == engine::res::LoadArg::Kind_Shared);
        handle.pUnit = nullptr;
        owner.pUnit = nullptr;
    }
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
void WaitTicket(ResourceTicket&) {
    ++g_TicketWaits;
    if (g_pWaitHandle != nullptr) g_pWaitHandle->pUnit = nullptr;
}
void ReleaseTicket(ResourceTicket&) { ++g_TicketReleases; }
void RequestLoad(ResourceMgr* pMgr, Handle& handle, const sead::SafeString& path, const LoadArg* pArg) {
    ++g_Requests;
    g_pRequestPath = path.cstr();
    g_pRequestArg = pArg;
    NN_TEST_CHECK(pMgr == s_pResourceMgr);
    if (g_pRequestUnit != nullptr) {
        handle.pUnit = g_pRequestUnit;
        handle.status = 4;
    } else {
        handle.status = Handle::Status_NoUnit;
    }
}
void FinishUnit(Handle&, sead::Heap* pHeap) {
    ++g_Finishes;
    g_pFinishHeap = pHeap;
}
void ResourceListener::OnStatus(s32 status, const char* const* ppPath, s32) {
    ++g_Reports;
    g_LastReport = status;
    g_pLastPath = *ppPath;
}
}  // namespace engine::res

int main() {
    TestUnloadLastHolder();
    TestUnloadSharedAndForeign();
    TestFreeRing();
    TestTicket();
    TestNoManager();
    TestSettled();
    TestFailedAndReady();
    TestUpdate();
    TestReport();
    TestLoad();
    return nn::test::g_Failures == 0 ? 0 : 1;
}
