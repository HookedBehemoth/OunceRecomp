// A list's Vulkan commands for passes, clears, barriers, copies (vk_pass.cpp has the rules).
#pragma once

#include "vk_lists.h"

namespace hsd {

struct DrawCmd;

/// Direct typed pass / draw / copy / clear / barrier / query entry points (the recording thread)
void pass_set_render_targets(List* l, int n, const vk::Texture* const* colors, const vk::TextureView* const* cviews,
                             const vk::Texture* depth, const vk::TextureView* dview);
void pass_clear_color(List* l, int index, const float rgba[4], int mask);
void pass_clear_depth_stencil(List* l, float depth, int depth_mask, int stencil, int stencil_mask);
void pass_clear_texture(List* l, const vk::Texture* tex, const vk::TextureView* view, const nn::gfx::CopyRegion* region,
                        const void* color, int mask);
void pass_barrier(List* l, uint32_t bits);
void pass_copy_buffer_to_texture(List* l, uint64_t buf, const vk::Texture* tex, const vk::TextureView* view,
                                 const nn::gfx::CopyRegion* region, nvn::CopyFlags flags);
void pass_copy_texture_to_buffer(List* l, const vk::Texture* tex, const vk::TextureView* view,
                                 const nn::gfx::CopyRegion* region, uint64_t buf, nvn::CopyFlags flags);
void pass_copy_texture_to_texture(List* l, const vk::Texture* src, const vk::TextureView* sv, const nn::gfx::CopyRegion* sr,
                                  const vk::Texture* dst, const vk::TextureView* dv, const nn::gfx::CopyRegion* dr, nvn::CopyFlags flags);
void pass_draw(List* l, const DrawCmd& dc);
void pass_dispatch(List* l, int x, int y, int z);
void pass_dispatch_indirect(List* l, uint64_t addr);
void pass_clear_buffer(List* l, uint64_t dst, uint64_t size, uint32_t value);
void pass_report_counter(List* l, nn::gfx::CounterType type, uint64_t addr);
void pass_reset_counter(List* l, nn::gfx::CounterType type);
void pass_set_render_enable(List* l, bool enable);
void pass_set_render_enable_conditional(List* l, int mode, uint64_t addr);
void pass_set_scissor(List* l, int x, int y, int w, int h);
void pass_set_viewports(List* l, int first, int n, const float (*rects)[4]);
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
