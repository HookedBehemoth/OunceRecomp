#pragma once

#include "nn/types.h"

namespace gsys {

class RenderPipeline;

/// What lowers the GPU's work: the resolution, or a picture feature that can be off
class GpuTimeAction {
public:
    virtual void v0() {}
    virtual void Update() {}                                                    // +0x08
    virtual void Begin(s32 index, RenderPipeline& pipeline, bool isOn) {}       // +0x10
    virtual void Apply(s32 index, RenderPipeline& pipeline) {}                  // +0x18
    virtual void Reset(s32 index, RenderPipeline& pipeline) {}                  // +0x20
};

/// The resolution: a ratio between ratioMin and 1
class GpuTimeResolution : public GpuTimeAction {
public:
    f32 ratio = 1.0f;         // +0x08
    f32 ratioMin = 0.0f;      // +0x0c
    f32 scaleDown = 0.0f;     // +0x10: by the time that is over the budget
    f32 gainDown = 0.0f;      // +0x14
    f32 scaleUp = 0.0f;       // +0x18: by the time that is left
    f32 gainUp = 0.0f;        // +0x1c

    /// The ratio moved by the time that is left (below 0: over the budget)
    void Adjust(f32 timeLeft);
};
static_assert(sizeof(GpuTimeResolution) == 0x20);

/// The GPU's time of one of the swap chain's frames
struct GpuTime {
    struct Sample {
        u8 reserved00[0x14] = {};
        f32 time = 0.0f;   // +0x14
    };

    u8 reserved00[4] = {};
    f32 time = 0.0f;               // +0x04: the average
    const Sample* pSamples = nullptr;   // +0x08: a ring
    s32 capacity = 0;              // +0x10
    s32 position = 0;              // +0x14
    s32 sampleCount = 0;           // +0x18
    u8 reserved1c[4] = {};

    f32 GetLastTime() const;
    /// Forgets the samples
    void Clear();
};
static_assert(sizeof(GpuTime) == 0x20);

/// The GPU's times, by the frames that take turns
struct GpuTimes {
    u8 reserved00[8] = {};
    GpuTime times[2];    // +0x08
    u8 reserved48[4] = {};
    u32 frameCount = 0;  // +0x4c
    u32 currentFrame = 0;   // +0x50

    GpuTime& Get(u32 index) { return times[index < 2 ? index : 0]; }
};
static_assert(NN_OFFSETOF(GpuTimes, frameCount) == 0x4c);

/// The engine's object (not ported)
GpuTimes& GetGpuTimes();

/// A frame's state (0x588 bytes)
struct DynamicResolutionFrame {
    static constexpr s32 RecordCount = 0x100;
    static constexpr u8 History_Last = 1u << 0;         // the frame was the current one in the update before
    static constexpr u8 History_BeforeLast = 1u << 1;   // and in the one before that

    enum State : s32 {
        State_Full = 0,          // nothing is lowered
        State_Steady = 1,        // something is lowered, the time left is watched
        State_TryFeature = 2,    // the feature is turned on again, to measure its cost
        State_TryValue = 3,      // the value, likewise
        State_Resolution = 4,    // the resolution follows the time
    };

    struct Record {
        static constexpr u8 Flag_Current = 1u << 0;
        static constexpr u8 Flag_Active = 1u << 1;
        static constexpr u8 Flag_ValueOff = 1u << 2;
        static constexpr s32 FlagBit_FeatureOff = 3;
        static constexpr u8 Flag_LowResolution = 1u << 4;

        u8 flags = 0;
        u8 time = 0;
        u8 featureCost = 0;
        u8 valueCost = 0;
        u8 ratio = 0;   // percent
    };

    f32 time = 0.0f;               // +0x000
    f32 timeBefore = 0.0f;         // +0x004: before a try
    f32 lastTime = 0.0f;           // +0x008
    u8 reserved00c[4] = {};
    s32 actionCount = 0;           // +0x010
    u8 reserved014[4] = {};
    GpuTimeAction** ppActions = nullptr;   // +0x018
    GpuTimeResolution resolution;  // +0x020
    GpuTimeAction valueAction;     // +0x040
    f32 value = 0.0f;              // +0x048: 0: off
    f32 valueCostMin = 0.0f;       // +0x04c
    f32 valueCost = 0.0f;          // +0x050: the time the value takes, as measured
    u8 reserved054[4] = {};
    GpuTimeAction featureAction;   // +0x058
    u8 isFeatureOff = 0;           // +0x060
    u8 reserved061[3] = {};
    f32 featureCostMin = 0.0f;     // +0x064
    f32 featureCost = 0.0f;        // +0x068
    u8 reserved06c[4] = {};
    s32 state = 0;                 // +0x070
    s32 nextState = 0;             // +0x074
    s32 step = 0;                  // +0x078: a try's step
    u8 history = 0;                // +0x07c: History_*, a bit per update
    Record records[RecordCount];   // +0x07d: a ring
    u8 reserved57d[3] = {};
    u32 recordIndex = 0;           // +0x580
    u8 reserved584[4] = {};

    Record& GetRecord() { return records[recordIndex < static_cast<u32>(RecordCount) ? recordIndex : 0]; }
};
static_assert(NN_OFFSETOF(DynamicResolutionFrame, resolution) == 0x20);
static_assert(NN_OFFSETOF(DynamicResolutionFrame, value) == 0x48);
static_assert(NN_OFFSETOF(DynamicResolutionFrame, isFeatureOff) == 0x60);
static_assert(NN_OFFSETOF(DynamicResolutionFrame, history) == 0x7c);
static_assert(NN_OFFSETOF(DynamicResolutionFrame, recordIndex) == 0x580);
static_assert(sizeof(DynamicResolutionFrame) == 0x588);

/// Keeps the GPU's time inside a budget
class DynamicResolution {
public:
    static constexpr u8 Flag_On = 1u << 0;
    static constexpr u8 Flag1d_LastTime = 1u << 2;      // the last sample counts, not the average
    static constexpr u8 Flag1d_DeadZone = 1u << 3;      // a small difference does not move the resolution
    static constexpr u32 Action_Value = 1u << 1;
    static constexpr u32 Action_Feature = 1u << 2;

    u8 reserved00[8] = {};
    s32 frameCount = 0;             // +0x08
    u8 reserved0c[4] = {};
    DynamicResolutionFrame* pFrames = nullptr;   // +0x10
    u32 currentFrame = 0;           // +0x18
    u8 flags = 0;                   // +0x1c: Flag_*
    u8 flags1d = 0;                 // +0x1d: Flag1d_*
    u8 reserved1e[2] = {};
    u32 actionMask = 0;             // +0x20: by action: it is used
    f32 budget = 0.0f;              // +0x24
    f32 deadZone = 0.0f;            // +0x28
    f32 costMargin = 0.0f;          // +0x2c: added to a measured cost

    /// The calc's update, with every pipeline
    void Update(s32 pipelineCount, RenderPipeline* const* ppPipelines);

private:
    /// Moves the frame's state until it stays the same
    void UpdateState(DynamicResolutionFrame& frame, u32 index);
    void AddRecord(DynamicResolutionFrame& frame, u32 index);
};
static_assert(NN_OFFSETOF(DynamicResolution, budget) == 0x24);

}  // namespace gsys
