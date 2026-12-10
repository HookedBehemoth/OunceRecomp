#pragma once

#include "engine/engine_Boundary.h"
#include "nn/types.h"

namespace gsys {

struct DisplaySize {
    s32 width = 0;
    s32 height = 0;

    bool operator==(const DisplaySize&) const = default;
};

/// Told of a change (the engine's delegate)
struct DisplayListener {
    u8 reserved00[0x20] = {};
};

/// The display's size and the 3D's scale, by the profile (0: the console in its dock) and the mode
struct DisplaySettings {
    static constexpr u32 State_RequestedSize = 1u << 4;     // requestedSize is to be used
    static constexpr u32 State_ExactSize = 1u << 6;
    static constexpr u32 State_ProfileChanged = 1u << 7;    // in this frame, the next two, too
    static constexpr u32 State_OutputChanged = 1u << 8;
    static constexpr u32 State_ModeChanged = 1u << 9;
    static constexpr s32 StateBit_TargetOption = 12;
    static constexpr s32 StateBit_TargetOption2 = 13;
    static constexpr u32 State_OwnValues = 1u << 16;
    static constexpr u32 State_SizesFrame = 3u << 17;
    static constexpr u32 State_ModeNotified = 1u << 17;
    static constexpr u32 State_NotifyMode = 1u << 19;
    static constexpr u32 State_CropsToLast = 1u << 20;      // to the profile's last size
    static constexpr u32 State_FrameSized = 1u << 21;
    static constexpr u32 State_Unk22 = 1u << 22;
    static constexpr u32 State_KeepsValues = 1u << 23;
    static constexpr u32 Select_SecondScale = 1u << 1;
    static constexpr u32 Select_SecondProfile = 1u << 3;
    static constexpr u32 Select_SecondOutput = 1u << 4;
    static constexpr u32 Select_SecondMode = 1u << 5;

    struct Scale {
        f32 x = 0.0f;
        f32 y = 0.0f;
    };
    struct Output {
        static constexpr u32 Flag_Unk0 = 1u << 0;
        static constexpr u32 Flag_Unk1 = 1u << 1;

        u32 flags = 0;
        DisplaySize size;
        u8 reserved0C[0x60 - 0xc] = {};
    };
    struct Profile {
        Output outputs[5];                      // +0x000: the first has the profile's size; the others by DisplaySettings::output
        u8 reserved1E0[4] = {};
        Scale scales[3];                        // +0x1e4: by the mode
        f32 unk1fc = 0.0f;                      // +0x1fc
        f32 valueScale = 0.0f;                  // +0x200
        u16 valueMax = 0;                       // +0x204
        u8 reserved206[2] = {};
    };
    static_assert(sizeof(Profile) == 0x208);

    u8 reserved000[8] = {};
    u32 state = 0;                              // +0x008: State_*
    u32 flags = 0;                              // +0x00c: Select_*
    DisplaySize frameSize;                      // +0x010
    u8 frameSizeKind = 0;                       // +0x018
    u8 reserved019[0x70 - 0x19] = {};
    DisplaySize baseSize;                       // +0x070
    u8 reserved078[0xf0 - 0x78] = {};
    Profile profiles[2];                        // +0x0f0
    u8 reserved500[8] = {};
    DisplaySize cropSize;                       // +0x508
    u8 reserved510[8] = {};
    DisplaySize requestedSize;                  // +0x518
    Scale firstScale;                           // +0x520
    Scale scale;                                // +0x528
    Scale secondScale;                          // +0x530
    u16 unk538 = 0;                             // +0x538: the target's values
    u16 unk53a = 0;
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
    u8 reserved590[0x5a4 - 0x590] = {};
    u8 unk5a4 = 0;                              // +0x5a4

    /// Each frame: the profile, the mode and the sizes that follow from them (display_scale_mode_select)
    GUEST_REPLACE(display_scale_mode_select) void Update(void* pTarget);

private:
    void SetMode(s8 newMode);
    void SetFrameSize();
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

}  // namespace gsys
