// A draw: the list's program variant, its dynamic state, the vertex and index buffers in their pools' regions, the uniform
// buffers' address table and the driver banks in the frame arena, the push data, the draw call, on the recording thread in
// the list's command buffer inside the pass vk_pass.cpp opened.
// Whatever skips a draw is counted by reason. Deferred handle binds: the bank words they fill are copied from the game's
// array at the guest's submit (draw_list_submitted).
#pragma once

#include <cstdint>

#include "vk_lists.h"

namespace hsd {

struct DState;
struct DrawCmd {
    enum Kind : uint8_t { Arrays, Elements, Indirect, Mesh } kind = Arrays;
    bool indexed = false;
    int prim = 0, itype = 0;
    int first = 0, count = 0, base_vertex = 0, base_instance = 0, instances = 0;
    int max_draws = 0, stride = 0;
    int mesh_kind = 0, x = 0, y = 0, z = 0;
    uint64_t ibuf = 0, indirect = 0, count_addr = 0;
};
bool draw_log_frame();   // (debug.drawlog's frame)
/// (debug.drawlog) " bt <x30> <return addresses up the guest's x29 chain>" of the recording thread now, appended at b[k];
/// the new length. Names the guest function that records a draw, a dispatch or a job call (the pass) and the layer step
int drawlog_bt(char* b, int k, int cap);
/// debug.blockdump=<present>: that frame's bound uniform and storage buffers, written to blockdump.tsv (one line per binding)
/// and blockdump.bin (each distinct address+size once, at most 1 MB of each) in the run's folder
bool blockdump_frame();
/// A dispatch's number in its list (List::logged, shared with the draws): the blockdump's and the drawlog's dn
uint32_t draw_number(const List* l);
void blockdump_buffer(const List* l, const char* what, uint64_t prog, int stage, char type, int slot, uint64_t addr, uint64_t size);
/// Direct access to the list's draw state (allocated on first use)
DState& draw_state_mut(List* l);
void draw_update_uniform_buffer(List* l, uint64_t dst, uint64_t size, const void* data);
void draw_log_dispatch(const List* l, bool indirect, int x, int y, int z, uint64_t addr);
void draw_log_buffer_op(const List* l, bool is_clear, uint64_t a, uint64_t b, uint64_t c);
/// A draw command; recording: the list's pass is begun in l->cur
void draw_emit(List* l, const DrawCmd& cmd, bool recording);
/// (the display-list viewer's highlight, vk_dlview.cpp) the list's last draw, just drawn, drawn again with a flat magenta
/// fragment stage into its first colour target, with no depth or stencil test and no blending; the next draw sets all again
void draw_flat(List* l, const DrawCmd& cmd);
/// A clear of some channels of a colour target, or of some bits of the stencil: Vulkan's clears write them all. Drawn in the
/// rendering of p's targets that is begun in l->cur; the next draw sets all its state again
void draw_clear_color(List* l, const PassRec& p, const VkRect2D& rect, const float rgba[4], uint32_t channels);
void draw_clear_stencil(List* l, const PassRec& p, const VkRect2D& rect, uint32_t value, uint32_t mask);
/// The command buffer's state is undefined (a secondary was executed in it): the next draw sets all again
void draw_invalidate(List* l);
/// A compute step was recorded in the list's command buffer: its push data replaced the draws' (push data is shared by all
/// stages); the graphics shaders, dynamic state, vertex input, buffers and the heaps (bound again at the same addresses) hold
void draw_push_invalidate(List* l);
/// The list's draw state goes with it
void draw_list_free(List* l);
/// (gpu_queue_submit) the deferred binds' bank words of l and its callees copied from the game's arrays now
void draw_list_submitted(const List* l);
/// The address table's entries for a region's guest range
void draw_table_set(uint32_t index, uint64_t value);   // (a granule's entry, or a split granule's page entry: bda_emit.h)
uint64_t draw_table_null(uint64_t guest);   // (the distance that puts guest's granule in the null window)

/// The frame arena of a command slot (vk_cmd.h): bump allocations in mapped device memory, reset with the slot
struct Arena;
void arena_reset(Arena* a);

/// The 600-present lines: draws by reason and list kind, programs, heap, state
void draw_log(double frames);
/// Since the start, all threads: draws recorded, and draws skipped because their program or variant was not ready yet (read or
/// translated by the shader workers). Any thread; the counts of a thread drawing meanwhile may be a draw behind
int64_t draws_recorded();
/// (vk_compute.cpp) bytes of the slot's frame arena; the BDA window table's address; 64 KB of zeros
struct CmdSlot;
void draw_arena(CmdSlot* slot, uint32_t bytes, uint8_t*& map, VkDeviceAddress& addr);
/// the same, with the arena chunk's buffer and the offset in it (an indirect draw's arguments)
void draw_arena_buffer(CmdSlot* slot, uint32_t bytes, uint8_t*& map, VkDeviceAddress& addr, VkBuffer& buf, VkDeviceSize& off);
VkDeviceAddress draw_window_table();
VkDeviceAddress draw_zero_address();
void draw_meshlog_after();

}  // namespace hsd
