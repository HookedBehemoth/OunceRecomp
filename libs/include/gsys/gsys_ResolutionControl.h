#pragma once

#include "agl/agl_DrawHolder.h"

namespace gsys {

struct RmScene;
struct ResolutionModesParam;

/// The display's size by its profile (docked or not), and the 3D's scale by its mode
struct DisplaySettings {
    struct Scale {
        f32 x = 0.0f;
        f32 y = 0.0f;
    };
    struct Profile {
        u8 reserved000[4] = {};
        s32 width = 0;                          // +0x004
        s32 height = 0;                         // +0x008
        u8 reserved00C[0x1e4 - 0xc] = {};
        Scale scales[3];                        // +0x1e4: by the mode
        u8 reserved1FC[0x208 - 0x1fc] = {};
    };
    static_assert(sizeof(Profile) == 0x208);

    u8 reserved000[0xc] = {};
    u32 flags = 0;                              // +0x00c
    u8 reserved010[4] = {};
    s32 height = 0;                             // +0x014
    u8 reserved018[0xf0 - 0x18] = {};
    Profile profiles[2];                        // +0x0f0
    u8 reserved500[0x520 - 0x500] = {};
    Scale firstScale;                           // +0x520
    u8 reserved528[8] = {};
    Scale secondScale;                          // +0x530
    u8 reserved538[0x547 - 0x538] = {};
    s8 profile = 0;                             // +0x547
    u8 reserved548[2] = {};
    s8 mode = 0;                                // +0x54a
};
static_assert(NN_OFFSETOF(DisplaySettings, profiles) == 0xf0);
static_assert(NN_OFFSETOF(DisplaySettings, firstScale) == 0x520);
static_assert(NN_OFFSETOF(DisplaySettings, profile) == 0x547);
static_assert(NN_OFFSETOF(DisplaySettings, mode) == 0x54a);

/// What a frame tells the resolution's choice
struct ResolutionFrame {
    f32 camera[12] = {};        // +0x00: the view's matrix, three rows of four
    f32 renderedSize = 0.0f;    // +0x30: the 3D's height
    f32 referenceSize = 0.0f;   // +0x34: the height at scale 1
    s32 sizeStep = 0;           // +0x38: heights are multiples of it
    s32 count3C = 0;            // +0x3c
    s32 count40 = 0;            // +0x40
    u32 mode = 0;               // +0x44: the display's scale mode
    f32 outputSize = 0.0f;      // +0x48: the height the scale is taken against
    f32 leastScale = 0.0f;      // +0x4c
    f32 cost50 = 0.0f;          // +0x50
    f32 gpuTime = 0.0f;         // +0x54: written
    u8 flag58 = 0;              // +0x58
    u8 isHeld = 0;              // +0x59: bit 0: the level stays
    u8 model = 0;               // +0x5a: which cost model
    u8 flag5B = 0;              // +0x5b
    u8 reserved5C[4] = {};      // +0x5c
    f32 cost60 = 0.0f;          // +0x60: written
};
static_assert(sizeof(ResolutionFrame) == 0x64);
static_assert(NN_OFFSETOF(ResolutionFrame, renderedSize) == 0x30);
static_assert(NN_OFFSETOF(ResolutionFrame, mode) == 0x44);
static_assert(NN_OFFSETOF(ResolutionFrame, gpuTime) == 0x54);
static_assert(NN_OFFSETOF(ResolutionFrame, model) == 0x5a);
static_assert(NN_OFFSETOF(ResolutionFrame, cost60) == 0x60);

/// A frame's cost, and how long the frame took
struct ResolutionSample {
    f32 cost = 0.0f;   // negative: none yet
    f32 time = 0.0f;
};
static_assert(sizeof(ResolutionSample) == 0x8);

/// A level's place in the list of levels
struct ResolutionNode {
    ResolutionNode* pPrev = nullptr;
    ResolutionNode* pNext = nullptr;
};
struct ResolutionLevel {
    f32 scale = 0.0f;       // +0x0
    u32 index = 0;          // +0x4
    ResolutionNode node;    // +0x8
};
static_assert(NN_OFFSETOF(ResolutionLevel, node) == 0x8);

/// What the 3D's scale is to be, and how it compares with the last one's
struct ResolutionChoice {
    static constexpr u32 State_Changed = 0;
    static constexpr u32 State_Fixed = 1;
    static constexpr u32 State_Same = 2;

    f32 scale = 1.0f;
    u32 state = State_Changed;
};

/// The choice of the 3D's scale: the player's, or the game's own from the GPU's time
struct ResolutionControl {
    static constexpr u32 Flag_Dynamic = 1u << 0;
    static constexpr u32 Flag_Restart = 1u << 1;
    static constexpr u32 Flag_ResetSamples = 1u << 2;
    static constexpr u32 Flag_FastTurn = 1u << 3;
    static constexpr u32 Flag_NoLevelIsFirst = 1u << 4;
    static constexpr u32 Flag_LimitCost = 1u << 5;
    static constexpr s32 NoLevel = -1;

    u8 reserved000[8] = {};
    f32 lastGpuTime = 0.0f;            // +0x008
    f32 budgetBase = 0.0f;             // +0x00c
    f32 budget = 0.0f;                 // +0x010
    f32 budgetOverride = 0.0f;         // +0x014: above 0: in place of budgetBase
    f32 estimate = 0.0f;               // +0x018: written
    f32 startTime = 0.0f;              // +0x01c
    f32 sampleWindow = 0.0f;           // +0x020: how long back the samples count
    u8 reserved024[4] = {};
    u32 sampleCount = 0;               // +0x028
    u8 reserved02C[4] = {};
    ResolutionSample* pSamples = nullptr;   // +0x030
    s32 sampleIndex = 0;               // +0x038
    f32 costs[3] = {};                 // +0x03c: the newest first
    ResolutionFrame frame;             // +0x048
    ResolutionFrame lastFrame;         // +0x0ac
    ResolutionFrame frameBefore;       // +0x110
    s32 level = NoLevel;               // +0x174
    s32 lastLevel = 0;                 // +0x178
    u8 reserved17C[4] = {};
    u8 raiseWait = 0;                  // +0x180
    u8 lowerWait = 0;                  // +0x181
    s8 sampleWait = 0;                 // +0x182
    s8 measureWait = 0;                // +0x183
    s8 turnWait = 0;                   // +0x184
    u8 reserved185[3] = {};
    u32 flags = 0;                     // +0x188: Flag_*
    u8 reserved18C[4] = {};
    ResolutionNode levels;             // +0x190
    s32 levelCount = 0;                // +0x1a0
    u8 reserved1A4[4] = {};
    ResolutionLevel* pFreeLevels = nullptr;   // +0x1a8: a list: a free level's first 8 bytes are the next one's address
    u8 reserved1B0[8] = {};
    s32 levelCapacity = 0;             // +0x1b8
    u8 reserved1BC[4] = {};
    s32 modeIndex = 0;                 // +0x1c0: of the levels' set
    s32 raiseDelay = 0;                // +0x1c4
    s32 lowerDelay = 0;                // +0x1c8

    /// Each frame (dynres_config_update)
    ResolutionChoice Update(const ResolutionFrame& now);
    /// The next choice starts over (the half of dynres_fixed_flag that is the control's)
    void ForgetLevel();
    /// The levels and the waits of a set (nothing for a set with too many levels)
    void SetLevels(const ResolutionModesParam& modes, s32 index);

private:
    ResolutionChoice UpdateDynamic(f32 gpuTime);
    void AddSample(f32 gpuTime, f32 frameTime);
    void FillSamples(f32 cost, f32 frameTime);
    f32 PredictCost() const;
    bool IsTurningFast() const;
    /// The first level whose estimated time fits the budget
    s32 SelectLevel(f32 cost, s32 currentLevel);
    f32 GetLevelScale(s32 wantedLevel) const;
    f32 CalcSize(f32 scale) const;
    ResolutionSample& GetSample(s32 index) const {
        return pSamples[static_cast<u32>(index) < sampleCount ? index : 0];
    }
};
static_assert(sizeof(ResolutionControl) == 0x1d0);
static_assert(NN_OFFSETOF(ResolutionControl, sampleCount) == 0x28);
static_assert(NN_OFFSETOF(ResolutionControl, pSamples) == 0x30);
static_assert(NN_OFFSETOF(ResolutionControl, frame) == 0x48);
static_assert(NN_OFFSETOF(ResolutionControl, lastFrame) == 0xac);
static_assert(NN_OFFSETOF(ResolutionControl, frameBefore) == 0x110);
static_assert(NN_OFFSETOF(ResolutionControl, level) == 0x174);
static_assert(NN_OFFSETOF(ResolutionControl, raiseWait) == 0x180);
static_assert(NN_OFFSETOF(ResolutionControl, flags) == 0x188);
static_assert(NN_OFFSETOF(ResolutionControl, levels) == 0x190);
static_assert(NN_OFFSETOF(ResolutionControl, levelCount) == 0x1a0);
static_assert(NN_OFFSETOF(ResolutionControl, pFreeLevels) == 0x1a8);
static_assert(NN_OFFSETOF(ResolutionControl, levelCapacity) == 0x1b8);
static_assert(NN_OFFSETOF(ResolutionControl, modeIndex) == 0x1c0);
static_assert(NN_OFFSETOF(ResolutionControl, raiseDelay) == 0x1c4);

/// The scene's sizes that the 3D's scale is taken from, and the levels of the choice (display_base_resolution)
void SetBaseResolution(RmScene& scene, s32 modeIndex);
/// The next choice starts over, and the level of detail's offset is the parameter's again (dynres_fixed_flag)
void RestartResolution(RmScene& scene);

/// The scene's update before its pictures (scene_resolution_update)
void UpdateScene(RmScene& scene, bool isPaused);

}  // namespace gsys
