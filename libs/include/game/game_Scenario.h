#pragma once

// What the scenario commands ask of the game (games/oot/patches/scenario.cpp)
#include "engine/engine_Boundary.h"
#include "game/game_ProcLink.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"

namespace gsys {
struct EventManager;
}
namespace nn::vfx {
class System;
}

namespace game {

struct GameData;
struct GameDataStructHandle;
struct CharacterController;
struct PlayerStatusManager;

/// A character controller moved, with the physics' bookkeeping
GUEST_CALL() void MoveCharacterController(CharacterController* pController, const nn::util::Float3& position);
/// Queued, not written at once: the text outlives the call
GUEST_CALL() void SetGameDataString(const GameData* pData, const char* const* ppText, const GameDataStructHandle* pHandle, u32 member);
/// The equipment slots loaded again from PlayerStatus (flags bit 0: not)
GUEST_CALL() void ReloadPlayerEquipment(PlayerStatusManager* pManager, u32 flags);
/// The emitter set of exactly this name in any loaded resource: whether there is one
GUEST_CALL() bool FindEmitterSet(const void* pUnused, nn::vfx::System* pSystem, const char* pName, s32* pResource, s32* pSet);

/// An event's request (an EventRequestArg)
struct EventRequestArg {
    enum class Type : u32 { String = 1, Bool = 4 };
    struct Entry {
        Type type;
        char* pName;                    // +0x08: a buffer
        u32 nameCapacity;               // +0x10
        u8 reserved14[0x98 - 0x14];
        u64 value;                      // +0x98: a string's pointer, a bool
        u8 reservedA0[0xc8 - 0xa0];
    };

    u32 capacity;
    Entry* pEntries;                    // +0x0008
    u32 count;                          // +0x0010
    u8 reserved0014[0x1950 - 0x14];
    ProcLink starter;                   // +0x1950
    ProcLink link1968;                  // +0x1968
    u8 reserved1980[0x1a90 - 0x1980];
    char* pEventName;                   // +0x1a90: a buffer
    u32 eventNameCapacity;              // +0x1a98
    u8 reserved1a9c[0x1b20 - 0x1a9c];
};
static_assert(sizeof(EventRequestArg::Entry) == 0xc8);
static_assert(NN_OFFSETOF(EventRequestArg::Entry, value) == 0x98);
static_assert(NN_OFFSETOF(EventRequestArg, starter) == 0x1950);
static_assert(NN_OFFSETOF(EventRequestArg, link1968) == 0x1968);
static_assert(NN_OFFSETOF(EventRequestArg, pEventName) == 0x1a90);
static_assert(sizeof(EventRequestArg) == 0x1b20);
/// On memory that holds nothing yet
GUEST_CALL() void MakeEventRequestArg(EventRequestArg* pArg);
/// 0: refused
GUEST_CALL() u32 RequestEvent(const gsys::EventManager* pManager, EventRequestArg* pArg);

}  // namespace game
