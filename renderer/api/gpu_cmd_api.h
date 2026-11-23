/* Direct, typed Vulkan command-recording ABI (ounce_renderer.so -> runtime/nvn_native.c).
   One recording pass: each NVN command proc calls directly into its typed Vulkan recorder function on the calling
   thread, with no intermediate NOP_* opcode serialization/decoding and no runtime version negotiation.
   During Stage 1-2 migration, every unimplemented entry point is a fatal stub (never a silent no-op). */
#ifndef OUNCE_GPU_CMD_API_H
#define OUNCE_GPU_CMD_API_H

#include <stdint.h>
#include "rx_nvn.h"

#ifdef __cplusplus
extern "C" {
#endif

#if defined(_WIN32) && defined(MKWVK_BUILDING)
#define GPU_CMD_EXPORT __declspec(dllexport)
#else
#define GPU_CMD_EXPORT
#endif

typedef struct GpuCmdApi {
    /* Events and barriers */
    void (*signal_event)(void *list, uint64_t gpu, uint32_t mode, uint32_t value);
    void (*wait_event)(void *list, uint64_t gpu, uint32_t mode, uint32_t value);
    void (*barrier)(void *list, uint32_t bits);

    /* Queries and conditional rendering */
    void (*report_counter)(void *list, uint64_t type, uint64_t addr);
    void (*reset_counter)(void *list, uint64_t type);
    void (*set_render_enable)(void *list, int enable);
    void (*set_render_enable_conditional)(void *list, int mode, uint64_t addr);

    /* Copies and clears */
    void (*copy_buffer_to_buffer)(void *list, uint64_t src, uint64_t dst, uint64_t size);
    void (*clear_buffer)(void *list, uint64_t dst, uint64_t size, uint32_t value);
    void (*update_uniform_buffer)(void *list, uint64_t dst, uint64_t size, const void *data);
    void (*set_copy_row_stride)(void *list, int64_t stride);
    void (*copy_buffer_to_texture)(void *list, uint64_t buf, const nvn_tex *tex, const nvn_view *view,
                                   const NVNcopyRegion *region, int flags);
    void (*copy_texture_to_buffer)(void *list, const nvn_tex *tex, const nvn_view *view,
                                   const NVNcopyRegion *region, uint64_t buf, int flags);
    void (*copy_texture_to_texture)(void *list, const nvn_tex *src, const nvn_view *sv, const NVNcopyRegion *sr,
                                    const nvn_tex *dst, const nvn_view *dv, const NVNcopyRegion *dr, int flags);
    void (*clear_color)(void *list, int index, const float rgba[4], int mask);
    void (*clear_depth_stencil)(void *list, float depth, int depth_mask, int stencil, int stencil_mask);
    void (*clear_texture)(void *list, const nvn_tex *tex, const nvn_view *view, const NVNcopyRegion *region,
                          const void *color, int mask, int is_uint);

    /* Render targets and viewport/scissor */
    void (*set_render_targets)(void *list, int n, const nvn_tex *const *colors, const nvn_view *const *cviews,
                               const nvn_tex *depth, const nvn_view *dview);
    void (*set_viewports)(void *list, int first, int n, const float (*rects)[4]);
    void (*set_scissor)(void *list, int x, int y, int w, int h);
    void (*set_depth_range)(void *list, float near_z, float far_z);

    /* Programs and fixed-function state */
    void (*bind_program)(void *list, const nvn_prog *prog, int stages);
    void (*bind_blend_state)(void *list, const nvn_blend_st *st);
    void (*bind_color_state)(void *list, const nvn_color_st *st);
    void (*bind_channel_mask_state)(void *list, const nvn_chmask_st *st);
    void (*bind_multisample_state)(void *list, const nvn_ms_st *st);
    void (*bind_polygon_state)(void *list, const nvn_poly_st *st);
    void (*bind_depth_stencil_state)(void *list, const nvn_ds_st *st);
    void (*set_blend_color)(void *list, const float rgba[4]);
    void (*set_stencil)(void *list, int face, int which, int value);
    void (*set_polygon_offset_clamp)(void *list, float factor, float units, float clamp);
    void (*set_depth_clamp)(void *list, int enable);
    void (*set_rasterizer_discard)(void *list, int enable);
    void (*set_primitive_restart)(void *list, int enable, int index);

    /* Vertex and resource bindings */
    void (*bind_vertex_attribs)(void *list, int first, int n, const uint32_t *st);
    void (*bind_vertex_streams)(void *list, int first, int n, const nvn_vs_st *st);
    void (*bind_vertex_buffers)(void *list, int first, int n, const NVNbufferRange *ranges);
    void (*bind_uniform_buffer)(void *list, int stage, int slot, uint64_t addr, uint64_t size);
    void (*bind_storage_buffer)(void *list, int stage, int slot, uint64_t addr, uint64_t size);
    void (*bind_buffers_deferred)(void *list, int ssbo, int stage, int first, int n, uint64_t src,
                                  const NVNbufferRange *ranges);
    void (*bind_textures)(void *list, int stage, int first, int n, uint64_t src, const uint64_t *handles);
    void (*bind_samplers)(void *list, int stage, int first, int n, uint64_t src, const uint64_t *handles);
    void (*bind_images)(void *list, int stage, int first, int n, uint64_t src, const uint64_t *handles);
    void (*set_texture_pool)(void *list, const nvn_dpool *pool);
    void (*set_sampler_pool)(void *list, const nvn_dpool *pool);
    void (*push_constants)(void *list, uint32_t stage, uint32_t offset, uint32_t size, const void *data);

    /* Draws and dispatches */
    void (*draw_arrays)(void *list, int prim, int first, int count, int base_instance, int instances);
    void (*draw_elements)(void *list, int prim, int itype, int count, int base_vertex, int base_instance,
                          int instances, uint64_t ibuf);
    void (*draw_indirect)(void *list, int indexed, int prim, int itype, uint64_t ibuf, uint64_t indirect,
                          uint64_t count_addr, int max_draws, int stride);
    void (*draw_mesh)(void *list, int kind, int x, int y, int z, uint64_t indirect, uint64_t count_addr,
                      int max_draws, int stride);
    void (*dispatch_compute)(void *list, int x, int y, int z);
    void (*dispatch_compute_indirect)(void *list, uint64_t addr);
} GpuCmdApi;

/* Every entry point in GpuCmdApi, for complete table validation (no NULL slots allowed). */
#define GPU_CMD_API_ENTRIES(X)                                                                             \
    X(signal_event) X(wait_event) X(barrier)                                                               \
    X(report_counter) X(reset_counter) X(set_render_enable) X(set_render_enable_conditional)               \
    X(copy_buffer_to_buffer) X(clear_buffer) X(update_uniform_buffer) X(set_copy_row_stride)               \
    X(copy_buffer_to_texture) X(copy_texture_to_buffer) X(copy_texture_to_texture)                         \
    X(clear_color) X(clear_depth_stencil) X(clear_texture)                                                 \
    X(set_render_targets) X(set_viewports) X(set_scissor) X(set_depth_range)                               \
    X(bind_program) X(bind_blend_state) X(bind_color_state) X(bind_channel_mask_state)                     \
    X(bind_multisample_state) X(bind_polygon_state) X(bind_depth_stencil_state)                            \
    X(set_blend_color) X(set_stencil) X(set_polygon_offset_clamp)                                          \
    X(set_depth_clamp) X(set_rasterizer_discard) X(set_primitive_restart)                                  \
    X(bind_vertex_attribs) X(bind_vertex_streams) X(bind_vertex_buffers)                                   \
    X(bind_uniform_buffer) X(bind_storage_buffer) X(bind_buffers_deferred)                                 \
    X(bind_textures) X(bind_samplers) X(bind_images)                                                       \
    X(set_texture_pool) X(set_sampler_pool) X(push_constants)                                              \
    X(draw_arrays) X(draw_elements) X(draw_indirect) X(draw_mesh)                                          \
    X(dispatch_compute) X(dispatch_compute_indirect)

GPU_CMD_EXPORT const GpuCmdApi *gpu_cmd_api(void);

#ifdef __cplusplus
}
#endif

#endif /* OUNCE_GPU_CMD_API_H */
