// A list's Vulkan commands at M2a: passes, clears, barriers, copies (vk_pass.cpp has the rules).
#pragma once

#include "vk_lists.h"

namespace hsd {

struct DrawCmd;

/// Direct typed pass / draw / copy / clear / barrier / query entry points (the recording thread)
void pass_set_render_targets(List* l, int n, const nvn_tex* const* colors, const nvn_view* const* cviews,
                             const nvn_tex* depth, const nvn_view* dview);
void pass_clear_color(List* l, int index, const float rgba[4], int mask);
void pass_clear_depth_stencil(List* l, float depth, int depth_mask, int stencil, int stencil_mask);
void pass_clear_texture(List* l, const nvn_tex* tex, const nvn_view* view, const NVNcopyRegion* region,
                        const void* color, int mask, int is_uint);
void pass_barrier(List* l, uint32_t bits);
void pass_copy_buffer_to_texture(List* l, uint64_t buf, const nvn_tex* tex, const nvn_view* view,
                                 const NVNcopyRegion* region, int flags);
void pass_copy_texture_to_buffer(List* l, const nvn_tex* tex, const nvn_view* view,
                                 const NVNcopyRegion* region, uint64_t buf, int flags);
void pass_copy_texture_to_texture(List* l, const nvn_tex* src, const nvn_view* sv, const NVNcopyRegion* sr,
                                  const nvn_tex* dst, const nvn_view* dv, const NVNcopyRegion* dr, int flags);
void pass_draw(List* l, const DrawCmd& dc);
void pass_dispatch(List* l, int x, int y, int z);
void pass_dispatch_indirect(List* l, uint64_t addr);
void pass_copy_buffer_to_buffer(List* l, uint64_t src, uint64_t dst, uint64_t size);
void pass_clear_buffer(List* l, uint64_t dst, uint64_t size, uint32_t value);
void pass_report_counter(List* l, uint64_t type, uint64_t addr);
void pass_reset_counter(List* l, uint64_t type);
void pass_set_render_enable(List* l, bool enable);
void pass_set_render_enable_conditional(List* l, int mode, uint64_t addr);
void pass_set_scissor(List* l, int x, int y, int w, int h);
void pass_set_viewports(List* l, int first, int n, const float (*rects)[4]);
void pass_set_copy_row_stride(List* l, int64_t stride);
/// A callee joins the list at a CallCommands (ended; before it is noted in the list's ops)
void pass_call(List* l, const List* callee);
/// An event's signal or wait: the list's command buffer ends here (its rendering too; the targets stay noted)
void pass_cut(List* l);
/// The list's end: its pass ended, its command buffer too
void pass_list_end(List* l);
/// The list's command buffer outside any rendering: a begun rendering of its own ended (its targets stay noted)
VkCommandBuffer pass_outside(List* l);
/// The list's command buffer for a host dispatch (vk_upscale.cpp), outside its rendering: before and the waiting
/// dependencies recorded first, a dispatch's own left waiting
VkCommandBuffer pass_dispatch(List* l, const Dep& before);
/// Its rendering begun again (loading) after pass_outside, with the draw's query and condition
void pass_resume(List* l);
void pass_stats(char* out, size_t cap, double frames);
/// Where a list is, for strict's events: its kind and return address, its pass (SET_RT number, size, first target)
void pass_where(const List* l, char* out, size_t cap);
/// A job begun: its pass key's formats known, it is one rendering secondary of its thread's slot (l->secondary)
void pass_job_begin(List* l);
/// The jobs' part of the 600-present line: recorded, executed, the format table, the keys drawn inline
void jobs_stats(char* out, size_t cap, double frames);

}  // namespace hsd
