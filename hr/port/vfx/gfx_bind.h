// Verified against 0x812bcce0..0x812bcd5c, 0x812bcd60..0x812bcda8, 0x812bcec0..0x812bcf14, 0x812bcfc0, 0x812bcfd0,
//   0x812bd8e0..0x812bd9c8, 0x812bd9d0..0x812bda2c, 0x812be080..0x812be0f0, gfx_buffer_flush_cached
//   0x800a9510..0x800a952c by line on 2026-11-27: 0 deviations fixed (differential test hr/port/tests/vfx_bind/: the
//   image's code under unicorn, the NVN calls logged bitwise)
// The graphics backend's bind helpers the vfx binds call: span 0x812bcce0..0x812be0f0 (the ring buffer helpers
// f_812bcce0..f_812bcfd0, gfx_bind_polygon_state 0x812bd8e0, gfx_bind_program 0x812bd9d0, gfx_bind_storage
// 0x812be080; gfx_draw_arrays_instanced 0x812bd870 between them stays a hook). Likely original unit: nn::gfx's NVN
// command buffer wrappers and the engine's dynamic buffer (I).
//
// What they do (C): each wrapper turns one engine object into its NVN calls on [cmd+0xd0]: a program with its stage
// bits, a polygon / multisample state object with its offset clamp, sample mask and the three raster switches, a
// storage buffer range at a g3d stage. The ring buffer helpers bind copy k of a buffer (base + stride * k, the
// buffer's size) as uniform or storage. The buffer release f_80021a00 is a bare ret.
#pragma once

#include <cstdint>

#include "port/vfx/bind_hooks.h"
#include "port/vfx/bind_types.h"

namespace hr::port::vfx {

/// f_812bcd00 (and its thunk f_812bcfd0): gfx_buffer_flush_cached(&buf->buffer, 0, buf->flush_size); f_812bcce0 /
/// f_812bcfc0 (the release, f_80021a00) is a bare ret and has no port
void vfx_ring_buffer_flush(const VfxRingBuffer* buf);

/// f_812bcd10 (buf, cmd, slot, stage, copy): the uniform bind of copy `copy` (sxtw, madd), buf->size bytes
void vfx_ring_buffer_bind_uniform(const VfxRingBuffer* buf, VfxCmd8 cmd, int32_t slot, GfxStage stage, int32_t copy,
                                  VfxBindHooks& hooks);
/// f_812bcd60: the same as a storage bind
void vfx_ring_buffer_bind_storage(const VfxRingBuffer* buf, VfxCmd8 cmd, int32_t slot, GfxStage stage, int32_t copy,
                                  VfxBindHooks& hooks);
/// f_812bcec0 (buf, cmd, slot, stage, copy): the uniform bind of an emitter buffer's copy (copy > 0 signed, else 0;
/// the stride times the zero-extended copy), buf->size bytes
void vfx_emitter_buffer_bind_uniform(const VfxEmitterBuffer* buf, VfxCmd8 cmd, int32_t slot, GfxStage stage,
                                     int32_t copy, VfxBindHooks& hooks);

/// gfx_bind_polygon_state 0x812bd8e0 (cmd, state)
void gfx_bind_polygon_state(VfxCmd8 cmd, const VfxRasterStateObject* s, VfxBindHooks& hooks);
/// gfx_bind_program 0x812bd9d0 (cmd, shader, g3d stage bits)
void gfx_bind_program(VfxCmd8 cmd, const VfxGfxShader* shader, uint32_t g3d_stage_bits, VfxBindHooks& hooks);
/// gfx_bind_storage 0x812be080 (cmd, slot, g3d stage, &range, size)
void gfx_bind_storage(VfxCmd8 cmd, int32_t slot, GfxStage stage, const VfxBufferRange& range, uint64_t size,
                      VfxBindHooks& hooks);

}  // namespace hr::port::vfx
