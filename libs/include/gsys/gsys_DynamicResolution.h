#pragma once

#include "agl/agl_GPUMemBlock.h"
#include "engine/engine_Boundary.h"
#include "nn/gfx/gfx_Buffer.h"
#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"
#include "vk/vk_Buffer.h"

namespace agl::lyr {
struct LayerStep;
}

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

/// The GPU's time of one of the swap chain's frames: the 3D's, from its start to its end
struct GpuTime {
    /// A frame's time and how it moves (0x18 bytes)
    struct Sample {
        f32 time = 0.0f;            // +0x00: the frame's
        f32 average3 = 0.0f;        // +0x04: of the last three
        f32 average5 = 0.0f;        // +0x08: of the last five
        f32 change = 0.0f;          // +0x0c: of average3 since the sample before
        f32 changeOfChange = 0.0f;  // +0x10
        f32 expected = 0.0f;        // +0x14: the time with the changes added, the next frame's guess
    };
    static_assert(sizeof(Sample) == 0x18);

    f32 micros = 0.0f;             // +0x00: microseconds
    f32 time = 0.0f;               // +0x04: in percent of a frame at 60 fps
    Sample* pSamples = nullptr;    // +0x08: a ring, the newest at position
    s32 capacity = 0;              // +0x10
    s32 position = 0;              // +0x14
    s32 sampleCount = 0;           // +0x18
    u8 reserved1c[4] = {};

    f32 GetLastTime() const;
    /// Forgets the samples
    void Clear();
    /// The frame's sample after the others
    void AddSample();
    /// A sample at the ring's front; with the ring full, the oldest goes (f_8100abf0)
    void PushSample(const Sample& sample);
};
static_assert(sizeof(GpuTime) == 0x20);

/// A timestamp the GPU writes: its address, and the memory the CPU reads it in (0x28 bytes)
struct GpuTimestampReport {
    u64 gpuAddress = 0;            // +0x00
    agl::GPUMemAddress memory;     // +0x08

    /// The CPU's address of the pool the report lies in, 0 for none
    u64 GetCpuBase() const;
    /// Invalidates the report's cache lines when its pool is cached on the CPU
    void Invalidate() const;
    /// Its time on the GPU in nanoseconds (the report read as a counter)
    u64 ReadNanoseconds() const;
    /// The report's 16 bytes zeroed
    void Clear() const;
};
static_assert(sizeof(GpuTimestampReport) == 0x28);

/// agl::perf::GPUTimeStampArray's reports
struct GpuTimestampArray {
    u32 count = 0;                            // +0x00
    u8 reserved04[4] = {};
    GpuTimestampReport* pReports = nullptr;   // +0x08
    u32 next = 0;                             // +0x10: the ring's next report (DriverQueues::BeginHead's)
    u8 reserved14[4] = {};

    GpuTimestampReport& Get(u32 index) const { return pReports[index < count ? index : 0]; }
    /// The ring's next report: the counter taken on, by the count around (the first for none)
    GpuTimestampReport& TakeNext() {
        const u32 index = __atomic_fetch_add(&next, 1, __ATOMIC_ACQ_REL);
        return pReports[count != 0 ? index % count : 0u];
    }
};
static_assert(sizeof(GpuTimestampArray) == 0x18);

/// The reports of one frame (agl::perf's set, 0xc0 bytes: its deleting destructor gives back 0xc0): where the 3D's
/// work starts on the GPU's front end, where it starts, where it ends
struct GpuTimestampSet {
    const void* pVtable = nullptr;   // +0x00: the image's (pGpuTimestampSetVirtuals)
    GpuTimestampArray top;     // +0x08
    GpuTimestampArray start;   // +0x20
    GpuTimestampArray end;     // +0x38
    agl::GPUMemBlockBase memory;        // +0x50: the reports' GPU memory
    vk::Buffer buffer{};     // +0x90: over it

    /// The reports of one index zeroed (f_80c4fc60)
    void Clear(u32 index);
    /// Memory for 16 bytes a report times count times 3 ("agl::perf::GPUTimeStampArray"), a buffer over it, and each
    /// array's count reports (on the heap, null: the thread's), each at its 16 bytes of the memory in turn; an array
    /// whose reports could not be had keeps its own, placed the same (agl_gpu_timestamp_array)
    /// Made in its memory: its class, the arrays empty (agl_gpu_timestamp_set_construct)
    void Construct();
    GUEST_REPLACE(agl_gpu_timestamp_array) void Create(s32 count, sead::Heap* pHeap);
    /// The destructor's body: its table (top's first word), the three arrays' reports freed, the buffer finalized
    /// (not counted) and the memory block ended
    GUEST_REPLACE(agl_gpu_timestamp_set_destruct) void Destruct();
    /// Destruct, then the object's 0xc0 bytes given back (agl_gpu_timestamp_set_delete, its table's slot 1)
    GUEST_REPLACE(agl_gpu_timestamp_set_delete) void Delete();
};
static_assert(NN_OFFSETOF(GpuTimestampSet, top) == 0x08);
static_assert(NN_OFFSETOF(GpuTimestampSet, end) == 0x38);
static_assert(NN_OFFSETOF(GpuTimestampSet, memory) == 0x50);
static_assert(NN_OFFSETOF(GpuTimestampSet, buffer) == 0x90);
static_assert(sizeof(GpuTimestampSet) == 0xc0);

/// What of a frame's reports the 3D made
enum class TimestampsReported : u32 {
    None = 0,
    Start = 1u << 0,
    End = 1u << 1,
};
NN_UTIL_ENUM_FLAGS(TimestampsReported)

/// The GPU times' frame of reports (0xc8 bytes, as f_80c4fa80 makes the three): the set, and what of it was reported
struct GpuTimestampFrame {
    GpuTimestampSet set;                                       // +0x00
    TimestampsReported reported = TimestampsReported::None;    // +0xc0
    u8 reservedc4[4] = {};
};
static_assert(NN_OFFSETOF(GpuTimestampFrame, reported) == 0xc0);
static_assert(sizeof(GpuTimestampFrame) == 0xc8);

/// GpuTimes::flags
enum class GpuTimesFlag : u32 {
    None = 0,
    On = 1u << 0,
    HasTime = 1u << 1,   // the last update read the frame's reports
};
NN_UTIL_ENUM_FLAGS(GpuTimesFlag)

/// The GPU's times, by the frames that take turns (the engine's singleton)
struct GpuTimes {
    const void* pVirtuals = nullptr;   // +0x00: the image's
    GpuTime times[2];    // +0x08
    GpuTimesFlag flags = GpuTimesFlag::None;  // +0x48
    u32 frameCount = 0;  // +0x4c
    u32 currentFrame = 0;   // +0x50
    u8 reserved54[4] = {};
    GpuTimestampFrame* pRead = nullptr;     // +0x58: recorded two frames back, read now
    GpuTimestampFrame* pRecord = nullptr;   // +0x60: the 3D of this frame reports into it
    GpuTimestampFrame* pSpare = nullptr;    // +0x68
    f32 reserved70[4] = {};                 // (95, 2, 0.03 and 0.05 when made; no reader in the game)

    GpuTime& Get(u32 index) { return times[index < 2 ? index : 0]; }
    /// The frame's turn: the time of the reports two frames back, and the sets passed on (gpu_times_update)
    GUEST_REPLACE(gpu_times_update) void Update();
};
static_assert(NN_OFFSETOF(GpuTimes, flags) == 0x48);
static_assert(NN_OFFSETOF(GpuTimes, frameCount) == 0x4c);
static_assert(NN_OFFSETOF(GpuTimes, pRead) == 0x58);
static_assert(NN_OFFSETOF(GpuTimes, pSpare) == 0x68);
static_assert(sizeof(GpuTimes) == 0x80);

/// The engine's object
GpuTimes& GetGpuTimes();

/// The object the "Perf" layer item draws: what it reads of it
struct GpuTimesItemOwner {
    struct Settings {
        static constexpr u8 Flag_GpuTime = 1u << 4;   // the GPU's time is measured (job_scheduler reads the times then)
        u8 reserved00[8] = {};
        u8 flags = 0;   // +0x08: Flag_*
    };
    u8 reserved000[0xd0] = {};
    const Settings* pSettings = nullptr;   // +0xd0
};
static_assert(NN_OFFSETOF(GpuTimesItemOwner, pSettings) == 0xd0);

/// The "Perf" layer item, drawn before the layers (step 0) and after them (step 1): the default slots bound, the
/// tiled cache, and the GPU's timestamps of the frame (perf_item_draw)
GUEST_REPLACE(perf_item_draw) void DrawGpuTimesItem(GpuTimesItemOwner& owner, agl::lyr::LayerStep& step);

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
    f32 reserved054 = 0.0f;        // (0.1 when made; no reader in the game)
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

/// DynamicResolution::flags
enum class DynamicResolutionFlag : u8 {
    None = 0,
    On = 1u << 0,
    Made = 1u << 2,   // (nothing in the game reads the bit)
};
NN_UTIL_ENUM_FLAGS(DynamicResolutionFlag)

/// DynamicResolution::flags1d
enum class DynamicResolutionFlag1d : u8 {
    None = 0,
    LastTime = 1u << 2,   // the last sample counts, not the average
    DeadZone = 1u << 3,   // a small difference does not move the resolution
};
NN_UTIL_ENUM_FLAGS(DynamicResolutionFlag1d)

/// Keeps the GPU's time inside a budget
class DynamicResolution {
public:
    static constexpr u32 Action_Value = 1u << 1;
    static constexpr u32 Action_Feature = 1u << 2;

    const void* pVirtuals = nullptr;   // +0x00: the image's
    s32 frameCount = 0;             // +0x08
    u8 reserved0c[4] = {};
    DynamicResolutionFrame* pFrames = nullptr;   // +0x10
    u32 currentFrame = 0;           // +0x18
    DynamicResolutionFlag flags = DynamicResolutionFlag::None;   // +0x1c
    DynamicResolutionFlag1d flags1d = DynamicResolutionFlag1d::None;  // +0x1d
    u8 reserved1e[2] = {};
    u32 actionMask = 0;             // +0x20: by action: it is used
    f32 budget = 0.0f;              // +0x24
    f32 deadZone = 0.0f;            // +0x28
    f32 costMargin = 0.0f;          // +0x2c: added to a measured cost

    /// Two frames on the heap, each with its three actions, all of them used; the budget 92 percent of a frame
    void Initialize(sead::Heap* pHeap);
    /// The calc's update, with every pipeline
    void Update(s32 pipelineCount, RenderPipeline* const* ppPipelines);

private:
    /// Moves the frame's state until it stays the same
    void UpdateState(DynamicResolutionFrame& frame, u32 index);
    void AddRecord(DynamicResolutionFrame& frame, u32 index);
};
static_assert(NN_OFFSETOF(DynamicResolution, budget) == 0x24);

}  // namespace gsys
