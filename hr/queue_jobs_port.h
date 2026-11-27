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

}  // namespace hr
