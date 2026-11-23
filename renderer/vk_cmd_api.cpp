/* Direct, typed Vulkan command-recording entry points (renderer/api/gpu_cmd_api.h).
   Stage 1 establishes the complete typed table; every unimplemented entry point terminates fatally (no silent no-ops
   and no fallback to an old path). Stage 2 replaces each stub with direct single-pass Vulkan recording and deletes the
   NOP_* record/decode layer. */
#include "gpu_cmd_api.h"
#include "os.h"
#include "vk_internal.h"
#include <cstdlib>

namespace hsd {
namespace {

[[noreturn]] void fatal_stub(const char* name) {
    logf("gpu_cmd_api: FATAL: unimplemented command stub reached: %s", name);
    if (host && host->log_flush) host->log_flush();
    os_exit(88);
    std::abort();
}

void stub_signal_event(void*, uint64_t, uint32_t, uint32_t) { fatal_stub("signal_event"); }
void stub_wait_event(void*, uint64_t, uint32_t, uint32_t) { fatal_stub("wait_event"); }
void stub_barrier(void*, uint32_t) { fatal_stub("barrier"); }
void stub_report_counter(void*, uint64_t, uint64_t) { fatal_stub("report_counter"); }
void stub_reset_counter(void*, uint64_t) { fatal_stub("reset_counter"); }
void stub_set_render_enable(void*, int) { fatal_stub("set_render_enable"); }
void stub_set_render_enable_conditional(void*, int, uint64_t) { fatal_stub("set_render_enable_conditional"); }
void stub_copy_buffer_to_buffer(void*, uint64_t, uint64_t, uint64_t) { fatal_stub("copy_buffer_to_buffer"); }
void stub_clear_buffer(void*, uint64_t, uint64_t, uint32_t) { fatal_stub("clear_buffer"); }
void stub_update_uniform_buffer(void*, uint64_t, uint64_t, const void*) { fatal_stub("update_uniform_buffer"); }
void stub_set_copy_row_stride(void*, int64_t) { fatal_stub("set_copy_row_stride"); }
void stub_copy_buffer_to_texture(void*, uint64_t, const nvn_tex*, const nvn_view*, const NVNcopyRegion*, int) {
    fatal_stub("copy_buffer_to_texture");
}
void stub_copy_texture_to_buffer(void*, const nvn_tex*, const nvn_view*, const NVNcopyRegion*, uint64_t, int) {
    fatal_stub("copy_texture_to_buffer");
}
void stub_copy_texture_to_texture(void*, const nvn_tex*, const nvn_view*, const NVNcopyRegion*, const nvn_tex*,
                                  const nvn_view*, const NVNcopyRegion*, int) {
    fatal_stub("copy_texture_to_texture");
}
void stub_clear_color(void*, int, const float[4], int) { fatal_stub("clear_color"); }
void stub_clear_depth_stencil(void*, float, int, int, int) { fatal_stub("clear_depth_stencil"); }
void stub_clear_texture(void*, const nvn_tex*, const nvn_view*, const NVNcopyRegion*, const void*, int, int) {
    fatal_stub("clear_texture");
}
void stub_set_render_targets(void*, int, const nvn_tex* const*, const nvn_view* const*, const nvn_tex*,
                             const nvn_view*) {
    fatal_stub("set_render_targets");
}
void stub_set_viewports(void*, int, int, const float (*)[4]) { fatal_stub("set_viewports"); }
void stub_set_scissor(void*, int, int, int, int) { fatal_stub("set_scissor"); }
void stub_set_depth_range(void*, float, float) { fatal_stub("set_depth_range"); }
void stub_bind_program(void*, const nvn_prog*, int) { fatal_stub("bind_program"); }
void stub_bind_blend_state(void*, const nvn_blend_st*) { fatal_stub("bind_blend_state"); }
void stub_bind_color_state(void*, const nvn_color_st*) { fatal_stub("bind_color_state"); }
void stub_bind_channel_mask_state(void*, const nvn_chmask_st*) { fatal_stub("bind_channel_mask_state"); }
void stub_bind_multisample_state(void*, const nvn_ms_st*) { fatal_stub("bind_multisample_state"); }
void stub_bind_polygon_state(void*, const nvn_poly_st*) { fatal_stub("bind_polygon_state"); }
void stub_bind_depth_stencil_state(void*, const nvn_ds_st*) { fatal_stub("bind_depth_stencil_state"); }
void stub_set_blend_color(void*, const float[4]) { fatal_stub("set_blend_color"); }
void stub_set_stencil(void*, int, int, int) { fatal_stub("set_stencil"); }
void stub_set_polygon_offset_clamp(void*, float, float, float) { fatal_stub("set_polygon_offset_clamp"); }
void stub_set_depth_clamp(void*, int) { fatal_stub("set_depth_clamp"); }
void stub_set_rasterizer_discard(void*, int) { fatal_stub("set_rasterizer_discard"); }
void stub_set_primitive_restart(void*, int, int) { fatal_stub("set_primitive_restart"); }
void stub_bind_vertex_attribs(void*, int, int, const uint32_t*) { fatal_stub("bind_vertex_attribs"); }
void stub_bind_vertex_streams(void*, int, int, const nvn_vs_st*) { fatal_stub("bind_vertex_streams"); }
void stub_bind_vertex_buffers(void*, int, int, const NVNbufferRange*) { fatal_stub("bind_vertex_buffers"); }
void stub_bind_uniform_buffer(void*, int, int, uint64_t, uint64_t) { fatal_stub("bind_uniform_buffer"); }
void stub_bind_storage_buffer(void*, int, int, uint64_t, uint64_t) { fatal_stub("bind_storage_buffer"); }
void stub_bind_buffers_deferred(void*, int, int, int, int, uint64_t, const NVNbufferRange*) {
    fatal_stub("bind_buffers_deferred");
}
void stub_bind_textures(void*, int, int, int, uint64_t, const uint64_t*) { fatal_stub("bind_textures"); }
void stub_bind_samplers(void*, int, int, int, uint64_t, const uint64_t*) { fatal_stub("bind_samplers"); }
void stub_bind_images(void*, int, int, int, uint64_t, const uint64_t*) { fatal_stub("bind_images"); }
void stub_set_texture_pool(void*, const nvn_dpool*) { fatal_stub("set_texture_pool"); }
void stub_set_sampler_pool(void*, const nvn_dpool*) { fatal_stub("set_sampler_pool"); }
void stub_push_constants(void*, uint32_t, uint32_t, uint32_t, const void*) { fatal_stub("push_constants"); }
void stub_draw_arrays(void*, int, int, int, int, int) { fatal_stub("draw_arrays"); }
void stub_draw_elements(void*, int, int, int, int, int, int, uint64_t) { fatal_stub("draw_elements"); }
void stub_draw_indirect(void*, int, int, int, uint64_t, uint64_t, uint64_t, int, int) { fatal_stub("draw_indirect"); }
void stub_draw_mesh(void*, int, int, int, int, uint64_t, uint64_t, int, int) { fatal_stub("draw_mesh"); }
void stub_dispatch_compute(void*, int, int, int) { fatal_stub("dispatch_compute"); }
void stub_dispatch_compute_indirect(void*, uint64_t) { fatal_stub("dispatch_compute_indirect"); }

const GpuCmdApi kCmdApi = {
    stub_signal_event,
    stub_wait_event,
    stub_barrier,
    stub_report_counter,
    stub_reset_counter,
    stub_set_render_enable,
    stub_set_render_enable_conditional,
    stub_copy_buffer_to_buffer,
    stub_clear_buffer,
    stub_update_uniform_buffer,
    stub_set_copy_row_stride,
    stub_copy_buffer_to_texture,
    stub_copy_texture_to_buffer,
    stub_copy_texture_to_texture,
    stub_clear_color,
    stub_clear_depth_stencil,
    stub_clear_texture,
    stub_set_render_targets,
    stub_set_viewports,
    stub_set_scissor,
    stub_set_depth_range,
    stub_bind_program,
    stub_bind_blend_state,
    stub_bind_color_state,
    stub_bind_channel_mask_state,
    stub_bind_multisample_state,
    stub_bind_polygon_state,
    stub_bind_depth_stencil_state,
    stub_set_blend_color,
    stub_set_stencil,
    stub_set_polygon_offset_clamp,
    stub_set_depth_clamp,
    stub_set_rasterizer_discard,
    stub_set_primitive_restart,
    stub_bind_vertex_attribs,
    stub_bind_vertex_streams,
    stub_bind_vertex_buffers,
    stub_bind_uniform_buffer,
    stub_bind_storage_buffer,
    stub_bind_buffers_deferred,
    stub_bind_textures,
    stub_bind_samplers,
    stub_bind_images,
    stub_set_texture_pool,
    stub_set_sampler_pool,
    stub_push_constants,
    stub_draw_arrays,
    stub_draw_elements,
    stub_draw_indirect,
    stub_draw_mesh,
    stub_dispatch_compute,
    stub_dispatch_compute_indirect,
};

}  // namespace
}  // namespace hsd

extern "C" MKWVK_EXPORT const GpuCmdApi* gpu_cmd_api(void) { return &hsd::kCmdApi; }
