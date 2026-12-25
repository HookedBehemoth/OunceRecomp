// Dispatches and the buffer ops.
//
// A list's compute state is its own (NVN keeps the compute program and stage 5's bindings beside the graphics ones): the
// compute program, stage 5's uniform and storage buffers, texture and image handles, and the pushed compute constants. A
// dispatch (direct or indirect) in a list that records is recorded outside its rendering: the bound program's variant
// (one per code, translated from the code alone; the bound handles are checked against it), its driver bank (NVN2
// compute's packed c0: the grid, the pushed constants, the uniform and storage buffer tables, the texture and image
// handles) and its uniform buffers' address table in the frame arena, the push data, vkCmdDispatch or vkCmdDispatchIndirect
// on the arguments in their region (the grid reaches the program as NumWorkgroups: the translator folds c0's grid words into
// it, so the GPU reads an indirect dispatch's counts). Programs are translated by the forked translator with the step-B
// interface on the shared shader workers when the game sets them (vk_work.h; a dispatch whose variant is not made yet
// makes it on its own thread, or waits for the worker that has it: never skipped, at the load as in play), or ahead of the
// game (vk_shader.h compute_precompile), and kept in ounce_renderer_compute.bin.
// Copies between buffers and buffer clears are recorded where they are, outside a rendering.
#pragma once

#include <cstdint>

#include "vk_lists.h"

namespace hsd {

/// Direct typed compute state updates
void compute_bind_program(List* l, vk::Program* prog, int stages);
void compute_bind_uniform_buffer(List* l, int slot, uint64_t addr, uint64_t size);
void compute_bind_storage_buffer(List* l, int slot, uint64_t addr, uint64_t size);
void compute_bind_buffers_deferred(List* l, bool ssbo, int first, int n, const NVNbufferRange* ranges);
void compute_bind_handles(List* l, int kind, int first, int n, uint64_t src, const uint64_t* handles);
void compute_push_constants(List* l, uint32_t offset, uint32_t size, const void* data);
void compute_update_uniform_buffer(List* l, uint64_t dst, uint64_t size);
/// The list's command buffer, what waits recorded first (vk_pass.cpp)
using CmdOf = VkCommandBuffer (*)(List*);
/// Direct / indirect dispatches in a list that records, its rendering ended
void compute_dispatch(List* l, int x, int y, int z, CmdOf cmd);
void compute_dispatch_indirect(List* l, uint64_t addr, CmdOf cmd);
/// CopyBufferToBuffer / ClearBuffer in a list that records, its rendering ended
void compute_copy_buffer(List* l, uint64_t src, uint64_t dst, uint64_t size, CmdOf cmd);
void compute_clear_buffer(List* l, uint64_t dst, uint64_t size, uint32_t value, CmdOf cmd);
void compute_list_free(List* l);
/// Another compute program was bound in the list's command buffer (vk_query.cpp's resolve step)
void compute_invalidate(List* l);
/// (gpu_queue_submit) the deferred handle words of l's and its callees' banks copied from the game's arrays now
void compute_list_submitted(const List* l);
/// (vk::CreateProgram) a compute program's variant made (from the cache, or translated), on a worker
void compute_program_made(vk::Program* p);
void compute_slot_free(ComputeSlot* s);
/// The 600-present lines
void compute_log(double frames);
int64_t compute_objects_made();   // (none is ever destroyed)
/// (debug.dlist) what a compute program reads of the bound state (its first variant's interface, slots by its layout) and
/// its code key; false while it is not read or translated, or not a compute program
struct DlStageUse;
bool compute_uses(const vk::Program& p, DlStageUse& out, uint64_t& key);

}  // namespace hsd
