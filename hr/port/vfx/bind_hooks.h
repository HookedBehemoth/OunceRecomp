// Verified by line on 2026-11-27 (0 deviations fixed): verifier A the NVN hooks of gfx_bind / gsys_blend / agl_bind /
//   vertex_bind (procs, call sites, argument order) and gsys_blend_state; verifier B the rest (module_358
//   0x81252ce4, callback_program_bind / _args 0x812ada40 / 0x812adab4, texture_bind_callback 0x81256c34 / 0x81256cc4,
//   nvn_get_texture_handle / bind_texture 0x81256c54 / 0x81256ce4, primitive_bind_vertex_buffer 0x8129050c,
//   resource_bind 0x805e5ad4, the c14 binds 0x8002d4b0)
// The engine calls the phase-2 vfx binds leave to the integration (VfxHooks derives from this): the NVN calls
// themselves (each through the game's proc slot, on the command buffer [cmd+0xd0], which the engine re-reads per
// call), the vfuncs of objects whose code is not ported (sub-modules' +0x358, foreign callback objects' +0x120 /
// +0x128, the system's two texture callbacks, a non-mesh primitive's +0x78, a resource other than the particle one),
// and one config input (the gsys object's blend states). Each method names its call site(s) and exact arguments; the
// ports call them in the engine's order. The buffer map / flush are hr::port::render's nvn_buffer_map /
// nvn_buffer_flush_mapped_range (render/cull_cpu_shapes.h), the same NVN procs.
#pragma once

#include <cstdint>

#include "port/vfx/bind_types.h"
#include "port/vfx/types.h"

namespace hr::port::vfx {

struct VfxBindHooks {
    virtual ~VfxBindHooks() = default;

    // ---- NVN (state objects by their address in the handed-over copy; stage = the NVN shader stage) ----

    /// nvnCommandBufferBindProgram([[g_84cad9c8]]; gfx_bind_program 0x812bda2c): program null when the shader is
    virtual void nvn_bind_program(VfxCmd8 cmd, const void* program, uint32_t stage_bits) = 0;
    /// nvnCommandBufferBindUniformBuffer([[g_84cadb38]]; vfx_emitter_ubo_write 0x8002d4b0)
    virtual void nvn_bind_uniform_buffer(VfxCmd8 cmd, uint32_t stage, int32_t slot, uint64_t address,
                                         uint64_t size) = 0;
    /// nvnCommandBufferBindStorageBuffer([[g_84cadb40]]; gfx_bind_storage 0x812be0f0)
    virtual void nvn_bind_storage_buffer(VfxCmd8 cmd, uint32_t stage, int32_t slot, uint64_t address,
                                         uint64_t size) = 0;
    /// gfx_bind_blend_state 0x800381e0: BindBlendState [[g_84cad970]] per target (0x8003822c), BindChannelMaskState
    /// [[g_84cad1c0]] (0x80038250), BindColorState [[g_84cad978]] (0x80038268), SetBlendColor [[g_84cad980]]
    /// (0x80038294)
    virtual void nvn_bind_blend_state(VfxCmd8 cmd, const void* blend_state) = 0;
    virtual void nvn_bind_channel_mask_state(VfxCmd8 cmd, const void* channel_mask_state) = 0;
    virtual void nvn_bind_color_state(VfxCmd8 cmd, const void* color_state) = 0;
    virtual void nvn_set_blend_color(VfxCmd8 cmd, const float* rgba) = 0;
    /// gfx_bind_depth_state 0x80105ec0: BindDepthStencilState [[g_84cad988]] (0x80105eec), SetStencilValueMask
    /// [[g_84cad990]] (face 3, 0x80105f08), SetStencilMask [[g_84cad998]] (face 3, 0x80105f24), SetStencilRef
    /// [[g_84cad9a0]] (face 2 then 1, 0x80105f40 / 0x80105f54), SetDepthBounds [[g_84cad9a8]] (false, 0, 1; 0x80105f8c)
    virtual void nvn_bind_depth_stencil_state(VfxCmd8 cmd, const void* depth_stencil_state) = 0;
    virtual void nvn_set_stencil_value_mask(VfxCmd8 cmd, int32_t face, uint32_t mask) = 0;
    virtual void nvn_set_stencil_mask(VfxCmd8 cmd, int32_t face, uint32_t mask) = 0;
    virtual void nvn_set_stencil_ref(VfxCmd8 cmd, int32_t face, uint32_t ref) = 0;
    virtual void nvn_set_depth_bounds(VfxCmd8 cmd, bool enable, float near_bound, float far_bound) = 0;
    /// gfx_bind_polygon_state 0x812bd8e0: BindPolygonState [[g_84cad1e8]] (0x812bd90c), SetPolygonOffsetClamp
    /// [[g_84cad1f0]] (0x812bd928), BindMultisampleState [[g_84cad950]] (0x812bd940), SetSampleMask [[g_84cad958]]
    /// (0x812bd960), SetDepthClamp [0x84d67ed8] (0x812bd980), SetRasterizerDiscard [0x84d67ed0] (0x812bd99c),
    /// SetConservativeRasterEnable [0x84d67ee0] (0x812bd9c8)
    virtual void nvn_bind_polygon_state(VfxCmd8 cmd, const void* polygon_state) = 0;
    virtual void nvn_set_polygon_offset_clamp(VfxCmd8 cmd, float factor, float units, float clamp) = 0;
    virtual void nvn_bind_multisample_state(VfxCmd8 cmd, const void* multisample_state) = 0;
    virtual void nvn_set_sample_mask(VfxCmd8 cmd, uint32_t mask) = 0;
    virtual void nvn_set_depth_clamp(VfxCmd8 cmd, bool on) = 0;
    virtual void nvn_set_rasterizer_discard(VfxCmd8 cmd, bool on) = 0;
    virtual void nvn_set_conservative_raster_enable(VfxCmd8 cmd, bool on) = 0;
    /// nvnDeviceGetTextureHandle([0x84d66f50]; draw_texture_handle 0x80104e1c) on the device [[cmd+8]]
    virtual uint64_t nvn_get_texture_handle(VfxCmd8 cmd, uint32_t texture_id, uint32_t sampler_id) = 0;
    /// nvnCommandBufferBindTexture([[g_84cadb50]]; draw_texture_handle 0x80104e5c)
    virtual void nvn_bind_texture(VfxCmd8 cmd, uint32_t stage, int32_t slot, uint64_t handle) = 0;
    /// gfx_bind_vertex_state 0x802a0390: BindVertexAttribState [[g_84cad9b0]] (0x802a03c0), then
    /// BindVertexStreamState [[g_84cad9b8]] (0x802a03e8)
    virtual void nvn_bind_vertex_attrib_state(VfxCmd8 cmd, int32_t count, const void* attribs) = 0;
    virtual void nvn_bind_vertex_stream_state(VfxCmd8 cmd, int32_t count, const void* streams) = 0;
    /// nvnCommandBufferBindVertexBuffer([[g_84cad9d8]]; gfx_bind_vertex_buffer 0x802a0384)
    virtual void nvn_bind_vertex_buffer(VfxCmd8 cmd, int32_t index, uint64_t address, uint64_t size) = 0;

    // ---- objects whose code is not ported ----

    /// A sub-module's +0x358 (m, cmd, r, shader, ri) from the renderer's +0x518 fan-out (0x81252ce4)
    virtual void module_358(VfxModule* m, VfxCmd8 cmd, VfxRenderer* r, const VfxGfxShader* shader,
                            VfxRenderInfo& ri) = 0;
    /// A foreign callback object's +0x120 (obj, cmd, r, shader, ri) on the list sys+0xcd0 (0x812ada40); the gsys
    /// object's is a bare ret (0x82bf15b0)
    virtual void callback_program_bind(VfxCallbackObject* obj, VfxCmd8 cmd, VfxRenderer* r,
                                       const VfxGfxShader* shader, VfxRenderInfo& ri) = 0;
    /// The same object's +0x128 (obj, cmd, r, shader, &args) right after (0x812adab4); gsys: ret (0x82bf1770)
    virtual void callback_program_bind_args(VfxCallbackObject* obj, VfxCmd8 cmd, VfxRenderer* r,
                                            const VfxGfxShader* shader, VfxCallbackDrawArgs& args) = 0;
    /// The system's texture callbacks blr [sys+0x950] (0x81256c34 / 0x81256c54: texture ri+0x00) and [sys+0x958]
    /// (0x81256cc4 / 0x81256ce4: texture ri+0x08), both with the sampler ri+0x18: fn(cmd, g3d stage, slot, texture,
    /// sampler, &args)
    virtual void texture_bind_callback(uint64_t function, VfxCmd8 cmd, GfxStage stage, int32_t slot,
                                       uint64_t texture, uint64_t sampler, VfxTextureBindArgs& args) = 0;
    /// prim->vf78(prim, cmd, buffer, &mi) for a primitive that is not the static mesh (0x8129050c)
    virtual void primitive_bind_vertex_buffer(VfxPrimitive* prim, VfxCmd8 cmd, uint32_t buffer,
                                              VfxMeshInfo& mi) = 0;
    /// res->vf358(res, cmd, r, ri) for a resource that is not the particle one (vfx_renderer_draw_setup 0x805e5ad4)
    virtual void resource_bind(VfxRendererResource* res, VfxCmd8 cmd, VfxRenderer* r, VfxRenderInfo& ri) = 0;

    // ---- config ----

    /// [g_84e41668] + offset (0xef18, 0xef40, 0xef68): the gsys object's blend state objects
    /// (vfx_gsys_blend_override 0x800381b4)
    virtual const VfxBlendStateObject* gsys_blend_state(uint64_t offset) = 0;
};

}  // namespace hr::port::vfx
