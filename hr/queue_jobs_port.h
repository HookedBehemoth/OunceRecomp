// The pass draw queues and view pass setups on libs (gsys_RenderPipeline.cpp): the pipelines, queue sets and queues of
// the engine's pipeline manager as at the queue build's entry (record tags 68 / 69, model_mirror.c mirror_queue_build),
// their records the ones region E2 on the port wrote (cull_port_record, in the engine's list order), then
// gsys::RenderPipelineManager::BuildDrawQueues on them; then each view's gsys::RenderPipeline::CreateViewPasses (record
// tags 70..72, model_mirror.c mirror_view_passes) and the jobs NextJob hands out.
#pragma once
#include <cstdint>
#include <vector>

#include "gsys/gsys_RenderPipeline.h"
#include "guest_objects.h"

namespace hr {

/// Builds the managers from the hand-over and runs the build; false (logged) when not handed over. Run after
/// cull_shapes_port_prepare.
bool queue_jobs_port_build(const GuestObjects& go);

/// A job NextJob handed out: its pipeline (render_job_record's job list) and entry (pass, queue, key, range), and where
/// they sit among the hand-over's objects
struct QueuePortJob {
    const gsys::RenderPipeline* pipeline = nullptr;
    const gsys::RenderJobEntry* entry = nullptr;
    int pipeline_index = -1;     // (the pipeline's index in its manager, [M+0x38])
    int view = -1;               // (the queue's queue set in the pipeline; -1: a queue listed before the build)
    int queue = -1;              // (its queue in the set)
    uint64_t guest_pass = 0;     // (the pass P as a guest address: the view element E; 0: not a view element of a setup)
    int pass_index = -1;         // (the key's pass entry in E, E+0x3828 + 0xd0 i; -1: another key)
    uint64_t guest_key = 0;      // (the key K as a guest address, E+0x3828 + 0xd0 i + 8; 0: not known)
    uint64_t mask_functions[2] = {};   // (the setup's [g_84cb5da8], [g_84ca9d48] as guest addresses (record tag 70))
    bool probe = false;          // (a probe set's job: P = X+0x258 (guest_pass), K = [X+0x250] + 0xc0 k (guest_key))
    uint64_t guest_queue = 0;    // (a probe set job's queue X+0x48 + 0x100 q as a guest address)
};

/// The frame's view pass setups (gsys::RenderPipeline::CreateViewPasses, f_80553cd0) on the built pipelines in the
/// engine's order (their keys, pass entries, registered masks and job entries), then NextJob on each pipeline until
/// none; returns the jobs. Run after queue_jobs_port_build.
size_t pass_setup_port_run(const GuestObjects& go);
std::vector<QueuePortJob> queue_port_jobs();

}  // namespace hr
