// Verified against 0x8002ceb0..0x8002d4b0 by line on 2026-11-27: 0 deviations fixed; differential test tests/vfx_renderer_bind
// The emitter's uniform / storage buffer binds (c14 and the particle buffers): span 0x8002ceb0..0x8002d4b0
// (f_8002ceb0, f_8002cf90, the getters f_8002cff0 / f_8002d000 / f_8002d400..f_8002d430, vfx_emitter_c14_write
// 0x8002d010, vfx_emitter_ubo_write 0x8002d440). Likely original unit: the game's Vfx3 emitter buffer glue, next to
// the gsys callbacks 0x8002e240.. (I).
//
// What they do (C): a variation record names, per buffer, a slot pair (vertex, fragment; negative: none) and a kind
// (3 uniform, 4 storage, other: nothing). vfx_emitter_c14_write binds five buffers of the emitter set's owner, the
// emitter set, the emitter's owner and the emitter itself, each at copy w7 (the render info's +0xa0); the c13 / c14
// uniform binds all end in vfx_emitter_ubo_write.
#pragma once

#include <cstdint>

#include "port/vfx/bind_hooks.h"
#include "port/vfx/bind_types.h"

namespace hr::port::vfx {

// ---- the getters (inline: each is one load or add) ----

/// f_8002d400 (eset): [eset+0x378], the emitter set's owner
inline const VfxEsetOwner* vfx_eset_owner(const VfxEmitterSet* eset) { return eset->owner; }
/// The owner's ring buffer at +0xe8 (vfx_emitter_c14_write 0x8002d1c8: add x0, x8, #0xe8)
inline const VfxRingBuffer* vfx_eset_owner_block(const VfxEsetOwner* o) {
    return reinterpret_cast<const VfxRingBuffer*>(reinterpret_cast<const uint8_t*>(o) + 0xe8);
}
/// f_8002d410 (eset): eset + 0x1d8
inline const VfxRingBuffer* vfx_eset_block(const VfxEmitterSet* eset) {
    return reinterpret_cast<const VfxRingBuffer*>(reinterpret_cast<const uint8_t*>(eset) + 0x1d8);
}
/// f_8002d000 (em): [em+0x88], the emitter's owner
inline const VfxEmitterOwner* vfx_emitter_owner(const VfxEmitter* em) { return em->owner; }
/// f_8002d420 (owner): owner + 0xc8
inline const VfxRingBuffer* vfx_emitter_owner_block(const VfxEmitterOwner* o) {
    return reinterpret_cast<const VfxRingBuffer*>(reinterpret_cast<const uint8_t*>(o) + 0xc8);
}
/// f_8002cff0 (em): em + 0x1b8
inline const VfxEmitterBuffer* vfx_emitter_block(const VfxEmitter* em) {
    return reinterpret_cast<const VfxEmitterBuffer*>(reinterpret_cast<const uint8_t*>(em) + 0x1b8);
}
/// f_8002d430 (em): em + 0x4f0
inline const VfxEmitterBlock4f0* vfx_emitter_block_4f0(const VfxEmitter* em) {
    return reinterpret_cast<const VfxEmitterBlock4f0*>(reinterpret_cast<const uint8_t*>(em) + 0x4f0);
}

// ---- the binds ----

/// vfx_emitter_ubo_write 0x8002d440 (cmd, slot, g3d stage, &range, size): nvnCommandBufferBindUniformBuffer on
/// [cmd+0xd0] at the NVN stage of `stage` (f_812c3480), the range's address (f_812c3500: the identity), `size` bytes.
/// Every vfx uniform bind (c13, c14, the particle buffers) ends here; nothing is cached.
void vfx_emitter_ubo_write(VfxCmd8 cmd, int32_t slot, GfxStage stage, const VfxBufferRange& range, uint64_t size,
                           VfxBindHooks& hooks);

/// f_8002cf90 (buf, cmd, slot, stage, copy): the storage bind of an emitter buffer's copy (copy > 0 signed, else
/// copy 0; the stride times the zero-extended copy), buf->size bytes. The storage twin of f_812bcec0.
void vfx_emitter_buffer_bind_storage(const VfxEmitterBuffer* buf, VfxCmd8 cmd, int32_t slot, GfxStage stage,
                                     int32_t copy, VfxBindHooks& hooks);

/// f_8002ceb0 (cmd, buf, slots, kind, copy): kind 4 binds each non-negative slot (vertex then fragment) as storage
/// (f_8002cf90), kind 3 as uniform (f_812bcec0), any other kind nothing. vfx_particle_renderer_draw uses it for the
/// emitter's +0x288 buffer.
void vfx_emitter_buffer_bind_slots(VfxCmd8 cmd, const VfxEmitterBuffer* buf, const VfxBufferSlots& slots,
                                   int32_t kind, int32_t copy, VfxBindHooks& hooks);

/// vfx_emitter_c14_write 0x8002d010 (cmd, ri, eset owner slots, eset slots, emitter owner slots, emitter slots,
/// emitter +0x4f0 slots, copy): the five buffer binds in this order, each by its kind (4 storage, 3 uniform): the
/// ring buffers [eset+0x378]+0xe8, eset+0x1d8 and [em+0x88]+0xc8 at copy `copy` (sxtw), the emitter buffer em+0x1b8
/// and the block em+0x4f0 (0x1d0 bytes) at copy `copy` when it is > 0, else 0. The vertex slot goes first each time.
void vfx_emitter_c14_write(VfxCmd8 cmd, const VfxRenderInfo& ri, const VfxBufferSlots& eset_owner,
                           const VfxBufferSlots& eset, const VfxBufferSlots& emitter_owner,
                           const VfxBufferSlots& emitter, const VfxBufferSlots& emitter_4f0, int32_t copy,
                           VfxBindHooks& hooks);

}  // namespace hr::port::vfx
