#pragma once
// The game's state that the graphics read: the console's mode and the named flags

#include "nn/types.h"

namespace gsys {

/// How the console runs
enum class ConsoleKind : u32 {
    Handheld = 0,
    Docked = 1,
};

/// The mode the console runs in (the game's singleton)
struct ConsoleMode {
    u8 reserved00[0x20] = {};
    ConsoleKind mode = ConsoleKind::Handheld;   // +0x20
};
static_assert(NN_OFFSETOF(ConsoleMode, mode) == 0x20);
__attribute__((weak)) extern const ConsoleMode* const s_pConsoleMode;

/// The game's named flags, as bits
struct GameFlags {
    struct Table {
        const u32* pKeys = nullptr;        // +0x00: 0: none
        const u8* pBits = nullptr;         // +0x08: the bit's number, by the key's place
        u8 reserved10[4] = {};
        u32 capacity = 0;                  // +0x14
    };

    u8 reserved00[0x30] = {};
    u32 bits[4] = {};                      // +0x30
    const Table* pTable = nullptr;         // +0x40

    bool IsSet(u32 key) const {
        if (pTable == nullptr || pTable->capacity == 0) return false;
        const u32 capacity = pTable->capacity;
        const u32 start = key % capacity;
        u32 place = start;
        do {
            const u32 found = pTable->pKeys[place];
            if (found == key) return pTable->pBits != nullptr && (bits[pTable->pBits[place] >> 5] >> (pTable->pBits[place] & 31) & 1) != 0;
            if (found == 0) return false;
            place = place + 1 < capacity ? place + 1 : 0;
        } while (place != start);
        return false;
    }
};
static_assert(NN_OFFSETOF(GameFlags, pTable) == 0x40);
__attribute__((weak)) extern const GameFlags* const s_pGameFlags;

}  // namespace gsys
