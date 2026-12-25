/* Typed Vulkan command recording (libs/src/gfx/gfx_CommandBuffer.cpp -> renderer/vk_cmd_api.cpp): one function a
   command, on the calling thread, into the list it is given (nvn_cmd_record: a command buffer's open one; NULL is counted
   as a bad call). What a command points at is read during the call: a texture object may change or go afterwards. A count
   or a mode no list has stops the game */
#ifndef OUNCE_GPU_CMD_API_H
#define OUNCE_GPU_CMD_API_H

#include <stdint.h>
#include "nn/gfx/gfx_FixedState.h"   /* (the fixed state's values, libs') */
#include "rx_nvn.h"

extern "C" {

/* Events and barriers */
struct gpu_event;   /* (vk_list_api.h) */
/* event set to the value once the work before it is done; the work after it waits until event has the value */
void gpu_signal_event(void *list, struct gpu_event *event, uint32_t value);
void gpu_wait_event(void *list, struct gpu_event *event, uint32_t value);
void gpu_barrier(void *list, uint32_t bits);

/* Queries and conditional rendering */
void gpu_report_counter(void *list, uint64_t type, uint64_t addr);
void gpu_reset_counter(void *list, uint64_t type);
void gpu_set_render_enable(void *list, int enable);
void gpu_set_render_enable_conditional(void *list, int mode, uint64_t addr);

/* Copies and clears */
void gpu_copy_buffer_to_buffer(void *list, uint64_t src, uint64_t dst, uint64_t size);
void gpu_clear_buffer(void *list, uint64_t dst, uint64_t size, uint32_t value);
void gpu_update_uniform_buffer(void *list, uint64_t dst, uint64_t size, const void *data);
void gpu_set_copy_row_stride(void *list, int64_t stride);
void gpu_copy_buffer_to_texture(void *list, uint64_t buf, const nvn_tex *tex, const nvn_view *view,
                                const NVNcopyRegion *region, int flags);
void gpu_copy_texture_to_buffer(void *list, const nvn_tex *tex, const nvn_view *view,
                                const NVNcopyRegion *region, uint64_t buf, int flags);
void gpu_copy_texture_to_texture(void *list, const nvn_tex *src, const nvn_view *sv, const NVNcopyRegion *sr,
                                 const nvn_tex *dst, const nvn_view *dv, const NVNcopyRegion *dr, int flags);
void gpu_clear_color(void *list, int index, const float rgba[4], int mask);
void gpu_clear_depth_stencil(void *list, float depth, int depth_mask, int stencil, int stencil_mask);
void gpu_clear_texture(void *list, const nvn_tex *tex, const nvn_view *view, const NVNcopyRegion *region,
                       const void *color, int mask, int is_uint);

/* Render targets and viewport/scissor */
void gpu_set_render_targets(void *list, int n, const nvn_tex *const *colors, const nvn_view *const *cviews,
                            const nvn_tex *depth, const nvn_view *dview);
void gpu_set_viewports(void *list, int first, int n, const float (*rects)[4]);
void gpu_set_scissor(void *list, int x, int y, int w, int h);
void gpu_set_depth_range(void *list, float near_z, float far_z);

/* Programs and fixed-function state */
void gpu_bind_program(void *list, const nvn_prog *prog, int stages);
void gpu_bind_blend_state(void *list, const nn::gfx::BlendTargetState *st);
void gpu_bind_color_state(void *list, const nn::gfx::ColorState *st);
void gpu_bind_channel_mask_state(void *list, const nn::gfx::ChannelMaskState *st);
void gpu_bind_multisample_state(void *list, const nn::gfx::MultisampleState *st);
void gpu_bind_polygon_state(void *list, const nn::gfx::PolygonState *st);
void gpu_bind_depth_stencil_state(void *list, const nn::gfx::DepthStencilTestState *st);
void gpu_set_blend_color(void *list, const float rgba[4]);
void gpu_set_stencil(void *list, int face, int which, int value);
void gpu_set_polygon_offset_clamp(void *list, float factor, float units, float clamp);
void gpu_set_depth_clamp(void *list, int enable);
void gpu_set_rasterizer_discard(void *list, int enable);
void gpu_set_primitive_restart(void *list, int enable, int index);

/* Vertex and resource bindings */
void gpu_bind_vertex_attribs(void *list, int first, int n, const nn::gfx::VertexAttribState *st);
void gpu_bind_vertex_streams(void *list, int first, int n, const nn::gfx::VertexStreamState *st);
void gpu_bind_vertex_buffers(void *list, int first, int n, const NVNbufferRange *ranges);
void gpu_bind_uniform_buffer(void *list, int stage, int slot, uint64_t addr, uint64_t size);
void gpu_bind_storage_buffer(void *list, int stage, int slot, uint64_t addr, uint64_t size);
void gpu_bind_buffers_deferred(void *list, int ssbo, int stage, int first, int n, uint64_t src,
                               const NVNbufferRange *ranges);
void gpu_bind_textures(void *list, int stage, int first, int n, uint64_t src, const uint64_t *handles);
void gpu_bind_samplers(void *list, int stage, int first, int n, uint64_t src, const uint64_t *handles);
void gpu_bind_images(void *list, int stage, int first, int n, uint64_t src, const uint64_t *handles);
void gpu_set_texture_pool(void *list, const nvn_dpool *pool);
void gpu_set_sampler_pool(void *list, const nvn_dpool *pool);
void gpu_push_constants(void *list, uint32_t stage, uint32_t offset, uint32_t size, const void *data);

/* Draws and dispatches */
void gpu_draw_arrays(void *list, int prim, int first, int count, int base_instance, int instances);
void gpu_draw_elements(void *list, int prim, int itype, int count, int base_vertex, int base_instance,
                       int instances, uint64_t ibuf);
void gpu_draw_indirect(void *list, int indexed, int prim, int itype, uint64_t ibuf, uint64_t indirect,
                       uint64_t count_addr, int max_draws, int stride);
void gpu_draw_mesh(void *list, int kind, int x, int y, int z, uint64_t indirect, uint64_t count_addr,
                   int max_draws, int stride);
void gpu_dispatch_compute(void *list, int x, int y, int z);
void gpu_dispatch_compute_indirect(void *list, uint64_t addr);

}

#endif /* OUNCE_GPU_CMD_API_H */
