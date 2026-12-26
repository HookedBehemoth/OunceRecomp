#pragma once

#include "engine/engine_Boundary.h"
#include "engine/engine_HoldSet.h"
#include "gsys/gsys_World.h"
#include "gsys/gsys_WorldEnv.h"
#include "nn/os/os_Mutex.h"
#include "nn/util/util_EnumFlags.h"
#include "sead/sead_Random.h"
#include "settings/WorldParam.h"

namespace gsys {

/// What happens at a time of day: it is told the clock's time every few frames
struct WorldTimeEvent {
    GUEST_CALL() void Pass(s32 time);
};

struct WorldTimeEvents {
    u8 reserved000[0x20] = {};
    nn::os::MutexType mutex;             // +0x020
    u8 reserved040[0x220] = {};
    s32 count = 0;                       // +0x260
    s32 capacity = 0;                    // +0x264
    WorldTimeEvent** ppEvents = nullptr; // +0x268
    u8 reserved270[0x10] = {};
    s32 next = 0;                        // +0x280

    /// Those that were added or taken away by other threads
    GUEST_CALL() void TakeChanges();
    /// The next of them, one a frame; past the last a frame without
    void PassNext(s32 time);
};
static_assert(NN_OFFSETOF(WorldTimeEvents, count) == 0x260);
static_assert(NN_OFFSETOF(WorldTimeEvents, next) == 0x280);

/// Objects that are told when the clock went on to another time (each by its virtual at +0x68)
struct WorldTimeListeners {
    GUEST_CALL() void OnTimePassed();
};
extern WorldTimeListeners* const s_pWorldTimeListeners;

enum class FoliageModuleFlag : u32 {
    None = 0,
    WorldLost = 1u << 16,                // set in each frame that holds HoldGroup::WorldApplied
};
NN_UTIL_ENUM_FLAGS(FoliageModuleFlag)

/// The foliage's module, the part that is used here
struct FoliageModule {
    u8 reserved00[0x30] = {};
    FoliageModuleFlag flags = FoliageModuleFlag::None;   // +0x30
};
static_assert(NN_OFFSETOF(FoliageModule, flags) == 0x30);
extern FoliageModule* const s_pFoliageModule;

enum class WorldMgrFlag : u32 {
    None = 0,
    HasStarted = 1u << 6,
    StartsAnyType = 7u << 7,             // each of the three: a world of type 0 starts as well
    HasOtherPosition = 1u << 9,          // otherPosition is the environment's
    AppliesToScene = 1u << 10,
    HasGivenPosition = 1u << 11,         // WorldEnvOverrideFlag::HasPosition, of this frame: the player's again
    PassedToWorld = 1u << 12,            // (not known; WorldFrame::passedFlag)
    HoldsTime = 1u << 13,
    TimeStands = 1u << 14,
    ResetsWorld = 1u << 15,
    HasNewWorld = 1u << 16,
    UsesMode3 = 1u << 19,                // StageMode::Mode3, where the scene takes the stage's
};
NN_UTIL_ENUM_FLAGS(WorldMgrFlag)

/// What a frame asks of the manager
enum class WorldMgrRequest : u32 {
    None = 0,
    ResetsWorld = 1u << 0,
    IgnoresHold = 1u << 1,               // HoldGroup::World does not stop the update
    Started = 1u << 2,
    Lost = 1u << 3,                      // HoldGroup::WorldApplied
};
NN_UTIL_ENUM_FLAGS(WorldMgrRequest)

struct WorldMgrFrame {
    u32 reserved0 = 0;
    f32 frames = 0.0f;                   // +0x4: of 1 / 30 s
    const engine::HoldSet* pHolds = nullptr;   // +0x8
};
static_assert(NN_OFFSETOF(WorldMgrFrame, pHolds) == 8);

/// The world manager ([g_84e9eab0]): the time of day, the weather and the environment, in one of the four worlds
struct WorldMgr {
    u8 reserved0000[0x490] = {};
    nn::os::MutexType overrideMutex;     // +0x0490
    nn::os::MutexType mutex;             // +0x04b0
    WorldMgrFlag flags = WorldMgrFlag::None;             // +0x04d0
    WorldMgrRequest request = WorldMgrRequest::None;     // +0x04d4: this frame's
    WorldMgrRequest nextRequest = WorldMgrRequest::None; // +0x04d8
    u8 reserved04dc[0xc] = {};
    sead::Random random;                 // +0x04e8
    u8 reserved04f8[0x18] = {};
    WorldClock* pClock = nullptr;        // +0x0510
    u8 reserved0518[8] = {};
    WorldTimeEvents* pTimeEvents = nullptr;  // +0x0520
    u8 reserved0528[0x50] = {};
    World* pWorld = nullptr;             // +0x0578: the current one
    GameBancParamResource* pParam = nullptr;   // +0x0580: its game::wm::WorldParam's
    const ParamResource<PrequelDofMgrParam>* pLensParam = nullptr;   // +0x0588
    u8 reserved0590[0x418] = {};
    char* pStageWorldName = nullptr;     // +0x09a8: the stage's own name of a world
    s32 stageWorldNameSize = 0;          // +0x09b0: the name's buffer size
    u8 reserved09b4[0xdb8 - 0x9b4] = {};
    nn::util::Float3 playerPosition{};   // +0x0db8
    nn::util::Float3 playerVelocity{};   // +0x0dc4 (inferred)
    nn::util::Float3 otherPosition{};    // +0x0dd0
    f32 frames = 0.0f;                   // +0x0ddc: the frame's
    f32 timeFrames = 0.0f;               // +0x0de0: 0 while the time stands
    u8 pad0de4[4] = {};
    WorldEnvOverride overrides[2];       // +0x0de8: what the game writes for the next frame and what this frame takes
    u32 overrideIndex = 0;               // +0x3128: the one the game writes
    u8 reserved312c[0x3768 - 0x312c] = {};
    f32 stepScale = 0.0f;                // +0x3768
    f32 timeScale = 0.0f;                // +0x376c: the time's, over the other
    u8 reserved3770[8] = {};
    EnvPaletteName palette;              // +0x3778: in place of the weather's
    WorldEnvEvent event;                 // +0x3898
    u8 reserved4080[0xc] = {};
    u8 isDefaultWorld = 0;               // +0x408c: set with the default world's name

    /// Once a frame, in a job (DEVIATION(world-freeze))
    GUEST_REPLACE() void Update(const WorldMgrFrame& frame);

    /// f_8083b100: takes the world the stage names, the default one when it names none
    void SelectStageWorld(const GameBancParamResource* const& stage);

    /// Loads the world parameter of a name when it changes; true: the event has another world in its place
    GUEST_CALL() bool SelectWorldParam(const char* const& name);

    /// f_80efd180: the event's palettes are read again
    GUEST_CALL() static void ReloadEvent(WorldEnvEvent& event);

private:
    void Step(const WorldMgrFrame& frame, f32 scale);
    void StartNewWorld(bool isEventsWorld);
    void LoseApplied();
    const WorldEnvOverride& TakeOverride();
    void StepClock(const WorldEnvOverride& override, f32 step);
    WorldFrame MakeWorldFrame(f32 step) const;
    void SetStageWorldName(const char* pName);
};
static_assert(NN_OFFSETOF(WorldMgr, mutex) == 0x4b0);
static_assert(NN_OFFSETOF(WorldMgr, random) == 0x4e8);
static_assert(NN_OFFSETOF(WorldMgr, pClock) == 0x510);
static_assert(NN_OFFSETOF(WorldMgr, pTimeEvents) == 0x520);
static_assert(NN_OFFSETOF(WorldMgr, pWorld) == 0x578);
static_assert(NN_OFFSETOF(WorldMgr, pLensParam) == 0x588);
static_assert(NN_OFFSETOF(WorldMgr, pStageWorldName) == 0x9a8);
static_assert(NN_OFFSETOF(WorldMgr, playerPosition) == 0xdb8);
static_assert(NN_OFFSETOF(WorldMgr, overrides) == 0xde8);
static_assert(NN_OFFSETOF(WorldMgr, overrideIndex) == 0x3128);
static_assert(NN_OFFSETOF(WorldMgr, stepScale) == 0x3768);
static_assert(NN_OFFSETOF(WorldMgr, palette) == 0x3778);
static_assert(NN_OFFSETOF(WorldMgr, event) == 0x3898);
static_assert(NN_OFFSETOF(WorldMgr, isDefaultWorld) == 0x408c);

extern WorldMgr* const s_pWorldMgr;

/// The text buffer a resource's name is written into
struct ResourceNameBuffer {
    static constexpr s32 Size = 0x100;

    char* pText = text;
    s32 size = Size;
    char text[Size];

    ResourceNameBuffer() {
        text[0] = '\0';
        text[Size - 1] = '\0';
    }
};
static_assert(NN_OFFSETOF(ResourceNameBuffer, text) == 0xc);

/// Writes the resource's name
GUEST_CALL() void GetResourceName(const GameBancParamResource& resource, ResourceNameBuffer& name);

/// The default world's name ([g_84c9e618])
extern const char* const DefaultWorldName;

}  // namespace gsys
