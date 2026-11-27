// Verified against 0x812bcce0..0x812bcd5c, 0x812bcd60..0x812bcda8, 0x812bcec0..0x812bcf14, 0x812bcfc0, 0x812bcfd0,
//   0x812bd8e0..0x812bd9c8, 0x812bd9d0..0x812bda2c, 0x812be080..0x812be0f0, gfx_buffer_flush_cached
//   0x800a9510..0x800a952c by line on 2026-11-27: 0 deviations fixed (differential test hr/port/tests/vfx_bind/: the
//   image's code under unicorn, the NVN calls logged bitwise)
// Sections (see gfx_bind.h for the unit):
//   f_812bcce0 / f_812bcfc0 (bare ret: no port), f_812bcd00 / f_812bcfd0 0x812bcd00..0x812bcd0c
//   f_812bcd10 0x812bcd10..0x812bcd58, f_812bcd60 0x812bcd60..0x812bcda8, f_812bcec0 0x812bcec0..0x812bcf14
//   gfx_bind_polygon_state 0x812bd8e0..0x812bd9c8, gfx_bind_program 0x812bd9d0..0x812bda2c,
//   gfx_bind_storage 0x812be080..0x812be0f0
#include "port/vfx/gfx_bind.h"

#include "port/draw/nvn_types.h"
#include "port/render/cull_cpu_shapes.h"
#include "port/vfx/emitter_buffers.h"

namespace hr::port::vfx {

void vfx_ring_buffer_flush(const VfxRingBuffer* buf) {
    // gfx_buffer_flush_cached 0x800a9510 (&buf->buffer, 0, size): only for a CPU-cached buffer
    if (buf->buffer.flags & 2) render::nvn_buffer_flush_mapped_range(buf->buffer.nvn_buffer, 0, buf->flush_size);
}

// f_812bcd10 / f_812bcd60: {base + stride * sxtw(copy) (madd), extra}, [buf+0x68] bytes
void vfx_ring_buffer_bind_uniform(const VfxRingBuffer* buf, VfxCmd8 cmd, int32_t slot, GfxStage stage, int32_t copy,
                                  VfxBindHooks& hooks) {
    const VfxBufferRange range{buf->base + buf->stride * (uint64_t)(int64_t)copy, buf->extra};
    vfx_emitter_ubo_write(cmd, slot, stage, range, buf->size, hooks);
}

void vfx_ring_buffer_bind_storage(const VfxRingBuffer* buf, VfxCmd8 cmd, int32_t slot, GfxStage stage, int32_t copy,
                                  VfxBindHooks& hooks) {
    const VfxBufferRange range{buf->base + buf->stride * (uint64_t)(int64_t)copy, buf->extra};
    gfx_bind_storage(cmd, slot, stage, range, buf->size, hooks);
}

// f_812bcec0: mul x11 = stride * (uint32)copy, csel gt on cmp w4, #0
void vfx_emitter_buffer_bind_uniform(const VfxEmitterBuffer* buf, VfxCmd8 cmd, int32_t slot, GfxStage stage,
                                     int32_t copy, VfxBindHooks& hooks) {
    const uint64_t offset = copy > 0 ? buf->stride * (uint64_t)(uint32_t)copy : 0;
    const VfxBufferRange range{offset + buf->base, buf->extra};
    vfx_emitter_ubo_write(cmd, slot, stage, range, buf->size, hooks);
}

// gfx_bind_polygon_state: the polygon state, the offset clamp (s0 factor +0x28, s1 units +0x20, s2 clamp +0x24), the
// multisample state, the sample mask when flag bit 0, then depth clamp = !bit 1, rasterizer discard = !bit 2 (bic),
// conservative raster = bit 3 (ubfx); the flag byte is re-read before each
void gfx_bind_polygon_state(VfxCmd8 cmd, const VfxRasterStateObject* s, VfxBindHooks& hooks) {
    hooks.nvn_bind_polygon_state(cmd, s->polygon_state);
    hooks.nvn_set_polygon_offset_clamp(cmd, s->offset_factor, s->offset_units, s->offset_clamp);
    hooks.nvn_bind_multisample_state(cmd, s->multisample_state);
    if (s->flags & kRasterSampleMask) hooks.nvn_set_sample_mask(cmd, s->sample_mask);
    hooks.nvn_set_depth_clamp(cmd, (1u & ~((uint32_t)s->flags >> 1)) != 0);
    hooks.nvn_set_rasterizer_discard(cmd, (1u & ~((uint32_t)s->flags >> 2)) != 0);
    hooks.nvn_set_conservative_raster_enable(cmd, (((uint32_t)s->flags >> 3) & 1) != 0);
}

// gfx_bind_program: a null shader binds a null program with the converted caller bits; a shader binds its +0x08
// program with its own +0x04 bits unless its flag bit 0 asks for the converted caller bits
void gfx_bind_program(VfxCmd8 cmd, const VfxGfxShader* shader, uint32_t g3d_stage_bits, VfxBindHooks& hooks) {
    const void* program = nullptr;
    uint32_t bits;
    if (shader) {
        program = shader->program;
        bits = (shader->flags & 1) ? draw::nvn_stage_bits_from_g3d(g3d_stage_bits) : shader->stage_bits;
    } else {
        bits = draw::nvn_stage_bits_from_g3d(g3d_stage_bits);
    }
    hooks.nvn_bind_program(cmd, program, bits);
}

// gfx_bind_storage: the NVN stage of the g3d stage (uxtw), the range's address through f_812c3500 (the identity)
void gfx_bind_storage(VfxCmd8 cmd, int32_t slot, GfxStage stage, const VfxBufferRange& range, uint64_t size,
                      VfxBindHooks& hooks) {
    const uint32_t nvn_stage = draw::nvn_shader_stage_from_g3d((uint32_t)stage);
    hooks.nvn_bind_storage_buffer(cmd, nvn_stage, slot, range.address, size);
}

}  // namespace hr::port::vfx
