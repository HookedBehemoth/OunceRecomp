#pragma once
// A proc's making, on the game's thread for it

#include "engine/engine_Boundary.h"
#include "engine/engine_Resource.h"
#include "game/game_ProcLink.h"
#include "sead/sead_Heap.h"
#include "sead/sead_SafeString.h"

namespace game {

/// What a proc is made from (its class adds to it)
struct ProcMakeArg {
    sead::SafeString name;         // +0x00
    u8 reserved08[0x20 - sizeof(sead::SafeString)];
    s64 heapSize;                  // +0x20: what is wanted beyond the proc's own
    u8 reserved28[0x10];
    u8 hasPagedHeap;               // +0x38
    u8 shrinksHeap;                // +0x39: its heap keeps what the making has used
    u8 unk3a;                      // +0x3a: passed on to the heap's making
    engine::res::Handle pack;      // +0x40: the pack its resources are in
    u8 needsPack;                  // +0x68: bit 0
};
static_assert(NN_OFFSETOF(ProcMakeArg, heapSize) == 0x20);
static_assert(NN_OFFSETOF(ProcMakeArg, pack) == 0x40);
static_assert(NN_OFFSETOF(ProcMakeArg, needsPack) == 0x68);

enum class ProcMakeResult : s32 {
    Refused = 0,
    Made = 1,
    NoPack = 2,
    NoHeap = 5,
    NotMade = 6,
};

/// Makes the proc, once: its heap, what it holds, its first state. Whether it is there now
GUEST_REPLACE() bool MakeProc(Proc& proc, sead::Heap* pParent, ProcMakeArg& arg);

// The two kinds of heap a proc has (sead's heaps are not ported): (size, name, parent, alignment, direction, lock, block size,
// block alignment, the arg's unk3a)
GUEST_CALL() sead::Heap* MakeProcHeap(s64 size, const sead::SafeString& name, sead::Heap* pParent, s32 alignment, s32 direction,
                                      bool hasLock, u32 blockSize, s32 blockAlignment, u8 unk3a);
GUEST_CALL() sead::Heap* MakePagedProcHeap(s64 size, const sead::SafeString& name, sead::Heap* pParent, s32 alignment, s32 direction,
                                           bool hasLock, u32 blockSize, s32 blockAlignment, u8 unk3a);

}  // namespace game
