#pragma once

#include "engine/engine_Boundary.h"
#include "nn/types.h"

namespace gsys {

/// An arena's slot, by arena and by core: a visible list's entries start at its arena's cursor (cull_arena_commit moves
/// it past them), a render job's scratch at its core's
struct ArenaSlot {
    u32 unk00 = 0;        // +0x00: read from the next slot: added to the scratch size
    u32 unk04 = 0;        // +0x04
    u32 unk08 = 0;        // +0x08
    u32 reserved0c = 0;   // +0x0c
    u64 cursor = 0;       // +0x10
};
static_assert(sizeof(ArenaSlot) == 0x18);
static_assert(NN_OFFSETOF(ArenaSlot, cursor) == 0x10);

/// The arenas' slots (an engine global)
__attribute__((weak)) extern ArenaSlot* s_pArenaSlots;

/// The arenas as their object (0xd0 bytes, s_pArenaSlots' object: ArenaSlot views it from its start): six arenas over one
/// block of memory
struct Arenas {
    static constexpr s32 Count = 6;
    struct Arena {
        u64 start = 0;    // +0x00
        u64 cursor = 0;   // +0x08
        u32 size = 0;     // +0x10
        u32 limit = 0;    // +0x14: the system task's arena size
    };
    static_assert(sizeof(Arena) == 0x18);

    const void* pVirtuals = nullptr;   // +0x00
    Arena arenas[Count];               // +0x08
    void* pMemory = nullptr;           // +0x98
    u32 memorySize = 0;                // +0xa0
    u32 mostUsed = 0;                  // +0xa4: the most an arena used
    u32 totalUsed = 0;                 // +0xa8: and all of them

    /// Each arena over the memory again (split: a sixth of it each, aligned down to 0x40; else the whole of it each),
    /// what they used kept
    GUEST_REPLACE(gsys_arenas_reset) void Reset(bool split);
};
static_assert(NN_OFFSETOF(Arenas, arenas) == 0x08);
static_assert(NN_OFFSETOF(Arenas, pMemory) == 0x98);
static_assert(NN_OFFSETOF(Arenas, memorySize) == 0xa0);
static_assert(sizeof(Arenas) == 0xb0);

}  // namespace gsys
