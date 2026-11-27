// The pass draw queues on their port (hr/port/render/draw_queue_build.h): the layers, views and queues of the engine's
// queue manager as at draw_queues_build's entry (record tags 68 / 69, model_mirror.c mirror_queue_build), their records
// the ones region E2 on the port wrote (cull_port_record, in the engine's list order), then draw_queues_build on them.
#pragma once
#include <cstdint>
#include <memory>
#include <vector>

#include "guest_objects.h"
#include "port/render/draw_queue_types.h"

namespace hr {

/// The frame's queue managers after the build, in the order their builds began (host objects; valid until the next
/// queue_jobs_port_build)
struct QueuePortFrame;
std::vector<const port::render::QueueManager*> queue_port_managers();

/// Builds the manager from the hand-over and runs draw_queues_build; false (logged) when not handed over. Run after
/// cull_shapes_port_prepare.
bool queue_jobs_port_build(const GuestObjects& go);

/// A job job_next handed out: its layer (render_job_record's job list) and entry (pass, queue, key, range)
struct QueuePortJob {
    const port::render::QueueLayer* layer = nullptr;
    const port::render::JobEntry* entry = nullptr;
};

/// The frame's view pass setups (render/pass_setup.h view_passes_create, f_80553cd0; record tags 70..72,
/// model_mirror.c mirror_view_passes) on the built layers in the engine's order (their keys, pass entries, registered
/// masks and job entries), then job_next on each layer until none; returns the jobs. Run after queue_jobs_port_build.
size_t pass_setup_port_run(const GuestObjects& go);
std::vector<QueuePortJob> queue_port_jobs();

}  // namespace hr
