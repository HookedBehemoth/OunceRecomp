// foliage_gather_gate 0x82c03980 and mesh_drawer_gather_a 0x82c039c0 (foliage/gather_draw.h). Each rule ends with the
// instruction it reproduces.
#include "port/foliage/gather_draw.h"

#include <cstring>

namespace hr::port::foliage {

namespace {

constexpr uint64_t kGlobalF = 0x84e42540;            // &g_84e42540 (adrp + add 0x82c03984; GOT g_84c9f2c8 0x82c039e8)
constexpr uint64_t kGlobalC = 0x84e9fcb8;            // [g_84ca3178] (0x82c03abc)
constexpr uint64_t kAlignmentGet = 0x80365940;       // f_ssb_alignment_get ([g_84cb4fa8], 0x82c03c70)
constexpr uint64_t kBind4dd0 = 0x801a4dd0, kBindName4 = 0x801a2d70, kBindName5 = 0x801a6a40;

struct Mem {
    render::GuestMemory& g;
    uint8_t* p(uint64_t a, size_t n) const {
        uint8_t* q = g.at(a, n);
        if (!q) __builtin_trap();   // (an address the inputs do not cover)
        return q;
    }
    template <class T> T r(uint64_t a) const { T v; std::memcpy(&v, p(a, sizeof v), sizeof v); return v; }
    uint64_t q(uint64_t a) const { return r<uint64_t>(a); }
    uint32_t w(uint64_t a) const { return r<uint32_t>(a); }
    uint16_t h(uint64_t a) const { return r<uint16_t>(a); }
    uint8_t b(uint64_t a) const { return r<uint8_t>(a); }
};

}  // namespace

uint32_t foliage_gather_gate(render::GuestMemory& gm, uint64_t self) {
    const Mem m{gm};
    const uint64_t F = m.q(kGlobalF);                                       // adrp; add #0x540; ldr x8, [x8]
    if (!(m.b(F + 0x31) >> 1 & 1)) return 0;                                // ldrb w9, [x8, #0x31]; tbz #1 (and w0, wzr, #1)
    if (m.b(F + 0x2b1) & 1) return 0;                                       // ldrb w8, [x8, #0x2b1]; tbnz #0
    return m.b(m.q(m.q(self + 0x18) + 0x338) + 0xc10) & 1;                  // ldr [x0+0x18]; ldr [+0x338]; ldrb [+0xc10]; and w0, w8, #1
}

void mesh_drawer_gather_a(render::GuestMemory& gm, uint64_t self, const render::DrawShapeRecord& rec, render::DrawContext& ctx, uint8_t cascade,
                          uint32_t w2, uint64_t job, uint64_t cmd, GatherDrawHooks& h) {
    const Mem m{gm};
    // B0..B1
    const uint64_t F = m.q(kGlobalF);                                       // ldr x23, GOT; ldr x8, [x23]
    if (!(m.b(F + 0x31) >> 1 & 1)) return;                                  // ldrb w9, [x8, #0x31]; tbz w9, #1
    const uint64_t U = m.q(self + 0x18);                                    // ldr x11, [x0, #0x18]
    const uint32_t pass = ctx.pass_byte;                                    // ldrb w10, [x12, #0x39]
    const uint64_t O = m.q(U + 0x338);                                      // ldr x26, [x11, #0x338]
    const uint32_t ri = w2 < m.w(U + 0x298) ? w2 : 0;                       // ldr w9, [x11, #0x298]; cmp w2, w9; csel lo
    // B1..B8: the slot (s, w27) and the any-pass flag (w13)
    uint32_t any = 1, s = 0;                                                // B8: mov w13, #1; mov w27, wzr
    if (pass == 8 || pass == 1) {                                           // cmp w10, #8; ccmp w10, #1, #4, ne; b.ne B8
        if (cascade == 0) any = 0, s = 1;                                   // ldrb w13, [x12, #0x64]; cbz -> B5 (w13 = 0)
        else if (cascade == 1) any = 0, s = 2;                              // B3 / B4
        else if (cascade == 2) any = 0, s = 3;                              // B6 / B7
    }
    if (m.b(O + 0xc10) != 1) return;                                        // B9: ldrb w14, [x26, #0xc10]; cmp #1; b.ne
    // B10..B11
    const uint64_t tab = m.q(U + 0x2a0);                                    // ldr x14, [x11, #0x2a0]
    const uint64_t P = m.q(U + 0x340);                                      // ldr x28, [x11, #0x340]
    const uint64_t a20 = m.q(self + 0x20);                                  // ldr x22, [x0, #0x20]
    const uint64_t F120 = m.q(F + 0x120);                                   // ldr x24, [x8, #0x120]
    if (!(any & 1) && !(m.b(self + 0xc) >> 2 & 1)) return;                  // tbnz w13, #0; ldrb w8, [x0, #0xc]; tbz #2
    // B12..B14
    const uint64_t R = tab + (uint64_t)((int64_t)(int32_t)ri * 0x498);      // smaddl x21, w9, w8 (0x498), x14
    const uint32_t T = (uint32_t)(pass == 0) & m.w(self + 0xa0);            // ldr w9, [x0, #0xa0]; cset w8, eq; and; stur [x29-4]
    if (T == 1) {                                                           // cmp w8, #1; b.ne B15
        const uint64_t C = m.q(kGlobalC);                                   // ldr x8, [x8, #0x178]; ldr x8, [x8]
        const uint32_t c8 = m.w(C + 8);                                     // ldr w9, [x8, #8]
        if ((c8 & 3) == 0) {                                                // tst w9, #3; b.ne B15
            const uint32_t th = m.h(C + 0x14), tw = m.h(C + 0x16);          // ldrh w12, [x8, #0x14]; ldrh w8, [x8, #0x16]
            const uint32_t sa8 = m.w(self + 0xa8), sac = m.w(self + 0xac);  // ldp w10, w11, [x10, #0xa8]
            const bool z = (c8 & 4) == 0;                                   // tst w9, #4
            const uint32_t w22 = z ? sac : tw, w23 = z ? sa8 : th;          // csel w22, w11, w8, eq; csel w23, w10, w12, eq
            h.set_tiled_cache_action(cmd, 1);                               // blr pfn_nvnCommandBufferSetTiledCacheAction (x0 [x20+0xd8], 1)
            h.set_tiled_cache_tile_size(cmd, w23, w22);                     // blr pfn_nvnCommandBufferSetTiledCacheTileSize (w1 w23, w2 w22)
        }
    }
    // B15..B16
    h.bind_7a60(job, rec);                                                  // bl f_801a7a60 (x20, x19)
    h.bind_5d00(job, rec, a20);                                             // bl f_801a5d00 (x20, x19, x22)
    {
        const uint32_t n = m.w(R + 0x480);                                  // ldr w8, [x21, #0x480]
        const uint64_t base = m.q(R + 0x488);                               // ldr x9, [x21, #0x488]
        const uint32_t k = s < n ? s : 0;                                   // cmp w27, w8; csel lo
        h.bind(kBind4dd0, job, rec, 9, base + (uint64_t)k * 0x88);          // umaddl x3, w8, w10 (0x88), x9; bl f_801a4dd0 (w2 9, w4 0)
    }
    if (pass == 0xa || pass == 0) {                                         // cmp w11, #0xa; ccmp w11, #0, #4, ne; b.ne B17
        h.bind(kBindName4, job, rec, 4, O + 0x2d8);                         // bl mesh_bind_name4 (w2 4, x3 x26+0x2d8)
        h.bind(kBindName5, job, rec, 5, O + 0xc40);                         // bl mesh_bind_name5 (w2 5, x3 x26+0xc40)
        h.bind(kBind4dd0, job, rec, 0xb, F120 + 0x470);                     // bl f_801a4dd0 (w2 0xb, x3 x24+0x470)
    }
    // B17..B41: the entry's vfunc +0x10
    auto index = [&] {
        const uint32_t i = m.w(P + 0x198), n = m.w(P + 0x1a0);              // ldr w8, [x28, #0x198]; ldr w9, [x28, #0x1a0]
        return i < n ? i : 0u;                                              // cmp; csel lo
    };
    uint32_t i = index();
    const uint64_t G = m.q(m.q(kGlobalF) + 0x2b0);                          // ldr x9, [x23]; ldr x9, [x9, #0x2b0]
    uint32_t w10 = 0;                                                       // B18
    if (G >> 16 & 1) {                                                      // tbnz w9, #0x10, B29
        const uint32_t kind = m.w(self + 8);                                // B29: ldr x12, [sp, #0x10]; ldr w12, [x12, #8]
        if (kind > 0xf) w10 = 1;                                            // cmp w12, #0xf; b.hi B39
        else {
            const uint32_t bit = 1u << kind;                                // B30: lsl w12, w13, w12
            if (bit & 0x3f8f) w10 = pass == 2;                              // tst #0x3f8f; B31 / B32: cmp w11, #2; cset eq
            else if (!(bit & 0x70)) w10 = 0;                                // B37: tst #0x70; b.eq B18
            else if (pass - 1 < 2) w10 = 1;                                 // B38: sub w12, w11, #1; cmp #2; b.hs B40; B39
            else if (pass != 8) w10 = 0;                                    // B40: cmp w11, #8; b.ne B18
            else w10 = cascade == 0;                                        // B41: ldrb w10, [x10, #0x64]; cmp #0; B32 cset eq
        }
    }
    if (!(G >> 14 & 1) && (((uint32_t)(G >> 15) & 1) | w10) & 1) {         // B19: tbnz w9, #0xe; B20: ubfx #0xf; orr; tbnz #0
        const uint64_t E = m.q(P + 0x1a8) + (uint64_t)((int64_t)(int32_t)i * 0x90);   // B36: smaddl x0, w8, w10 (0x90), x9
        h.entry_vfunc10(m.q(m.q(E) + 0x10), E, job);                        // ldr x8, [x0]; ldr x8, [x8, #0x10]; blr (x1 x20, w2 0)
    }
    // B21..B24
    h.bind(kBindName4, job, rec, 7, P + 0x188);                             // bl mesh_bind_name4 (w2 7, x3 x28+0x188)
    i = index();
    if (m.b(a20 + 8) & 1) {                                                 // ldrb w9, [x22, #8]; tbz #0, B25
        const uint64_t E = m.q(P + 0x1a8) + (uint64_t)((int64_t)(int32_t)i * 0x90);   // smaddl x21, w8, w10 (0x90), x9
        const uint32_t w23 = m.b(E + 0x4a);                                 // ldrb w23, [x21, #0x4a]
        const uint64_t base = m.q(E + 0x80);                                // ldr x22, [x21, #0x80]
        const uint32_t w24 = m.h(E + 0x48);                                 // ldrh w24, [x21, #0x48]
        const uint32_t w26 = m.w(E + 0x40);                                 // ldr w26, [x21, #0x40]
        uint32_t first, second;
        uint64_t fn = m.q(m.q(E) + 0x28);                                   // ldr x8, [x21]; ldr x8, [x8, #0x28]
        if (fn == kAlignmentGet) first = second = m.w(E + 0x88);            // B23: ldr w8, [x21, #0x88]; mov w0, w8
        else {
            first = h.entry_vfunc28(fn, E);                                 // B33: blr x8; str w0, [sp, #0x10]
            fn = m.q(m.q(E) + 0x28);                                        // ldr x8, [x21]; ldr x8, [x8, #0x28]
            second = fn == kAlignmentGet ? m.w(E + 0x88) : h.entry_vfunc28(fn, E);   // B34: ldr w0, [x21, #0x88] / B42: blr x8
        }
        const uint32_t sz = (w26 + first - 1) & (0u - second);              // B24: add; sub #1; neg w10, w0; and
        const uint32_t cnt = (uint32_t)((uint64_t)w24 * (w23 >> 4));        // lsr x9, x23, #4; umull x9, w24, w9 (w9 below)
        h.draw_mesh_tasks_indirect(cmd, (uint64_t)cnt * sz + base);         // umaddl x1, w9, w8, x22; blr DrawMeshTasksIndirect
    }
    // B25..B27
    ctx.triangle_count = (int32_t)((uint32_t)ctx.triangle_count + m.w(P + 0x1b0));   // ldr w9, [x28, #0x1b0]; ldr w10, [x8, #0x50]; add; str
    if (T == 0) return;                                                     // ldur w8, [x29, #-4]; cbz
    if (m.b(m.q(kGlobalC) + 8) & 3) return;                                 // ldrb w8, [x8, #8]; tst #3; b.ne
    h.set_tiled_cache_action(cmd, 2);                                       // br pfn_nvnCommandBufferSetTiledCacheAction (w1 2)
}

}  // namespace hr::port::foliage
