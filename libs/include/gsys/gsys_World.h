// A world as the game runs it: its environment, its wind and its clock.
#pragma once

#include "engine/engine_Boundary.h"
#include "gsys/gsys_WorldClock.h"
#include "gsys/gsys_WorldEnv.h"
#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"
#include "nn/util/util_MathTypes.h"

namespace gsys {

/// What the world manager gives a world each frame
struct WorldFrame {
    nn::util::Float3 position{};        // +0x00: the environment's: the player's, or another in its place
    nn::util::Float3 playerPosition{};  // +0x0c
    nn::util::Float3 velocity{};        // +0x18: that of the position (inferred: the next words, zero for another place)
    u8 pad24[4] = {};
    u64 reserved28 = 0;
    u32 reserved30 = 0;
    f32 frames = 0.0f;                  // +0x34: of 1 / 30 s, by the world's scale
    f32 timeFrames = 0.0f;              // +0x38: 0 while the time stands
    f32 step = 0.0f;                    // +0x3c: the game's own, for the lightning
    f32 windStep = 0.0f;                // +0x40: the same
    s32 clockCount = 0;                 // +0x44
    const WorldEnvEvent* pEvent = nullptr;  // +0x48
    u8 passedFlag = 0;                  // +0x50: WorldMgrFlag::PassedToWorld
    u8 isReset = 0;                     // +0x51
    u8 reserved52 = 0;
    u8 isTimeSet = 0;                   // +0x53
    u8 reserved54[4] = {};
};
static_assert(NN_OFFSETOF(WorldFrame, frames) == 0x34);
static_assert(NN_OFFSETOF(WorldFrame, pEvent) == 0x48);
static_assert(sizeof(WorldFrame) == 0x58);

enum class WorldFlag : u32 {
    None = 0,
    IsReset = 1u << 2,       // everything is at its target at once
    HasStarted = 1u << 3,    // in this frame
    Active = 1u << 4,
    ResetsAfterFrames = 1u << 7,   // was asked two frames ago (bits 5 and 6 are the frames between)
};
NN_UTIL_ENUM_FLAGS(WorldFlag)

/// A world: the game has a class for each of the four types
struct GUEST_CLASS(vt_world) World {
    static constexpr u32 WindCount = 6;
    static constexpr u32 FirstWindColor = 4;   ///< GetWeatherColor's

    /// A color of the weather, by index: 4 to 9 are the winds, the others 0 (f_803ebdd0, slot 0x118 of each of the four types)
    nn::util::Float4 GetWeatherColor(s32 index) const {
        const u32 entry = static_cast<u32>(index) - FirstWindColor;
        return entry < WindCount ? wind[entry] : nn::util::Float4{};
    }
    GUEST_VIRTUAL(0x120) u64 GetWeatherPair(s32 index) const;
    // A wind's words (the class's own, wind_entry_get: the words at +0x12bc, the first for an index past them)
    GUEST_VIRTUAL(0x148) const nn::util::Float4& GetWind(s32 index) const;
    /// The world's values were taken out of the scene
    GUEST_VIRTUAL(0x1f0) void OnAppliedLost();
    /// The clock went on to a time that was set
    GUEST_VIRTUAL(0x200) void OnTimePassed();
    /// The type's own part of the environment's input
    GUEST_VIRTUAL(0x220) void FinishInput(WorldEnvInput& input, const WorldFrame& frame, const WorldEnvOverride& override);

    const void* pVtable = nullptr;
    WorldFlag flags = WorldFlag::None;           // +0x0008
    u32 pad000c = 0;
    WorldEnv env;                                // +0x0010
    const WorldClock* pClock = nullptr;          // +0x0d48
    void* pReservedD50 = nullptr;
    const ParamResource<WorldParam>* pParam = nullptr;   // +0x0d58
    s32 framesActive = 0;                        // +0x0d60
    nn::util::Float3 position{};                 // +0x0d64
    u8 reserved0d70[0xf0] = {};
    f32 windSpeed = 0.0f;                        // +0x0e60
    u8 reserved0e64[8] = {};
    nn::util::Float2 windDirection{};            // +0x0e6c
    u8 reserved0e74[0x12bc - 0xe74] = {};
    nn::util::Float4 wind[WindCount]{};          // +0x12bc
    u8 reserved131c[0x1340 - 0x131c] = {};
    nn::util::Float3 skyObjectOrigin{};          // +0x1340
    u8 reserved134c[0x1518 - 0x134c] = {};

    /// The world begins; appliesSet: with the environment set that its parameter names
    GUEST_CALL() void Start(bool appliesSet);
    /// The wind and the player's place
    GUEST_CALL() void UpdateWind(const WorldFrame& frame, const WorldEnvOverride& override);
    /// The environment, from the clock, the parameter and the weather
    GUEST_REPLACE() void UpdateEnv(const WorldFrame& frame, const WorldEnvOverride& override);
    /// Into the scene
    GUEST_CALL() void Apply(const WorldEnvOverride& override);
};
static_assert(NN_OFFSETOF(World, pClock) == 0xd48);
static_assert(NN_OFFSETOF(World, position) == 0xd64);
static_assert(NN_OFFSETOF(World, windSpeed) == 0xe60);
static_assert(NN_OFFSETOF(World, windDirection) == 0xe6c);
static_assert(NN_OFFSETOF(World, wind) == 0x12bc);
static_assert(NN_OFFSETOF(World, skyObjectOrigin) == 0x1340);
static_assert(sizeof(World) == 0x1518);

}  // namespace gsys
