#pragma once

#include "game/game_ActorJudge.h"
#include "nn/os/os_Mutex.h"
#include "nn/types.h"

namespace game {

/// The collected placements of one type (a free one holds the next free one)
union PreActorGroup {
    static constexpr u16 CountMask = 0x3fff;
    static constexpr u16 Flag_HasParents = 0x8000;

    struct Range {
        u16 typeIndex;       // +0x0
        u16 first;           // +0x2: its first placement in the collected list
        u16 countAndFlags;   // +0x4
        u16 parentsBefore;   // +0x6: the placements with a parent in the groups before it
    };

    Range range;
    PreActorGroup* pNextFree;
};
static_assert(sizeof(PreActorGroup) == 8);

/// The pre-actors' renderer, the part that groups the displayed placements by type
class PreActorRenderer {
public:
    /// The collected placements by type, then by address, both descending
    void SortSlots();
    /// A group for each type
    void GroupSlots();

    u8 reserved000[0x5a8] = {};
    nn::os::MutexType mutex;             // +0x5a8
    s32 slotCount = 0;                   // +0x5c8
    s32 slotCapacity = 0;                // +0x5cc
    ActorSlot** ppSlots = nullptr;       // +0x5d0: the collected placements
    s32 groupCount = 0;                  // +0x5d8
    s32 groupCapacity = 0;               // +0x5dc
    PreActorGroup** ppGroups = nullptr;  // +0x5e0
    PreActorGroup* pFreeGroups = nullptr;   // +0x5e8

private:
    void AddGroup(u32 typeIndex, s32 first, s32 count, bool hasParents, s32 parentsBefore);
};
static_assert(NN_OFFSETOF(PreActorRenderer, mutex) == 0x5a8);
static_assert(NN_OFFSETOF(PreActorRenderer, ppSlots) == 0x5d0);
static_assert(NN_OFFSETOF(PreActorRenderer, pFreeGroups) == 0x5e8);

}  // namespace game
