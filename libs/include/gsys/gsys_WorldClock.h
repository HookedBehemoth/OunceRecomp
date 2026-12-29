// A world's clock. (a header of its own: the game's patches take it, whose build has no settings headers)
#pragma once

#include "engine/engine_Boundary.h"
#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"

namespace gsys {

struct WorldEnvOverride;   // gsys_WorldEnv.h

enum class WorldClockFlag : u32 {
    None = 0,
    TimeSet = 1u << 4,          // to another, in this frame
    TimeWasSet = 1u << 5,       // in the frame before
    TimePassed = 1u << 6,       // the clock went on to the time that was set, in this frame
    TimeHadPassed = 1u << 7,
    OfFirstType = 1u << 8,      // cleared when a world of another type than 0 starts
    Overridden = 1u << 9,       // overrideTime is what the world shows
};
NN_UTIL_ENUM_FLAGS(WorldClockFlag)

/// The world's time, in seconds since midnight (days are not taken off)
struct WorldClock {
    static constexpr s32 SecondsPerDay = 24 * 60 * 60;
    struct Steps {
        f32 time = 0.0f;                        // 0 while the time stands
        f32 world = 0.0f;
    };

    u8 reserved00[8] = {};
    WorldClockFlag flags = WorldClockFlag::None;  // +0x08
    u8 reserved0c[0x1c] = {};
    s32 time = 0;                               // +0x28
    u8 reserved2c[0xc] = {};
    s32 count = 0;                              // +0x38: made from the time's steps; what it counts is not known
    u8 reserved3c[0x1c] = {};
    s32 overrideTime = 0;                       // +0x58
    u8 reserved5c[0x10] = {};
    s32 blendStart = 0;                         // +0x6c: what the shown time blends from
    s32 fixedBody = 0;                          // +0x70: WorldEnvInput::FixedBody
    f32 blend = 0.0f;                           // +0x74: 1: over

    s32 GetTime() const { return NN_UTIL_HAS_ANY(flags, WorldClockFlag::Overridden) ? overrideTime : time; }
    /// The time that the environment shows
    s32 GetShownTime() const;

    GUEST_CALL() void Update(const Steps& steps, const WorldEnvOverride& override);
    /// To a time of the day `day` (below 0: this one); passes: what happens until then happens
    GUEST_CALL() void SetTime(s32 seconds, bool passes, s32 day);
};
static_assert(NN_OFFSETOF(WorldClock, time) == 0x28);
static_assert(NN_OFFSETOF(WorldClock, count) == 0x38);
static_assert(NN_OFFSETOF(WorldClock, overrideTime) == 0x58);
static_assert(NN_OFFSETOF(WorldClock, blend) == 0x74);

}  // namespace gsys
