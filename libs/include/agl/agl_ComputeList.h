#pragma once

#include "agl/agl_DrawHolder.h"
#include "engine/engine_Boundary.h"
#include "agl/agl_DriverQueues.h"
#include "agl/agl_LayerList.h"

namespace agl {

namespace ComputeListOption {
constexpr u32 InParent = 1u << 0;     // no list of its own (a WaitedA job always has one)
constexpr u32 NoOverlap = 1u << 1;
constexpr u32 Overlap = 1u << 2;
}  // namespace ComputeListOption

/// The holder records a job of the kind: into a list of its own, or on into the parent's (frame_compute_list_begin).
/// sortKey -1: the list's number
GUEST_REPLACE(frame_compute_list_begin) void BeginComputeList(DrawHolder& holder, DrawHolder* pParent, u32 kind, u32 options, s32 sortKey);
/// The holder's job ends (frame_list_end_submit)
GUEST_REPLACE(frame_list_end_submit) void EndComputeList(DrawHolder& holder);

/// The render manager's queues
driver::DriverQueues& GetDriverQueues();
/// Submits one list (DriverQueues::SubmitLists of it alone)
GUEST_REPLACE(layer_list_submit) void SubmitLayerList(const lyr::LayerList* pList, u32 kind, bool flushes, bool finishes);

}  // namespace agl
