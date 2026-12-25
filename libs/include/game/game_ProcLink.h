#pragma once

// The game's link to a proc (an actor): what a holder of its table holds, tested and taken as the game's inlined code
// does. Copying, taking and releasing one stay the game's code
#include "engine/engine_Boundary.h"
#include "nn/os/os_Mutex.h"
#include "nn/types.h"

namespace game {

/// An entry of the game's table of procs
struct ProcLinkHolder {
    nn::os::MutexType mutex;      // +0x00
    nn::os::MutexType useMutex;   // +0x20: held while a proc taken from it is used
    void* pProc;                  // +0x40
    u32 id;                       // +0x48
};
static_assert(NN_OFFSETOF(ProcLinkHolder, pProc) == 0x40);
static_assert(NN_OFFSETOF(ProcLinkHolder, id) == 0x48);

/// A proc that is there and not going away: its state (+0x2c) is not one of 7 to 11
bool IsProcAlive(const void* pProc);

/// Whether the calling thread is one of those that test links without the holder's lock (the game's proc threads:
/// the thread system's ring, its main thread and its job threads)
bool IsProcThread();

/// The game's link (vtable s_ProcLinkVtable, 0x18 bytes)
struct ProcLink {
    static constexpr u32 NoId = 0xffffffff;

    const void* pVtable = nullptr;
    ProcLinkHolder* pHolder = nullptr;   // +0x08
    u32 id = NoId;                       // +0x10
    u8 unk14 = 1;
    u8 reserved15 = 0;
    u16 reserved16 = 0;

    bool IsSet() const { return id != NoId; }
    /// Set, its holder still holds it and the proc is alive; under the holder's lock unless IsProcThread
    bool IsAlive() const;
    /// The holder's lock taken and given back (what is left of a test the game's code inlines)
    void Touch() const;
    /// Refers to what `source` refers to (the game's code): the old link released, then linked to the source's proc
    /// when it is alive; unk16 is compared with +0x16
    GUEST_CALL(event_copy_link) bool CopyFrom(const ProcLink& source, u16 unk16 = 0);
    /// TakeProc under the holder's lock (unless IsProcThread): the proc, or null. *ppUseLock: the holder's use lock
    /// when the game asks for it to be held while the proc is used, else null
    void* Acquire(nn::os::MutexType** ppUseLock);
    /// The link released (the game's code)
    GUEST_CALL(event_release_link) void Release();
    /// The linked proc for use, or null (the game's code); *pNeedsUseLock set when the holder's use lock (+0x20) must be
    /// held while it is used
    GUEST_CALL(event_acquire_link) void* TakeProc(void* pUnk, u8* pNeedsUseLock);

private:
    bool IsAliveUnlocked() const;
};
static_assert(sizeof(ProcLink) == 0x18);

// The links' tables: their address points (a link's and the base's)
__attribute__((weak)) extern unsigned char s_ProcLinkVtable[];
__attribute__((weak)) extern unsigned char s_ProcLinkBaseVtable[];

}  // namespace game
