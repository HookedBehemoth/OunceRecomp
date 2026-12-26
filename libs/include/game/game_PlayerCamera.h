#pragma once

#include "engine/engine_Boundary.h"
#include "nn/types.h"

namespace game {

/// The camera that the player turns
struct PlayerCamera {
    enum State : u32 {
        State_Follows = 3,         // it follows Link by itself, and eases the pitch back to its rest over a couple of seconds
        State_TurnedByPlayer = 4,  // (by the right stick) the pitch stays where it was put
    };

    u8 reserved000[0x178] = {};
    f32 pitchMin = 0.0f;           // +0x178: degrees: -85 in the field
    f32 pitchMax = 0.0f;           // +0x17c: 89 in the field
    u8 reserved180[0xc] = {};
    f32 pitch = 0.0f;              // +0x18c: rises as the view tilts down
    u8 reserved190[0x14] = {};
    f32 yaw = 0.0f;                // +0x1a4: within +-180; falls as the view turns right
    u8 reserved1a8[0x5c] = {};
    State state{};                 // +0x204
    u8 reserved208[0xf8] = {};     // (more of it follows)
};
static_assert(NN_OFFSETOF(PlayerCamera, pitchMin) == 0x178);
static_assert(NN_OFFSETOF(PlayerCamera, pitch) == 0x18c);
static_assert(NN_OFFSETOF(PlayerCamera, yaw) == 0x1a4);
static_assert(NN_OFFSETOF(PlayerCamera, state) == 0x204);
static_assert(sizeof(PlayerCamera) == 0x300);

struct PlayerCameraInput {
    u8 reserved0[8] = {};
    f32 step = 0.0f;               // +0x8: the frame's
};
static_assert(NN_OFFSETOF(PlayerCameraInput, step) == 8);

/// Once a frame while that camera runs, on the game's thread. A wrap, for its body calls 93 functions of the game: the mouse turns the
/// camera first (ounce::MouseCamera), so the game's own collision, lock-on and scripted cameras still follow; and it does not run in a
/// frame without a step, by which it divides (DEVIATION(world-freeze))
GUEST_WRAP() void UpdatePlayerCamera(PlayerCamera* pCamera, const PlayerCameraInput* pInput,
                                     engine::Original<void(PlayerCamera*, const PlayerCameraInput*)> original);

}  // namespace game
