#pragma once

#include "engine/engine_Boundary.h"
#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"

namespace sead {
struct Framework;
}

namespace gsys {

struct DisplayConfig;   // gsys_SystemTask.h

struct DisplaySize {
    s32 width = 0;
    s32 height = 0;

    bool operator==(const DisplaySize&) const = default;
};

/// Told of a change (the engine's delegate: a DelegateOfGame)
struct DisplayListener {
    const void* pVirtuals = nullptr;   // +0x00: the image's
    void* pObject = nullptr;           // +0x08
    const void* pMethod = nullptr;     // +0x10
    s64 methodAdjust = 0;              // +0x18
};
static_assert(sizeof(DisplayListener) == 0x20);

/// A size and its kind: which of the display's usual ones it is (7: none)
struct KindedDisplaySize {
    s32 width = 0;    // +0x00
    s32 height = 0;   // +0x04
    u8 kind = 0;      // +0x08
    u8 reserved9[3] = {};

    void Set(const DisplaySize& size);
};
static_assert(sizeof(KindedDisplaySize) == 0xc);

/// DisplaySettings::state
enum class DisplaySettingsState : u32 {
    None = 0,
    TenBit = 1u << 0,          // a picture that is not float has ten bits a channel
    Float = 1u << 1,           // the picture is float
    Float16 = 1u << 3,         // of 16 bits a channel, with an alpha
    RequestedSize = 1u << 4,   // requestedSize is to be used
    Unread5 = 1u << 5,         // (the configuration's option28a: nothing in the game reads it)
    ExactSize = 1u << 6,
    ProfileChanged = 1u << 7,   // in this frame, the next two, too
    OutputChanged = 1u << 8,
    ModeChanged = 1u << 9,
    WindowHdr = 1u << 10,      // the window's at boot (agl::DisplayFrame::hdrEnabled)
    WindowScrgb = 1u << 11,    // and its scRGB
    TargetOption = 1u << 12,   // the display target's option
    TargetOption2 = 1u << 13,
    OwnValues = 1u << 16,
    ModeNotified = 1u << 17,
    NotifyMode = 1u << 19,
    CropsToLast = 1u << 20,   // to the profile's last size
    FrameSized = 1u << 21,
    IgnoresTargetOption = 1u << 22,   // the target's option does not make the picture float or keep its values
    KeepsValues = 1u << 23,
    SizesFrame = 3u << 17,
};
NN_UTIL_ENUM_FLAGS(DisplaySettingsState)

/// DisplaySettings::flags
enum class DisplaySettingsSelect : u32 {
    None = 0,
    SecondScale = 1u << 1,
    SecondProfile = 1u << 3,
    SecondOutput = 1u << 4,
    SecondMode = 1u << 5,
};
NN_UTIL_ENUM_FLAGS(DisplaySettingsSelect)

/// Output::flags
enum class DisplayOutputFlag : u32 {
    None = 0,
    OwnGamut = 1u << 0,   // the display target's hdrGamutChoice 0
    Scrgb = 1u << 1,      // the display target's hdrScrgb
};
NN_UTIL_ENUM_FLAGS(DisplayOutputFlag)

/// The display's size and the 3D's scale, by the profile (0: the console in its dock) and the mode
struct DisplaySettings {
    static constexpr s32 StateBit_TargetOption = 12;
    static constexpr s32 StateBit_TargetOption2 = 13;

    struct Scale {
        f32 x = 0.0f;
        f32 y = 0.0f;
    };
    struct Output {
        DisplayOutputFlag flags = DisplayOutputFlag::None;
        DisplaySize size;
        u8 reserved0C[0x60 - 0xc] = {};
    };
    struct Profile {
        Output outputs[5];                      // +0x000: the first has the profile's size; the others by DisplaySettings::output
        u8 reserved1E0[4] = {};
        Scale scales[3];                        // +0x1e4: by the mode
        f32 paperWhiteScale = 0.0f;                      // +0x1fc
        f32 valueScale = 0.0f;                  // +0x200
        u16 valueMax = 0;                       // +0x204
        u8 reserved206[2] = {};
    };
    static_assert(sizeof(Profile) == 0x208);

    const void* pVirtuals = nullptr;            // +0x000: the image's
    DisplaySettingsState state = DisplaySettingsState::None;  // +0x008
    DisplaySettingsSelect flags = DisplaySettingsSelect::None;  // +0x00c: Select_*
    DisplaySize frameSize;                      // +0x010
    u8 frameSizeKind = 0;                       // +0x018
    u8 reserved019[0x70 - 0x19] = {};
    DisplaySize baseSize;                       // +0x070
    DisplaySize otherBaseSizes[15];             // +0x078: (the same; no reader in the game)
    Profile profiles[2];                        // +0x0f0
    DisplaySize windowSize;                     // +0x500: at boot (no reader in the game)
    DisplaySize cropSize;                       // +0x508
    u8 reserved510[8] = {};
    DisplaySize requestedSize;                  // +0x518
    Scale firstScale;                           // +0x520
    Scale scale;                                // +0x528
    Scale secondScale;                          // +0x530
    u16 maxNits = 0;                             // +0x538: the target's (agl::DisplayFrame's hdr fields)
    u16 paperWhite = 0;
    u16 valueA = 0;                             // +0x53c
    u16 valueB = 0;                             // +0x53e
    u16 ownValueA = 0;                          // +0x540
    u16 ownValueB = 0;                          // +0x542
    u16 limitedValue = 0;                       // +0x544
    s8 firstProfile = 0;                        // +0x546
    s8 profile = 0;                             // +0x547
    s8 secondProfile = 0;                       // +0x548
    s8 firstMode = 0;                           // +0x549
    s8 mode = 0;                                // +0x54a
    s8 secondMode = 0;                          // +0x54b
    s8 firstOutput = 0;                         // +0x54c
    s8 output = 0;                              // +0x54d
    s8 secondOutput = 0;                        // +0x54e
    u8 reserved54F[1] = {};
    DisplayListener frameSizeListener;          // +0x550
    DisplayListener modeListener;               // +0x570
    u64 reserved590 = 0;                        // (from here to unk5a4: as made; no reader in the game)
    f32 reserved598 = 0.0f;                     // (1)
    u16 reserved59c = 0;                        // (0x15)
    u8 reserved59e[2] = {};
    f32 reserved5a0 = 0.0f;                     // (1)
    u8 unk5a4 = 0;                              // +0x5a4

    /// Each frame: the profile, the mode and the sizes that follow from them (display_scale_mode_select)
    GUEST_REPLACE(display_scale_mode_select) void Update(void* pTarget);

    static constexpr s32 DisplayCount = 8;

    /// Made in its memory: every size 1920x1080, every scale 1, its listeners functions that do nothing
    void Construct();
    /// Set up from the display's configuration and the framework's window (display_size_setup). The configuration's first
    /// size is the host's picture's from here on
    void Initialize(DisplayConfig& config, sead::Framework& framework);

    /// A profile's list of an output's sizes, one for each display (behind the profile's flags)
    KindedDisplaySize* GetSizes(s32 profileIndex, s32 outputIndex) {
        return reinterpret_cast<KindedDisplaySize*>(&profiles[profileIndex].outputs[outputIndex].size);
    }
private:
    void SetMode(s8 newMode);
    void SetFrameSize();
    void ApplyFrameSize(const DisplaySize& size);
    void UpdateColorFormat();
    DisplaySize GetLargestFrame() const;
    void UpdateTarget(void* pTarget);
};
static_assert(NN_OFFSETOF(DisplaySettings, frameSize) == 0x10);
static_assert(NN_OFFSETOF(DisplaySettings, baseSize) == 0x70);
static_assert(NN_OFFSETOF(DisplaySettings, profiles) == 0xf0);
static_assert(NN_OFFSETOF(DisplaySettings, cropSize) == 0x508);
static_assert(NN_OFFSETOF(DisplaySettings, firstScale) == 0x520);
static_assert(NN_OFFSETOF(DisplaySettings, profile) == 0x547);
static_assert(NN_OFFSETOF(DisplaySettings, mode) == 0x54a);
static_assert(NN_OFFSETOF(DisplaySettings, frameSizeListener) == 0x550);
static_assert(NN_OFFSETOF(DisplaySettings, unk5a4) == 0x5a4);
static_assert(sizeof(DisplaySettings) == 0x5a8);

}  // namespace gsys
