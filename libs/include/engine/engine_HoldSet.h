#pragma once

#include "nn/types.h"

namespace engine {

/// The groups of what steps, which the game's pauses hold
enum class HoldGroup : u32 {   // (the hash of the group's name)
    Physics = 0x51897502,
    World = 0x5f00fb18,        // the world manager's update
    WorldApplied = 0xc67e547e, // the world's values are not in the scene, and are applied anew when the hold ends (the name is not known)
    // what the scene's task goes by (gsys::SystemTask::heldBy; the names are not known)
    TaskA = 0x278b1c12,
    TaskB = 0xefcd53e4,
    TaskC = 0xe57eb13e,
};

/// A set of them: a bit for each, by a table that every set shares
struct HoldSet {
    struct Table {
        const HoldGroup* pGroups = nullptr;   // (open addressing; 0: free)
        const u8* pBits = nullptr;
        u32 count = 0;
        u32 size = 0;
    };

    u32 bits[4] = {};
    const Table* pTable = nullptr;

    bool Holds(HoldGroup group) const {
        const s32 bit = FindBit(group);
        return bit >= 0 && (bits[bit >> 5] >> (bit & 31) & 1) != 0;
    }
    void Hold(HoldGroup group) {
        const s32 bit = FindBit(group);
        if (bit >= 0) bits[bit >> 5] |= 1u << (bit & 31);
    }

private:
    s32 FindBit(HoldGroup group) const {
        if (pTable == nullptr || pTable->pGroups == nullptr || pTable->pBits == nullptr) return -1;
        for (u32 n = 0; n < pTable->size; ++n) {
            const u32 at = (static_cast<u32>(group) % pTable->size + n) % pTable->size;
            if (pTable->pGroups[at] == HoldGroup{}) return -1;
            if (pTable->pGroups[at] == group) return pTable->pBits[at];
        }
        return -1;
    }
};
static_assert(sizeof(HoldSet) == 0x18);

}  // namespace engine
