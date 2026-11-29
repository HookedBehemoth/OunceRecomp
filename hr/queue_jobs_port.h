// The pass draw queues on their port (hr/port/render/draw_queue_build.h): the layers, views and queues of the engine's
// queue manager as at draw_queues_build's entry (record tags 68 / 69, model_mirror.c mirror_queue_build), their records
// the ones region E2 on the port wrote (cull_port_record, in the engine's list order), then draw_queues_build on them.
#pragma once
#include <cstdint>
#include <memory>
#include <vector>

#include "gsys/gsys_DrawList.h"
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

/// A job job_next handed out: its layer (render_job_record's job list) and entry (pass, queue, key, range), and where
/// they sit among the hand-over's objects
struct QueuePortJob {
    const port::render::QueueLayer* layer = nullptr;
    const port::render::JobEntry* entry = nullptr;
    int layer_index = -1;        // (the layer's index in its manager, [M+0x38])
    int view = -1;               // (the queue's view in the layer, QueueLayer::views; -1: a queue listed before the build)
    int queue = -1;              // (its ShapeQueue in the view)
    uint64_t guest_pass = 0;     // (the pass P as a guest address: the view element E; 0: not a view element of a setup)
    int pass_index = -1;         // (the key's pass entry in E, E+0x3828 + 0xd0 i; -1: another key)
    uint64_t guest_key = 0;      // (the key K as a guest address, E+0x3828 + 0xd0 i + 8; 0: not known)
    uint64_t mask_functions[2] = {};   // (the setup's [g_84cb5da8], [g_84ca9d48] as guest addresses (record tag 70))
    bool probe = false;          // (a probe set's job: P = X+0x258 (guest_pass), K = [X+0x250] + 0xc0 k (guest_key))
    uint64_t guest_queue = 0;    // (a probe set job's queue X+0x48 + 0x100 q as a guest address)
};

/// The frame's view pass setups (render/pass_setup.h view_passes_create, f_80553cd0; record tags 70..72,
/// model_mirror.c mirror_view_passes) on the built layers in the engine's order (their keys, pass entries, registered
/// masks and job entries), then job_next on each layer until none; returns the jobs. Run after queue_jobs_port_build.
size_t pass_setup_port_run(const GuestObjects& go);
std::vector<QueuePortJob> queue_port_jobs();
const gsys::ShapeListItem* queue_port_gsys_item(const port::render::ShapeListItem* item);

}  // namespace hr
