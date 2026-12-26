#pragma once

// The game's link to a proc (an actor): what a holder of its table holds, tested and taken as the game's inlined code
// does
#include "engine/engine_Boundary.h"
#include "nn/os/os_Mutex.h"
#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"

namespace game {

struct Proc;

/// An entry of the game's table of procs
struct ProcLinkHolder {
    nn::os::MutexType mutex;      // +0x00
    nn::os::MutexType useMutex;   // +0x20: held while a proc taken from it is used
    Proc* pProc;                  // +0x40
    u32 id;                       // +0x48
    u32 unk4c;                    // +0x4c: zero again when a link with unk15 is released
    u64 useCounts;                // +0x50: the links of each of seven uses, 9 bits each (CountProcUses)

    /// Whether any link is counted for the use (a count that is not kept: no)
    bool IsUsed(s32 use) const {
        constexpr u64 NotCounted = 0x1ff;
        const u64 count = useCounts >> (use * 9) & NotCounted;
        return count != 0 && count != NotCounted;
    }

    u8 unk58;                     // +0x58: 1: unk4c is zeroed also for a proc that is gone
};
static_assert(NN_OFFSETOF(ProcLinkHolder, pProc) == 0x40);
static_assert(NN_OFFSETOF(ProcLinkHolder, id) == 0x48);
static_assert(NN_OFFSETOF(ProcLinkHolder, useCounts) == 0x50);
static_assert(NN_OFFSETOF(ProcLinkHolder, unk58) == 0x58);

/// The list of ThreadSystem::procStateLists a proc is in
enum class ProcQueueFlag : u32 {
    None = 0,
    Queued = 1u << 1,   // in one of the two in turn: in the second with Second
    Second = 1u << 2,   // without Queued: in the third
};
NN_UTIL_ENUM_FLAGS(ProcQueueFlag)

/// What the links read of a proc
struct GUEST_CLASS() Proc {
    static constexpr s32 NoHandles = -1;

    /// The numbers of its orders in ThreadSystem::procOrders (a ring)
    struct Orders {
        const s32* pIndices;
        s32 capacity;
        s32 start;
        u32 count;

        s32 Get(u32 i) const {
            const s32 index = start + static_cast<s32>(i);
            return pIndices[index < capacity ? index : index - capacity];
        }
    };

    /// sead's run-time cast: itself when it is of the type (engine::MakeTypeObject), else null
    GUEST_VIRTUAL(0x0) Proc* Cast(const void* pType);
    /// Its job in a group of a phase, or null
    const void* GetJob(u32 phase, u32 group) const { return pJobs[phase < 4 ? phase : 0][group < 8 ? group : 0]; }

    u8 reserved000[0x18];
    u32 id;                       // +0x018
    u8 reserved01c[0x2c - 0x1c];
    s32 state;                    // +0x02c
    u32 stateFlags;               // +0x030
    ProcQueueFlag queueFlags;     // +0x034
    const void* pJobs[4][8];      // +0x038
    u8 reserved138[0x1b0 - 0x138];
    ProcLinkHolder* pHolder;      // +0x1b0
    s32 handleCount;              // +0x1b8: the handles that keep it, or NoHandles
    u8 reserved1bc[0x1c8 - 0x1bc];
    Orders orders;                // +0x1c8
};
static_assert(NN_OFFSETOF(Proc, state) == 0x2c);
static_assert(NN_OFFSETOF(Proc, pJobs) == 0x38);
static_assert(NN_OFFSETOF(Proc, pHolder) == 0x1b0);
static_assert(NN_OFFSETOF(Proc, handleCount) == 0x1b8);
static_assert(NN_OFFSETOF(Proc, orders) == 0x1c8);

/// Whether the calling thread may use the proc now: while a group of procs' jobs runs, only the proc whose job this is, one
/// without a job in the group, or one with an order to it
bool IsProcOpen(const Proc& proc);
/// The proc that comes after another in its order i, or null (without the orders' lock)
Proc* GetOrderedAfter(const Proc& proc, u32 i);
/// The lock of the procs' requests, which the proc threads do not take
class ProcStateLock {
public:
    ProcStateLock();
    ~ProcStateLock();
    ProcStateLock(const ProcStateLock&) = delete;
    ProcStateLock& operator=(const ProcStateLock&) = delete;

    bool IsTaken() const { return m_IsTaken; }

private:
    bool m_IsTaken;
};
/// Puts the proc in the list whose requests are looked at next, unless its state changes right now (f_800d3db0)
void QueueProcState(Proc& proc);

/// A proc that is there and not going away: its state (+0x2c) is not one of 7 to 11
bool IsProcAlive(const Proc* pProc);

/// Whether the calling thread is one of those that test links without the holder's lock (the game's proc threads:
/// the thread system's ring, its main thread and its job threads)
bool IsProcThread();

/// The game's link (vtable s_ProcLinkVtable, 0x18 bytes)
struct ProcLink {
    static constexpr u32 NoId = 0xffffffff;

    const void* pVtable = nullptr;
    ProcLinkHolder* pHolder = nullptr;   // +0x08
    u32 id = NoId;                       // +0x10
    u8 unk14 = 1;        // 0: refers to nothing a link with 1 refers to
    u8 unk15 = 0;        // bit 0: the holder's unk4c is this link's
    u16 uses = 0;        // +0x16: a bit for each use it is counted for in the holder's useCounts

    bool IsSet() const { return id != NoId; }
    /// Set, its holder still holds it and the proc is alive; under the holder's lock unless IsProcThread
    bool IsAlive() const;
    /// The holder's lock taken and given back (what is left of a test the game's code inlines)
    void Touch() const;
    /// Refers to the proc, counted for the uses: the old link released, then linked to the proc unless it is going away.
    /// Whether it refers to a proc that is alive
    GUEST_REPLACE(event_set_link) bool SetProc(Proc* pProc, u16 newUses);
    /// Refers to what `source` refers to
    GUEST_REPLACE(event_copy_link) bool CopyFrom(const ProcLink& source, u16 newUses = 0);
    /// TakeProc under the holder's lock (unless IsProcThread): the proc, or null. *ppUseLock: the holder's use lock
    /// when the game asks for it to be held while the proc is used, else null
    Proc* Acquire(nn::os::MutexType** ppUseLock);
    /// The link released
    GUEST_REPLACE(event_release_link) void Release();
    /// The proc of TakeProc under the holder's lock, null also when the holder's use lock would have to be held
    Proc* TakeProcWithoutUse(Proc* pUser);
    /// The linked proc for pUser (null: the proc whose job this thread runs), or null. While procs' jobs run, only when
    /// the proc has no job in the step that runs or its order to pUser is set; *pNeedsUseLock is set when the holder's use
    /// lock must be held while it is used
    GUEST_REPLACE(event_acquire_link) Proc* TakeProc(Proc* pUser, u8* pNeedsUseLock);

private:
    friend class ProcHandle;

    bool IsAliveUnlocked() const;
};
static_assert(sizeof(ProcLink) == 0x18);

/// A link's proc for as long as the handle is there, when it is of the type and awake (its states 2 to 6); else null
class ProcHandle {
public:
    ProcHandle(const ProcLink& link, const void* pType);
    ~ProcHandle();
    ProcHandle(const ProcHandle&) = delete;
    ProcHandle& operator=(const ProcHandle&) = delete;

    Proc* GetProc() const { return m_pProc; }

private:
    Proc* m_pProc = nullptr;
    bool m_IsCounted = false;   // in the proc's handleCount (the proc threads need not count)
};

// The types the procs are cast to (their guarded statics) and their tables: an actor, and its base with a model
__attribute__((weak)) extern const void* pActorType;
__attribute__((weak)) extern const void* const pActorTypeVtable[];
__attribute__((weak)) extern const void* pActorBaseType;
__attribute__((weak)) extern const void* const pActorBaseTypeVtable[];

// The links' tables: their address points (a link's and the base's)
__attribute__((weak)) extern unsigned char s_ProcLinkVtable[];
__attribute__((weak)) extern unsigned char s_ProcLinkBaseVtable[];

}  // namespace game
