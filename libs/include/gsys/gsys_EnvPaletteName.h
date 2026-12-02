// The names of the environment's palettes, and what the game asks of them.
#pragma once

#include "nn/types.h"
#include "sead/sead_SafeString.h"

namespace gsys {

enum class EnvPaletteType : u32 {
    None = 0,       // the scene's own
    File = 1,
    TimeTable = 2,  // palettes by the time of day
};

/// The name of a palette
struct EnvPaletteName {
    const void* pVtable = nullptr;
    EnvPaletteType type = EnvPaletteType::None;   // +0x8
    u32 pad0c = 0;
    sead::FixedSafeString<0x100> name;            // +0x10

    bool IsSet() const { return type != EnvPaletteType::None; }
    bool operator==(const EnvPaletteName& other) const {
        return type == other.type && (type == EnvPaletteType::None || name.isEqual(other.name));
    }
};
static_assert(sizeof(EnvPaletteName) == 0x120);
static_assert(NN_OFFSETOF(EnvPaletteName, name) == 0x10);

/// The name of a palette that lies over the scene's
struct EnvLayerName {
    const void* pVtable = nullptr;
    sead::FixedSafeString<0x100> name;   // +0x8
    u32 type = 0;                        // +0x118: 0: none
    u32 pad11c = 0;

    bool IsSet() const { return type != 0; }
    void Clear() {
        name.clear();
        type = 0;
    }
    /// The file's name without its folders and its extension; nothing: none
    void SetFromPath(const char* pPath);
    bool operator==(const EnvLayerName& other) const {
        return type == other.type && (type == 0 || name.isEqual(other.name));
    }
};
static_assert(sizeof(EnvLayerName) == 0x120);
static_assert(NN_OFFSETOF(EnvLayerName, type) == 0x118);

/// How long a palette takes to come
enum class EnvPaletteSpeed : s32 {
    Frames1200 = 0,
    Frames600 = 1,
    Frames300 = 2,
    Frames90 = 3,
    Frames30 = 4,
    Now = 5,
};
/// The part of it that comes in a frame
f32 GetEnvPaletteStep(EnvPaletteSpeed speed);

/// The value after a step towards a target, which it does not pass
f32 StepTowards(f32 value, f32 target, f32 step);

/// A palette to lay over the scene's
struct EnvPaletteLayer {
    EnvLayerName name;                                     // +0x000
    EnvPaletteSpeed speed = EnvPaletteSpeed::Frames300;    // +0x120
    f32 weight = 0.0f;                                     // +0x124
    u8 hasWeight = 0;                                      // +0x128: 1: the weight is given, not by the speed
    u8 pad129[7] = {};

    void SetName(const EnvLayerName& other) { name = other; }
};
static_assert(sizeof(EnvPaletteLayer) == 0x130);

/// The palettes of a frame
struct EnvPaletteRequest {
    s32 timeOfDay = 0;                                     // +0x000
    u32 pad004 = 0;
    EnvPaletteName palette;                                // +0x008
    EnvPaletteName previousPalette;                        // +0x128: with a weight
    EnvPaletteSpeed speed = EnvPaletteSpeed::Frames300;    // +0x248
    u32 pad24c = 0;
    EnvPaletteLayer areaLayer;                             // +0x250
    EnvPaletteLayer firstLayer;                            // +0x380
    EnvPaletteLayer eventLayer;                            // +0x4b0
    EnvPaletteLayer localLayer;                            // +0x5e0
    f32 frames = 0.0f;                                     // +0x710
    f32 weight = -1.0f;                                    // +0x714: below 0: by the speed
    u8 jumps = 0;                                          // +0x718: the palette comes at once
    u8 jumpsWithArea = 0;                                  // +0x719: the same when there is an area layer
    u8 jumpsEventLayer = 0;                                // +0x71a
    u8 jumpsLocalLayer = 0;                                // +0x71b
    u8 isSkipped = 0;                                      // +0x71c: the time goes fast
    u8 holdsLayers = 0;                                    // +0x71d: a layer is taken when it was asked for a while
    u8 unk71e = 0;
    u8 jumpsLocalLayers = 0;                               // +0x71f
};
static_assert(NN_OFFSETOF(EnvPaletteRequest, speed) == 0x248);
static_assert(NN_OFFSETOF(EnvPaletteRequest, localLayer) == 0x5e0);
static_assert(NN_OFFSETOF(EnvPaletteRequest, frames) == 0x710);
static_assert(sizeof(EnvPaletteRequest) == 0x720);

}  // namespace gsys
