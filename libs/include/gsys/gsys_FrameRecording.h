#pragma once

#include "engine/engine_Boundary.h"
#include "agl/agl_Layer.h"
#include "nn/types.h"

// What the six threads record in a frame: the render jobs, then the layers (the last parts of job_scheduler's node)

namespace gsys {

/// A layer to record
struct GUEST_CLASS(vt_layer_job) LayerJob {
    enum class Kind : s32 { Layer = 0, ProfiledSteps = 1, Display = 2, SkippedSteps = 3 };
    static constexpr u32 Flag_Run = 1u << 3;

    void* pVtable = nullptr;
    u8 reserved08[8] = {};
    Kind kind = Kind::Layer;                     // +0x10
    u8 reserved14[4] = {};
    agl::lyr::Layer* pLayer = nullptr;           // +0x18
    agl::lyr::LayerDisplay* pDisplay = nullptr;  // +0x20
    u8 reserved28[4] = {};
    u32 flags = 0;                               // +0x2c: Flag_*

    /// The job class's own run: records the layer, its profiled steps, or the display's begin and end
    GUEST_REPLACE(job_scheduler_sibling) void Run();
    /// Whether its class's run (+0x10) is that one, the only class libs knows
    GUEST_VIRTUAL_IS(0x10, job_scheduler_sibling) bool IsLayerJob() const;
};
static_assert(NN_OFFSETOF(LayerJob, kind) == 0x10);
static_assert(NN_OFFSETOF(LayerJob, pLayer) == 0x18);
static_assert(NN_OFFSETOF(LayerJob, pDisplay) == 0x20);
static_assert(NN_OFFSETOF(LayerJob, flags) == 0x2c);

/// The frame's layers: two lists. Each thread takes the next one until none is left
struct LayerJobs {
    u8 reserved000[0x4d8] = {};
    s32 worker = 0;                     // +0x4d8: this thread takes the first list last
    s32 firstTaken = 0;                 // +0x4dc
    s32 secondTaken = 0;                // +0x4e0
    u8 reserved4e4[4] = {};
    s32 firstCount = 0;                 // +0x4e8
    u8 reserved4ec[4] = {};
    LayerJob* const* ppFirst = nullptr;    // +0x4f0
    s32 secondCount = 0;                // +0x4f8
    u8 reserved4fc[4] = {};
    LayerJob* const* ppSecond = nullptr;   // +0x500

    /// Records layers until both lists are empty
    void Run();

private:
    void RunFirst();
    void RunSecond();
};
static_assert(NN_OFFSETOF(LayerJobs, worker) == 0x4d8);
static_assert(NN_OFFSETOF(LayerJobs, firstCount) == 0x4e8);
static_assert(NN_OFFSETOF(LayerJobs, ppFirst) == 0x4f0);
static_assert(NN_OFFSETOF(LayerJobs, secondCount) == 0x4f8);
static_assert(NN_OFFSETOF(LayerJobs, ppSecond) == 0x500);

/// The parts of a node's work recorded here, as bits of the node's word
namespace FramePart {
constexpr u32 SortRenderJobs = 1u << 9;
constexpr u32 RenderJobs = 1u << 10;
constexpr u32 Layers = 1u << 15;
constexpr u32 All = SortRenderJobs | RenderJobs | Layers;
}  // namespace FramePart

/// One thread's share of the parts in `parts`
void RecordFrame(u32 parts);

}  // namespace gsys
