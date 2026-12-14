#pragma once

#include "nn/types.h"

namespace gsys {

/// An arena's slot, by arena and by core: a visible list's entries start at its arena's cursor (cull_arena_commit moves
/// it past them), a render job's scratch at its core's
struct ArenaSlot {
    u32 unk00 = 0;        // +0x00: read from the next slot: added to the scratch size
    u32 unk04 = 0;        // +0x04
    u32 unk08 = 0;        // +0x08
    u32 unk0c = 0;        // +0x0c
    u64 cursor = 0;       // +0x10
};
static_assert(sizeof(ArenaSlot) == 0x18);
static_assert(NN_OFFSETOF(ArenaSlot, cursor) == 0x10);

/// The arenas' slots (an engine global)
__attribute__((weak)) extern ArenaSlot* s_pArenaSlots;

}  // namespace gsys
