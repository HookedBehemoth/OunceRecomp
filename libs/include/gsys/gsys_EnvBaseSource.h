// The scene's own environment settings: the weather's palette with the palettes that lie over it.
#pragma once

#include "gsys/gsys_EnvPaletteName.h"
#include "gsys/gsys_EnvValues.h"

namespace gsys {

/// A palette's resource in use
struct EnvPaletteHandle {
    const void* pResult = nullptr;
    EnvSettingsResource* pResource = nullptr;   // +0x8

    bool IsLoaded() const { return pResource != nullptr && pResource->pParam != nullptr; }
};
static_assert(sizeof(EnvPaletteHandle) == 0x10);

/// Two palettes of a kind, the current and the previous, and the blend from the one to the other
struct EnvPaletteChannel {
    static constexpr s32 PaletteCount = 2;

    /// What a kind of channel does its own way
    struct Kind {
        virtual ~Kind() = default;
        virtual bool Load(EnvPaletteHandle* pHandle, const sead::SafeString& name) const = 0;
        virtual f32 GetSpeedScale() const { return 1.0f; }
        virtual f32 AdjustBlend(f32 before, f32 after) const { return after; }
    };

    EnvPaletteHandle palettes[PaletteCount];       // +0x000
    EnvLayerName names[PaletteCount];              // +0x020
    EnvLayerName defaultName;                      // +0x260: when none is asked for
    EnvLayerName lastName;                         // +0x380: asked for last
    f32 holdTime = 0.0f;                           // +0x4a0: until the last one counts
    f32 previousHoldTime = 0.0f;                   // +0x4a4
    f32 holdSpeed = 0.0f;                          // +0x4a8
    s32 current = 0;                               // +0x4ac
    s32 previous = 0;                              // +0x4b0
    f32 blend = 0.0f;                              // +0x4b4: 1: the current
    f32 step = 0.0f;                               // +0x4b8: a frame
    u8 usesNewStep = 0;                            // +0x4bc
    u8 pad4bd[3] = {};

    void Update(const Kind& kind, const EnvPaletteLayer& layer, bool holds, bool jumps, f32 frames, f32 holdFrames);

private:
    bool IsHeld(const EnvLayerName& name, bool holds, f32 holdFrames);
    void Push(const Kind& kind, const EnvLayerName& name);
    void Swap();
};
static_assert(NN_OFFSETOF(EnvPaletteChannel, lastName) == 0x380);
static_assert(NN_OFFSETOF(EnvPaletteChannel, blend) == 0x4b4);
static_assert(sizeof(EnvPaletteChannel) == 0x4c0);

/// A channel for a part of the story
struct EnvLocalChannel {
    EnvPaletteChannel channel;
    u32 flagHash = 0;        // +0x4c0: the game's flag that chooses it, 0: none
    u32 pad4c4 = 0;
};
static_assert(sizeof(EnvLocalChannel) == 0x4c8);

/// A frame's layers as the base gets them
struct EnvBaseRequest {
    EnvPaletteLayer areaLayer;       // +0x000
    EnvPaletteLayer firstLayer;      // +0x130
    EnvPaletteLayer eventLayer;      // +0x260
    EnvPaletteLayer localLayer;      // +0x390
    s32 timeOfDay = 0;               // +0x4c0
    f32 frames = 0.0f;               // +0x4c4
    u8 jumps = 0;                    // +0x4c8
    u8 jumpsEventLayer = 0;          // +0x4c9
    u8 jumpsLocalLayer = 0;          // +0x4ca
    u8 isSkipped = 0;                // +0x4cb
    u8 holdsLayers = 0;              // +0x4cc
    u8 unk4cd = 0;
    u8 jumpsLocalLayers = 0;         // +0x4ce
    u8 pad4cf = 0;

    explicit EnvBaseRequest(const EnvPaletteRequest& request);
};
static_assert(NN_OFFSETOF(EnvBaseRequest, timeOfDay) == 0x4c0);
static_assert(sizeof(EnvBaseRequest) == 0x4d0);

/// What the base's update needs of the engine
struct EnvBaseGlobals {
    f32 areaWeight = 0.0f;           // the scene's: an override palette without a name stays while it is above 0.01
    f32 holdFrames = 0.0f;           // the frame's, for the channels' hold
    u32* pWeatherFlags = nullptr;    // the weather's, null: none
};

struct EnvBaseSource {
    static constexpr s32 LocalChannelCount = 8;
    static constexpr u32 WeatherFlag_Event9 = 1u << 3;    // the event's palette sets the group with this index
    static constexpr u32 WeatherFlag_EventA = 1u << 4;
    static constexpr u32 WeatherFlag_EventB = 1u << 5;

    const void* pVtable = nullptr;
    EnvValueSource* pSource = nullptr;                 // +0x0008
    EnvPaletteChannel eventChannel;                    // +0x0010
    EnvLocalChannel localChannels[LocalChannelCount];  // +0x04d0
    u8 localIndex = 0;                                 // +0x2b10
    u8 pad2b11[7] = {};
    EnvPaletteHandle firstDefault;                     // +0x2b18
    EnvPaletteHandle firstPalette;                     // +0x2b28
    EnvPaletteChannel areaChannel;                     // +0x2b38

    /// The frame's layers (f_834378d0)
    void Update(const EnvBaseRequest& request, const EnvBaseGlobals& globals);

private:
    void SelectLocalChannel();
    void UpdateFirstPalette(const EnvLayerName& name, f32 areaWeight);
    void SetWeatherFlags(u32* pFlags) const;
};
static_assert(NN_OFFSETOF(EnvBaseSource, localChannels) == 0x4d0);
static_assert(NN_OFFSETOF(EnvBaseSource, localIndex) == 0x2b10);
static_assert(NN_OFFSETOF(EnvBaseSource, areaChannel) == 0x2b38);

// The engine's (not ported): the palettes' loads (false: there is no such palette), a handle's release and its
// palette's name (null: none), whether an event's palette sets a group of values, a flag of the game's by its hash.
bool LoadAreaPalette(EnvPaletteHandle* pHandle, const sead::SafeString& name);
bool LoadEventPalette(EnvPaletteHandle* pHandle, const sead::SafeString& name);
bool LoadLocalPalette(EnvPaletteHandle* pHandle, const sead::SafeString& name);
void ReleasePalette(EnvPaletteHandle* pHandle);
const char* GetPaletteName(const EnvPaletteHandle& handle);
bool HasEventPaletteGroup(const EnvPaletteHandle& handle, s32 index);
bool GetGameFlag(u32 hash);
// The local channels' blend by the player's place (f_8343b270, f_8343b1a0: game logic)
f32 GetLocalBlendSpeedScale();
f32 AdjustLocalBlend(f32 before, f32 after);

/// The base's virtual +0x88: its settings for the time of day (not ported)
void UpdateEnvBaseTime(EnvBaseSource& base, const EnvBaseRequest& request);

}  // namespace gsys
