// Verified against 0x8002ceb0..0x8002d4b0 by line on 2026-11-27: 0 deviations fixed; differential test tests/vfx_renderer_bind
// Sections (see emitter_buffers.h for the unit):
//   f_8002ceb0 0x8002ceb0..0x8002cf80, f_8002cf90 0x8002cf90..0x8002cfe4
//   f_8002cff0, f_8002d000, f_8002d400..f_8002d430 (inline in the header)
//   vfx_emitter_c14_write 0x8002d010..0x8002d3fc
//   vfx_emitter_ubo_write 0x8002d440..0x8002d4b0
#include "port/vfx/emitter_buffers.h"

#include "port/draw/nvn_types.h"
#include "port/vfx/gfx_bind.h"

namespace hr::port::vfx {
namespace {

constexpr int32_t kStorage = (int32_t)BufferKind::kStorage;
constexpr int32_t kUniform = (int32_t)BufferKind::kUniform;

/// One ring buffer's pair (0x8002d1ac..0x8002d1f0 / 0x8002d338..0x8002d37c and the two after): kind 4 storage
/// (f_812bcd60), 3 uniform (f_812bcd10), the slots by ldrsb / tbnz
void ring_pair(VfxCmd8 cmd, const VfxRingBuffer* buf, const VfxBufferSlots& s, int32_t copy, VfxBindHooks& hooks) {
    if (s.kind == kStorage) {
        if (s.slot[0] >= 0) vfx_ring_buffer_bind_storage(buf, cmd, s.slot[0], GfxStage::kVertex, copy, hooks);
        if (s.slot[1] >= 0) vfx_ring_buffer_bind_storage(buf, cmd, s.slot[1], GfxStage::kFragment, copy, hooks);
    } else if (s.kind == kUniform) {
        if (s.slot[0] >= 0) vfx_ring_buffer_bind_uniform(buf, cmd, s.slot[0], GfxStage::kVertex, copy, hooks);
        if (s.slot[1] >= 0) vfx_ring_buffer_bind_uniform(buf, cmd, s.slot[1], GfxStage::kFragment, copy, hooks);
    }
}

/// The +0x4f0 block's range (0x8002d104..0x8002d130): {base + (copy > 0 ? [+0x30] * (uint32)copy : 0), [+0x28]}
VfxBufferRange block_4f0_range(const VfxEmitterBlock4f0* b, int32_t copy) {
    const uint64_t offset = copy > 0 ? b->stride * (uint64_t)(uint32_t)copy : 0;
    return VfxBufferRange{offset + b->base, b->extra};
}

}  // namespace

void vfx_emitter_ubo_write(VfxCmd8 cmd, int32_t slot, GfxStage stage, const VfxBufferRange& range, uint64_t size,
                           VfxBindHooks& hooks) {
    const uint32_t nvn_stage = draw::nvn_shader_stage_from_g3d((uint32_t)stage);   // f_812c3480 (uxtw)
    hooks.nvn_bind_uniform_buffer(cmd, nvn_stage, slot, range.address, size);    // br [[g_84cadb38]]
}

// f_8002cf90: mul x11 = [buf+8] * (uint32)copy, csel gt on cmp w4, #0; size [buf+0x30]
void vfx_emitter_buffer_bind_storage(const VfxEmitterBuffer* buf, VfxCmd8 cmd, int32_t slot, GfxStage stage,
                                     int32_t copy, VfxBindHooks& hooks) {
    const uint64_t offset = copy > 0 ? buf->stride * (uint64_t)(uint32_t)copy : 0;
    const VfxBufferRange range{offset + buf->base, buf->extra};
    gfx_bind_storage(cmd, slot, stage, range, buf->size, hooks);
}

void vfx_emitter_buffer_bind_slots(VfxCmd8 cmd, const VfxEmitterBuffer* buf, const VfxBufferSlots& slots,
                                   int32_t kind, int32_t copy, VfxBindHooks& hooks) {
    if (kind == kStorage) {                                                // cmp w3, #4
        if (slots.slot[0] >= 0) vfx_emitter_buffer_bind_storage(buf, cmd, slots.slot[0], GfxStage::kVertex, copy, hooks);
        if (slots.slot[1] >= 0)
            vfx_emitter_buffer_bind_storage(buf, cmd, slots.slot[1], GfxStage::kFragment, copy, hooks);
    } else if (kind == kUniform) {
        if (slots.slot[0] >= 0) vfx_emitter_buffer_bind_uniform(buf, cmd, slots.slot[0], GfxStage::kVertex, copy, hooks);
        if (slots.slot[1] >= 0)
            vfx_emitter_buffer_bind_uniform(buf, cmd, slots.slot[1], GfxStage::kFragment, copy, hooks);
    }
}

void vfx_emitter_c14_write(VfxCmd8 cmd, const VfxRenderInfo& ri, const VfxBufferSlots& eset_owner,
                           const VfxBufferSlots& eset, const VfxBufferSlots& emitter_owner,
                           const VfxBufferSlots& emitter, const VfxBufferSlots& emitter_4f0, int32_t copy,
                           VfxBindHooks& hooks) {
    // [eset+0x378] + 0xe8 (0x8002d034..0x8002d1f0 / 0x8002d338..0x8002d37c)
    ring_pair(cmd, vfx_eset_owner_block(vfx_eset_owner(ri.eset)), eset_owner, copy, hooks);
    // eset + 0x1d8 (0x8002d06c..)
    ring_pair(cmd, vfx_eset_block(ri.eset), eset, copy, hooks);
    // [em+0x88] + 0xc8 (0x8002d088..)
    ring_pair(cmd, vfx_emitter_owner_block(vfx_emitter_owner(ri.emitter)), emitter_owner, copy, hooks);
    // em + 0x1b8 (0x8002d0a8..): kind 4 f_8002cf90, kind 3 f_812bcec0
    vfx_emitter_buffer_bind_slots(cmd, vfx_emitter_block(ri.emitter), emitter, emitter.kind, copy, hooks);
    // em + 0x4f0 (0x8002d0e4..): kind 3 uniform first in the code, 0x1d0 bytes, the range re-read per slot
    const VfxEmitterBlock4f0* b = vfx_emitter_block_4f0(ri.emitter);
    if (emitter_4f0.kind == kUniform) {
        if (emitter_4f0.slot[0] >= 0)
            vfx_emitter_ubo_write(cmd, emitter_4f0.slot[0], GfxStage::kVertex, block_4f0_range(b, copy), 0x1d0, hooks);
        if (emitter_4f0.slot[1] >= 0)
            vfx_emitter_ubo_write(cmd, emitter_4f0.slot[1], GfxStage::kFragment, block_4f0_range(b, copy), 0x1d0,
                                  hooks);
    } else if (emitter_4f0.kind == kStorage) {
        if (emitter_4f0.slot[0] >= 0)
            gfx_bind_storage(cmd, emitter_4f0.slot[0], GfxStage::kVertex, block_4f0_range(b, copy), 0x1d0, hooks);
        if (emitter_4f0.slot[1] >= 0)
            gfx_bind_storage(cmd, emitter_4f0.slot[1], GfxStage::kFragment, block_4f0_range(b, copy), 0x1d0, hooks);
    }
}

}  // namespace hr::port::vfx
