// Verified against 0x81256a40..0x81257044 by line on 2026-11-27: 0 deviations fixed; differential test tests/vfx_renderer_bind
// Sections (see renderer_bind.h for the unit):
//   vfx_view_block_bind (f_81256a40) 0x81256a40..0x81256b38
//   vfx_system_textures_bind (f_81256bc0) 0x81256bc0..0x81256ea4 (f_812ae1b0 / f_812ae1c0: [sys+0x950] / [+0x958])
//   vfx_resource_textures_bind (f_81256f60) 0x81256f60..0x81257044
#include "port/vfx/renderer_bind.h"

#include <cstring>

#include "port/vfx/agl_bind.h"
#include "port/vfx/emitter_buffers.h"
#include "port/vfx/view_block_upload.h"

namespace hr::port::vfx {
namespace {

constexpr uint64_t kNone = ~0ull;                                          // cmn x, #1

/// The texture A / B bind without a system callback (0x81256cec..0x81256d60 / 0x81256da8..0x81256e1c): the ids are
/// re-read after each bind as the code does, the fragment slot is the byte re-read with ldrb (bit 7 tested), and the
/// cache takes the last-read texture id and the two slots read first
void cached_texture_pair(VfxCmd8 cmd, uint64_t* texture, uint64_t* sampler, const int8_t slots[2], int8_t s0, int8_t s1,
                         uint64_t& cache_id, uint32_t& cache_s0, uint32_t& cache_s1, VfxBindHooks& hooks) {
    uint64_t t = *texture;
    uint64_t s = *sampler;                                                 // ldur x9, [x19, #0x18]
    uint8_t s1_byte = (uint8_t)s1;                                         // and w1, w25, #0xff
    if (s0 >= 0 && t != kNone && s != kNone) {
        draw_texture_handle(cmd, s0, GfxStage::kVertex, texture, sampler, hooks);
        t = *texture;
        s = *sampler;
        s1_byte = load<uint8_t>(slots, 1);                                 // ldrb w1, [x24, #1]
    }
    if (!(s1_byte & 0x80) && t != kNone && s != kNone) {                   // tbnz w1, #7
        draw_texture_handle(cmd, s1_byte, GfxStage::kFragment, texture, sampler, hooks);
        t = *texture;
    }
    cache_id = t;
    cache_s0 = (uint32_t)(int32_t)s0;                                      // stp w23, w25 (sign-extended)
    cache_s1 = (uint32_t)(int32_t)s1;
}

/// The texture A / B bind through a system callback (0x81256c14..0x81256c54 / 0x81256ca4..0x81256ce4): the slots
/// read with ldrsb, the ids passed by value from the render info (re-read per call)
void callback_texture_pair(uint64_t fn, VfxCmd8 cmd, const uint64_t* texture, const uint64_t* sampler, int8_t s0,
                           const int8_t slots[2], VfxTextureBindArgs& args, VfxBindHooks& hooks) {
    if (s0 >= 0) hooks.texture_bind_callback(fn, cmd, GfxStage::kVertex, s0, *texture, *sampler, args);
    const int8_t s1 = slots[1];
    if (s1 >= 0) hooks.texture_bind_callback(fn, cmd, GfxStage::kFragment, s1, *texture, *sampler, args);
}

}  // namespace

bool vfx_view_block_bind(VfxCmd8 cmd, VfxRenderInfo& ri, const int8_t slots[2], uint64_t alignment,
                         VfxBindHooks& hooks) {
    VfxBindCache& c = ri.cache;
    if (c.w8 == (uint32_t)(int32_t)slots[0] && c.wc == (uint32_t)(int32_t)slots[1] &&
        load<uint64_t>(ri.view, 0x200) == c.q0)                            // cmp w, ccmp x
        return true;
    // f_8124dcc0 copies 0x210 bytes from the view param, 8 past its 0x208 (the dispatch's stack at sp+0x228, never
    // written): the hand-over has 0x208 bytes, the last 8 are zero here (deviation, U)
    uint8_t src[kViewBlockUploadSize] = {};
    std::memcpy(src, ri.view, sizeof(VfxViewParam));
    VfxBufferRange range{0, 0};                                            // stp xzr, xzr, [sp]
    const bool fitted = vfx_view_block_upload(range, reinterpret_cast<const VfxRingBuffer*>(ri.core_block_718),
                                              ri.core_entry_748, src, (int32_t)ri.slot_708, alignment);
    if (!fitted) return false;                                             // tbz w0, #0
    if (slots[0] != -1) vfx_emitter_ubo_write(cmd, slots[0], GfxStage::kVertex, range, kViewBlockUploadSize, hooks);
    if (slots[1] != -1) vfx_emitter_ubo_write(cmd, slots[1], GfxStage::kFragment, range, kViewBlockUploadSize, hooks);
    c.q0 = load<uint64_t>(ri.view, 0x200);                                 // [ri+0x30] re-read
    c.w8 = (uint32_t)(int32_t)slots[0];
    c.wc = (uint32_t)(int32_t)slots[1];
    return true;
}

void vfx_system_textures_bind(VfxCmd8 cmd, VfxRenderInfo& ri, const int8_t a_slots[2], const int8_t b_slots[2],
                              const int8_t c_slots[2], VfxBindHooks& hooks) {
    VfxTextureBindArgs args{ri.system, ri.camera, ri.core};                // sp+8 / +0x10 / +0x18
    VfxBindCache& c = ri.cache;
    uint64_t* const sampler_ab = &ri.head[3];

    // texture A: id head[0]
    const int8_t a0 = a_slots[0];
    if (const uint64_t fn = ri.system->texture_bind_a) {                   // f_812ae1b0
        callback_texture_pair(fn, cmd, &ri.head[0], sampler_ab, a0, a_slots, args, hooks);
    } else {
        const int8_t a1 = a_slots[1];
        if (!(c.w18 == (uint32_t)(int32_t)a0 && c.w1c == (uint32_t)(int32_t)a1 && ri.head[0] == c.q10))
            cached_texture_pair(cmd, &ri.head[0], sampler_ab, a_slots, a0, a1, c.q10, c.w18, c.w1c, hooks);
    }

    // texture B: id head[1] (f_812ae1c0 with [ri+0x38] re-read; the slot read after the call)
    const uint64_t fn_b = ri.system->texture_bind_b;
    const int8_t b0 = b_slots[0];
    if (fn_b) {
        callback_texture_pair(fn_b, cmd, &ri.head[1], sampler_ab, b0, b_slots, args, hooks);
    } else {
        const int8_t b1 = b_slots[1];
        if (!(c.w28 == (uint32_t)(int32_t)b0 && c.w2c == (uint32_t)(int32_t)b1 && ri.head[1] == c.q20))
            cached_texture_pair(cmd, &ri.head[1], sampler_ab, b_slots, b0, b1, c.q20, c.w28, c.w2c, hooks);
    }

    // texture C: id head[2], sampler head[4], no cache, both slots by ldrsb
    uint64_t t = ri.head[2];
    uint64_t s = ri.head[4];
    if (c_slots[0] >= 0 && t != kNone && s != kNone) {
        draw_texture_handle(cmd, c_slots[0], GfxStage::kVertex, &ri.head[2], &ri.head[4], hooks);
        t = ri.head[2];
        s = ri.head[4];
    }
    if (c_slots[1] >= 0 && t != kNone && s != kNone)
        draw_texture_handle(cmd, c_slots[1], GfxStage::kFragment, &ri.head[2], &ri.head[4], hooks);
}

void vfx_resource_textures_bind(VfxCmd8 cmd, const VfxTextureListEntry* entries, int32_t count,
                                const int8_t* const* slot_table, VfxBindHooks& hooks) {
    if (count == 0) return;                                                // cbz w8 (the ldrsw count)
    const uint64_t n = (uint64_t)(int64_t)count << 6;                      // lsl x24, x8, #6: entries * 0x40
    for (uint64_t done = 0, i = 0; done != n; done += 0x40, i += 2) {      // subs x24, #0x40, b.eq
        const VfxTextureListEntry& e = entries[i / 2];
        if (e.texture == kNone) continue;
        const int8_t* s = *slot_table;                                     // ldr x25, [x19] per entry
        uint64_t sampler = e.sampler;
        bool texture_set = true;                                           // mov w9, #1
        if (s[i] >= 0 && sampler != kNone) {
            draw_texture_handle(cmd, s[i], GfxStage::kVertex, &e.texture, &e.sampler, hooks);
            sampler = e.sampler;                                           // ldp x8, x9, [x21, #-8]
            texture_set = e.texture != kNone;
        }
        if (s[i + 1] >= 0 && texture_set && sampler != kNone)
            draw_texture_handle(cmd, s[i + 1], GfxStage::kFragment, &e.texture, &e.sampler, hooks);
    }
}

}  // namespace hr::port::vfx
