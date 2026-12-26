#pragma once
// The actors of the rooms that cannot be seen from where the camera is go away (game::PrecomputedCulling's lists)

#include "game/game_ActorModelFade.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"

namespace game {

/// A room of the map: a turned box
struct Room {
    static constexpr u8 Flag_Off = 1u << 3;

    nn::util::Float4 toBox[4];              // +0x00: by column: from the world to a box from -0.5 to 0.5
    nn::util::Float4 center;                // +0x40: w 0
    u64 id;                                 // +0x50: its hash in the culling's lists
    u8 reserved58[8];
    f32 radius2;                            // +0x60: of the sphere around it
    s16 next;                               // +0x64: of the same list; negative: none
    u8 reserved66[6];
    u8 flags;                               // +0x6c
    u8 reserved6d[3];

    bool Contains(const nn::util::Float3& position) const;
};
static_assert(sizeof(Room) == 0x70);
static_assert(NN_OFFSETOF(Room, radius2) == 0x60);

/// The scene's rooms (its component 29)
struct RoomMap {
    static constexpr u8 Flag_KeepsDemoActors = 1u << 0;   // also in a demo that ends
    static constexpr u8 Flag_SkipsAll = 3u;               // both bits: see ActorModelUnitA::RoomFlag_Skipped

    u8 reserved000[0x4e0];
    const Room* pRooms;                     // +0x4e0
    u8 reserved4e8[0x4f8 - 0x4e8];
    s32 listCount;                          // +0x4f8
    const s16* pFirstRooms;                 // +0x500: of each list; negative: none
    u8 reserved508[0x528 - 0x508];
    u32 revision;                           // +0x528: another one when the rooms change
    u8 reserved52c[0x5d0 - 0x52c];
    u8 flags;                               // +0x5d0

    /// The id of the first room that holds the position, or 0
    u64 FindRoom(const nn::util::Float3& position) const;
};
static_assert(NN_OFFSETOF(RoomMap, listCount) == 0x4f8);
static_assert(NN_OFFSETOF(RoomMap, revision) == 0x528);
static_assert(NN_OFFSETOF(RoomMap, flags) == 0x5d0);

extern const void* pRoomMapType;

/// Where an actor's room is looked for on another thread
struct ActorRoomQuery {
    enum State : s32 {
        State_Ready = 0,
        State_Writing = 1,      // above 0: at work
        State_Done = -1,
        State_Unused = -2,
    };

    u8 reserved00[8];
    s32 state;                              // +0x08: State
    nn::util::Float3 position;              // +0x0c
    nn::util::Float3 up;                    // +0x18

    /// Asks for the position's room, unless one is asked for
    void Ask(const nn::util::Float3& newPosition, const nn::util::Float3& newUp);
};
static_assert(NN_OFFSETOF(ActorRoomQuery, position) == 0x0c);
static_assert(NN_OFFSETOF(ActorRoomQuery, up) == 0x18);

/// The actor stopped while its room cannot be seen; its room found again every tenth frame when it has moved
void UpdateRoomCulling(ActorFadeOwner& actor);

}  // namespace game
