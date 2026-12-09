#pragma once

#include <atomic>
#include <cstddef>

#include "engine/engine_Waits.h"
#include "nn/types.h"

// The engine's resource system: handles, the units that hold loaded resources, and the manager's free units
// (work/handover/asset-loading.md)

namespace engine::res {

/// A unit: one loaded (or loading) resource; the manager's array holds them
struct ResourceUnit {
    u8 unk00[0x30];
    void* pResource;   // +0x30: what was made of the file
    u8 unk38[0x94 - 0x38];
    s32 users;         // +0x94: the handles that hold it, less one
    u8 unk98[0x398 - 0x98];
};
static_assert(offsetof(ResourceUnit, pResource) == 0x30);
static_assert(offsetof(ResourceUnit, users) == 0x94);
static_assert(sizeof(ResourceUnit) == 0x398);

/// A handle's wait for the job that loads its resource (the engine's job queue)
struct ResourceTicket {
    s32 state;
    s32 waiters;
    void* pJob;     // +0x08: the job, while there is one
    void* pQueue;   // +0x10: its queue
};
static_assert(sizeof(ResourceTicket) == 0x18);

/// What a game object keeps of a resource it asked for (0x28 bytes; the game's constructor leaves flags 1, the rest 0)
struct Handle {
    static constexpr u8 StateMask = 7;
    static constexpr u8 State_Loading = 2;
    static constexpr u8 State_Released = 4;
    static constexpr u8 Flag_Requested = 1u << 1;   // (State_Loading's bit) a load was asked and not let go
    static constexpr u8 Flag_Done = 1u << 3;        // the state is final
    static constexpr s32 Status_Busy = 8;
    static constexpr s32 Status_NoUnit = 0xf;

    /// Lets the resource go: waits for a pending load's job; the unit goes back to the manager (f_801b4090)
    void Unload();
    /// Unload, then the ticket's job is waited for and let go (texres_handle_release)
    void Finalize();

    u8 flags = 1;               // +0x00: the state (bits 0..2), Flag_Requested, bit 3 the state final
    u8 kind = 0;                // +0x01: the load argument's kind
    s32 status = 0;             // +0x04
    ResourceUnit* pUnit = nullptr;   // +0x08
    ResourceTicket ticket = {};      // +0x10
};
static_assert(offsetof(Handle, status) == 0x04);
static_assert(offsetof(Handle, pUnit) == 0x08);
static_assert(offsetof(Handle, ticket) == 0x10);
static_assert(sizeof(Handle) == 0x28);

/// A ring of unit numbers (index + 1; 0 is none) many threads push to and pop from
struct UnitRing {
    static constexpr u64 BusyBit = u64{1} << 63;   // in a sequence: the cell is being popped

    struct Cell {
        u64 value;
        u64 sequence;   // the position that may be pushed (popped: one more) here
    };

    s32 capacity;   // +0x00: a power of two
    Cell* pCells;   // +0x08
    u64 head;       // +0x10
    u64 tail;       // +0x18

    /// False when it is full; waits for a cell that is still being pushed or popped
    bool Push(u64 value);

private:
    Cell& GetCell(u64 position) const;
};
static_assert(offsetof(UnitRing, pCells) == 0x08);
static_assert(sizeof(UnitRing) == 0x20);

/// The resource system's manager (one, s_pResourceMgr)
class ResourceMgr {
public:
    /// The handle's unit taken from it; when it was its last holder the unit is free again (f_80387170)
    void ReleaseUnit(Handle& handle);
    /// The unit's number in the array, -1 for one outside it
    s32 GetUnitIndex(const ResourceUnit* pUnit) const;

    u8 unk000[0x438];
    s32 unitCount;            // +0x438
    ResourceUnit* pUnits;     // +0x440
    u8 unk448[0x4d0 - 0x448];
    UnitRing freeUnits;       // +0x4d0
};
static_assert(offsetof(ResourceMgr, unitCount) == 0x438);
static_assert(offsetof(ResourceMgr, pUnits) == 0x440);
static_assert(offsetof(ResourceMgr, freeUnits) == 0x4d0);

__attribute__((weak)) extern ResourceMgr* s_pResourceMgr;

// ---- engine calls (not ported: the job queue) ----

/// Waits until the ticket's job has run (f_8071e280)
void WaitTicket(ResourceTicket& ticket);
/// Lets the ticket's job go (f_80d99030)
void ReleaseTicket(ResourceTicket& ticket);

}  // namespace engine::res
