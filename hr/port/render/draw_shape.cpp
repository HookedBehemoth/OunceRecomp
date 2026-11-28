// draw_shape 0x8008f8e0 (render/draw_shape.h). Each rule ends with the instruction it reproduces.
#include "port/render/draw_shape.h"

#include <cstring>

namespace hr::port::render {

namespace {

constexpr uint64_t kDelegateInvokeA = 0x84cd9190;   // [g_84cd9190]: the member delegate's invoke (an image word)
constexpr uint64_t kInvokeB = 0x82c015e0;           // adrp + add 0x8008fa64
constexpr uint64_t kFunctionA = 0x83ac90d0;         // adrp + add 0x8008f9a8
constexpr uint64_t kFunctionB = 0x82c01120;         // adrp + add 0x8008fa94
constexpr uint64_t kGlobalG = 0x84eb0cf8;           // &g_84eb0cf8 (adrp + add; [it] the object)
constexpr uint64_t kGate20Default = 0x84ca3020;     // [g_84ca3020]
constexpr uint64_t kGlobalF = 0x84e42540;           // &g_84e42540

struct Mem {
    GuestMemory& g;
    uint8_t* p(uint64_t a, size_t n) const {
        uint8_t* q = g.at(a, n);
        if (!q) __builtin_trap();   // (an address the inputs do not cover)
        return q;
    }
    template <class T> T r(uint64_t a) const { T v; std::memcpy(&v, p(a, sizeof v), sizeof v); return v; }
    uint64_t q(uint64_t a) const { return r<uint64_t>(a); }
    uint32_t w(uint64_t a) const { return r<uint32_t>(a); }
    uint8_t b(uint64_t a) const { return r<uint8_t>(a); }
};

}  // namespace

void draw_shape(GuestMemory& gm, uint64_t si, DrawContext& ctx, uint64_t cmd, uint32_t w2, uint32_t w3, DrawShapeHooks& h) {
    const Mem m{gm};
    // 0x8008f8fc..0x8008f91c, 0x8008fb74..0x8008fbc0: the geometry mode
    const uint8_t mode = m.b(m.q(si + 0x68) + 0x69e);                     // ldr x8, [x0, #0x68]; ldrb w23, [x8, #0x69e]
    if (mode != ctx.geometry_mode) {                                      // ldrb w8, [x1, #0x3b]; cmp; b.ne
        ctx.geometry_mode = mode;                                         // strb w23, [x19, #0x3b]
        h.set_geometry_mode(cmd, mode);                                   // ldr x0, [x8 ([x19+0x28]), #0xd8]; blr [g_84d67d90]
        const uint32_t f = ctx.flags;                                     // ldr w8, [x19, #0x5c]
        if (mode == 1 || (f & 0x4000) != 0)                               // cmp w23, #1; and w9, #0x4000; ccmp w9, #0, #0, ne; b.eq
            ctx.flags = (f & ~0x4000u) | (mode == 1 ? 0x4000u : 0u);      // and #0xffffbfff; csel w9, #0x4000, wzr, eq; orr; str
    }
    if (!(h.material_bind(ctx, si) & 1)) return;                          // bl draw_material_bind (x0 ctx, x1 SI, w2 0); tbz w0, #0
    // 0x8008f934..0x8008f96c: the record
    uint32_t sl = ctx.slot_override;                                      // ldrb w9, [x19, #0x62]
    if (sl == 0xff) sl = m.b(si + ctx.pass_byte + 0x2c);                  // cmp #0xff; ldrb w9, [x19, #0x39]; add; ldrb [x9, #0x2c]
    DrawShapeRecord rec;
    rec.ctx = &ctx, rec.item = si;
    rec.slot = m.q(si + 0x68) + (uint64_t)((int64_t)(int8_t)(uint8_t)sl * 0x40) + 0x18;   // sxtb; add x8, x8, x9, lsl #6; add #0x18
    rec.w2 = w2, rec.w3 = w3;                                             // stp w22, w20, [sp, #0x18]
    // 0x8008f964..0x8008f984: the delegate
    const uint64_t D = m.q(si + 0x88);                                    // ldr x9, [x21, #0x88]
    const uint64_t d8 = D + 8;                                            // ldr x8, [x0, #8]!
    const uint64_t invoke = m.q(m.q(d8));                                 // ldr x8, [x8]
    const bool a = invoke == m.q(kDelegateInvokeA);                       // ldr x10, [x10, #0x190]; cmp; b.ne 0x8008fa64
    if (!a && invoke != kInvokeB) {                                       // 0x8008fa64..0x8008fa70: cmp; b.ne 0x8008fbc4
        h.call_invoke(invoke, d8, rec);                                   // mov x1, sp; blr x8 (x0 D+8)
        return;
    }
    const uint64_t obj = m.q(D + 0x10);                                   // ldr x10, [x9, #0x10]
    if (obj == 0) return;                                                 // cbz x10
    uint64_t fn = m.q(D + 0x18);                                          // ldp x8, x11, [x9, #0x18]
    const uint64_t adj = m.q(D + 0x20);
    if (((adj & 1) | fn) == 0) return;                                    // and x9, x11, #1; orr x12; cbz
    const uint64_t self = obj + (uint64_t)((int64_t)adj >> 1);            // add x0, x10, x11, asr #1
    if (adj & 1) fn = m.q(m.q(self) + fn);                                // cbnz x9: ldr x9, [x0]; ldr x8, [x9, x8]
    if (a) {
        if (fn != kFunctionA) {                                           // cmp x8, x9 (f_83ac90d0); b.ne 0x8008fbc4
            h.call_member(fn, self, rec);
            return;
        }
        // 0x8008f9b8..0x8008fa48: the gate of f_83ac90d0's class
        const uint64_t G = m.q(kGlobalG);                                 // ldr x8, [x8] (&g_84eb0cf8)
        const uint64_t G68 = m.q(G + 0x68);                               // ldr x9, [x8, #0x68]
        uint32_t i = ctx.view_slot;                                       // ldrb w10, [x19, #0x38]
        if (m.w(G68 + 0x150) <= i) i = 0;                                 // ldr w11, [x9, #0x150]; cmp w11, w10; b.ls (w10 = 0)
        const int32_t k = (int8_t)m.b(m.q(G68 + 0x158) + 2ull * i);       // ldr x9, [x9, #0x158]; ubfiz x10, #1; ldrsb w1
        if (k == -1) return;                                              // cmn w1, #1; b.eq
        if ((0xcu & ~m.w(G + 0xaa8)) != 0) return;                        // ldr w9, [x8, #0xaa8]; bics wzr, w10 (0xc), w9; b.ne
        if (m.w(G + 0x200) != 0) return;                                  // ldr w8, [x8, #0x200]; cbnz
        const uint64_t T = m.q(self + 0x18);                              // ldr x8, [x0, #0x18]
        if ((0xcu & ~m.w(T)) != 0) return;                                // ldr w9, [x8]; bics wzr, w10, w9; b.ne
        uint32_t j = (uint32_t)k;                                         // mov w9, w1
        if (m.w(T + 0x1e28) <= (uint32_t)k) j = 0;                        // ldr w10, [x8, #0x1e28]; cmp w10, w1; b.ls (w9 = 0)
        if (m.b(m.q(T + 0x1e30) + (uint64_t)((int64_t)(int32_t)j * 0xf8) + 0xc6) != 1) return;   // smaddl x8, w9, w10 (0xf8); ldrb [x8, #0xc6]
        h.call_slot30(m.q(m.q(self) + 0x30), self, k, rec);               // ldr x8, [x0]; ldr x8, [x8, #0x30]; blr (x1 w1, x2 sp)
        return;
    }
    if (fn != kFunctionB) {                                               // cmp x8, x9 (f_82c01120); b.ne 0x8008fbc4
        h.call_member(fn, self, rec);
        return;
    }
    // 0x8008faa4..0x8008fb6c: the gate of f_82c01120's class
    if ((3u & ~m.w(self + 0xc)) != 0) return;                             // ldr w8, [x0, #0xc]; bics wzr, w9 (3), w8; b.ne
    const uint64_t g20 = m.q(m.q(self) + 0x20);                           // ldr x8, [x0]; ldr x8, [x8, #0x20]
    if (g20 != m.q(kGate20Default) && !(h.call_gate20(g20, self) & 1)) return;   // ldr x9 ([g_84ca3020]); cmp; b.eq; blr x8; tbz w0, #0
    const uint64_t F = m.q(kGlobalF);                                     // ldr x8, [x8] (&g_84e42540)
    if (m.b(F + 0x141) & 1) return;                                       // ldrb w9, [x8, #0x141]; tbnz #0
    if (m.b(F + 0x2b0) >> 1 & 1) return;                                  // ldrb w9, [x8, #0x2b0]; tbnz #1
    if (!(m.w(m.q(m.q(F + 0xf0) + 0x338) + 8) >> 1 & 1)) return;          // ldr x8, [x8, #0xf0]; ldr x8, [x8, #0x338]; ldapr w8, [x8+8]; tbz #1
    const uint64_t U = m.q(self + 0x18);                                  // ldr x9, [x0, #0x18]
    const uint32_t vi = ctx.view_slot;                                    // ldr x8, [sp]; ldrb w8, [x8, #0x38]
    if (m.r<int32_t>(U + 0x288) <= (int32_t)vi) return;                   // ldr w10, [x9, #0x288]; cmp w10, w8; b.le
    const uint64_t e = m.q(U + 0x290) + (uint64_t)vi * 0xc;               // ldr x9, [x9, #0x290]; umaddl x8, w8, w10 (0xc), x9
    if (m.b(e + 8) != 1) return;                                          // ldrb w9, [x8, #8]; cmp #1; b.ne
    const uint32_t e4 = m.w(e + 4);                                       // ldr w2, [x8, #4]
    if (e4 >> 31) return;                                                 // tbnz w2, #0x1f
    if (m.q(si + 0x68) != m.q(m.q(self + 0x20) + 0x50)) return;           // ldr x8, [sp, #8]; ldr x9, [x0, #0x20]; [x8+0x68] / [x9+0x50]; b.ne
    h.call_slot58(m.q(m.q(self) + 0x58), self, rec, e4);                  // ldr x8, [x0]; ldr x8, [x8, #0x58]; mov x1, sp; blr
}

}  // namespace hr::port::render
