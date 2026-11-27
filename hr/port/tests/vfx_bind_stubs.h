// Test support, not a port: no engine code to verify against.
// The phase-2 bind hooks (hr/port/vfx/bind_hooks.h) for the vfx test hosts that do not reach the binds: every call
// aborts with its name. A host derives its hooks from VfxBindHooksUnexpected instead of VfxHooks and overrides what
// its cases reach. The buffer map / flush (render/cull_cpu_shapes.h) abort the same way; a host that defines them itself
// defines VFX_BIND_STUBS_NO_BUFFER first.
#pragma once

#include <cstdio>
#include <cstdlib>

#include "port/render/cull_cpu_shapes.h"
#include "port/vfx/hooks.h"

namespace hr::port::render {
#ifndef VFX_BIND_STUBS_NO_BUFFER
[[noreturn]] inline void vfx_bind_buffer_unexpected(const char* what) {
    std::fprintf(stderr, "unexpected bind hook %s\n", what);
    std::abort();
}
uint8_t* nvn_buffer_map(uint64_t) { vfx_bind_buffer_unexpected("nvn_buffer_map"); }
void nvn_buffer_flush_mapped_range(uint64_t, uint64_t, uint64_t) {
    vfx_bind_buffer_unexpected("nvn_buffer_flush_mapped_range");
}
#endif
}  // namespace hr::port::render

namespace hr::port::vfx {

[[noreturn]] inline void vfx_bind_unexpected(const char* what) {
    std::fprintf(stderr, "unexpected bind hook %s\n", what);
    std::abort();
}

struct VfxBindHooksUnexpected : VfxHooks {
    void nvn_bind_program(VfxCmd8, const void*, uint32_t) override { vfx_bind_unexpected("nvn_bind_program"); }
    void nvn_bind_uniform_buffer(VfxCmd8, uint32_t, int32_t, uint64_t, uint64_t) override { vfx_bind_unexpected("nvn_bind_uniform_buffer"); }
    void nvn_bind_storage_buffer(VfxCmd8, uint32_t, int32_t, uint64_t, uint64_t) override { vfx_bind_unexpected("nvn_bind_storage_buffer"); }
    void nvn_bind_blend_state(VfxCmd8, const void*) override { vfx_bind_unexpected("nvn_bind_blend_state"); }
    void nvn_bind_channel_mask_state(VfxCmd8, const void*) override { vfx_bind_unexpected("nvn_bind_channel_mask_state"); }
    void nvn_bind_color_state(VfxCmd8, const void*) override { vfx_bind_unexpected("nvn_bind_color_state"); }
    void nvn_set_blend_color(VfxCmd8, const float*) override { vfx_bind_unexpected("nvn_set_blend_color"); }
    void nvn_bind_depth_stencil_state(VfxCmd8, const void*) override { vfx_bind_unexpected("nvn_bind_depth_stencil_state"); }
    void nvn_set_stencil_value_mask(VfxCmd8, int32_t, uint32_t) override { vfx_bind_unexpected("nvn_set_stencil_value_mask"); }
    void nvn_set_stencil_mask(VfxCmd8, int32_t, uint32_t) override { vfx_bind_unexpected("nvn_set_stencil_mask"); }
    void nvn_set_stencil_ref(VfxCmd8, int32_t, uint32_t) override { vfx_bind_unexpected("nvn_set_stencil_ref"); }
    void nvn_set_depth_bounds(VfxCmd8, bool, float, float) override { vfx_bind_unexpected("nvn_set_depth_bounds"); }
    void nvn_bind_polygon_state(VfxCmd8, const void*) override { vfx_bind_unexpected("nvn_bind_polygon_state"); }
    void nvn_set_polygon_offset_clamp(VfxCmd8, float, float, float) override { vfx_bind_unexpected("nvn_set_polygon_offset_clamp"); }
    void nvn_bind_multisample_state(VfxCmd8, const void*) override { vfx_bind_unexpected("nvn_bind_multisample_state"); }
    void nvn_set_sample_mask(VfxCmd8, uint32_t) override { vfx_bind_unexpected("nvn_set_sample_mask"); }
    void nvn_set_depth_clamp(VfxCmd8, bool) override { vfx_bind_unexpected("nvn_set_depth_clamp"); }
    void nvn_set_rasterizer_discard(VfxCmd8, bool) override { vfx_bind_unexpected("nvn_set_rasterizer_discard"); }
    void nvn_set_conservative_raster_enable(VfxCmd8, bool) override { vfx_bind_unexpected("nvn_set_conservative_raster_enable"); }
    uint64_t nvn_get_texture_handle(VfxCmd8, uint32_t, uint32_t) override { vfx_bind_unexpected("nvn_get_texture_handle"); }
    void nvn_bind_texture(VfxCmd8, uint32_t, int32_t, uint64_t) override { vfx_bind_unexpected("nvn_bind_texture"); }
    void nvn_bind_vertex_attrib_state(VfxCmd8, int32_t, const void*) override { vfx_bind_unexpected("nvn_bind_vertex_attrib_state"); }
    void nvn_bind_vertex_stream_state(VfxCmd8, int32_t, const void*) override { vfx_bind_unexpected("nvn_bind_vertex_stream_state"); }
    void nvn_bind_vertex_buffer(VfxCmd8, int32_t, uint64_t, uint64_t) override { vfx_bind_unexpected("nvn_bind_vertex_buffer"); }
    void module_358(VfxModule*, VfxCmd8, VfxRenderer*, const VfxGfxShader*, VfxRenderInfo&) override { vfx_bind_unexpected("module_358"); }
    void callback_program_bind(VfxCallbackObject*, VfxCmd8, VfxRenderer*, const VfxGfxShader*, VfxRenderInfo&) override { vfx_bind_unexpected("callback_program_bind"); }
    void callback_program_bind_args(VfxCallbackObject*, VfxCmd8, VfxRenderer*, const VfxGfxShader*, VfxCallbackDrawArgs&) override { vfx_bind_unexpected("callback_program_bind_args"); }
    void texture_bind_callback(uint64_t, VfxCmd8, GfxStage, int32_t, uint64_t, uint64_t, VfxTextureBindArgs&) override { vfx_bind_unexpected("texture_bind_callback"); }
    void primitive_bind_vertex_buffer(VfxPrimitive*, VfxCmd8, uint32_t, VfxMeshInfo&) override { vfx_bind_unexpected("primitive_bind_vertex_buffer"); }
    void resource_bind(VfxRendererResource*, VfxCmd8, VfxRenderer*, VfxRenderInfo&) override { vfx_bind_unexpected("resource_bind"); }
    const VfxBlendStateObject* gsys_blend_state(uint64_t) override { vfx_bind_unexpected("gsys_blend_state"); }
};

}  // namespace hr::port::vfx
