// pass_env_cube_capture_gate 0x80288be0, pass_env_cube_capture 0x80288d10, pass_env_cube_capture_face 0x80288e50,
// pass_env_cube_face_end 0x802b7f70, pass_env_cube_camera 0x8025e740 and f_80289240 (render/env_cube_capture.h). Each
// rule ends with the instruction it reproduces.
#include "port/render/env_cube_capture.h"

#include "port/a64.h"
#include "port/math/a64_arith.h"
#include "port/math/a64_fused.h"
#include "port/view/projection.h"

namespace hr::port::render {

namespace {

using a64::fmadd;
using a64::fmaxnm;
using a64::fmul;
using a64::fnmadd;
using a64::fnmul;
using a64::fsqrt;
using a64::fdiv;

// the image's GOT entries and constants (guest addresses)
constexpr uint64_t kGotViewportMode = 0x84cb4c38, kGotScale = 0x84cb4c40, kGotOffset = 0x84cb4c48, kGotViewportVt = 0x84ca9cf0;
constexpr uint64_t kGotGfx = 0x84ca2d60, kGotDta = 0x84ca9c68, kGotPs = 0x84ca9c30, kGotVa = 0x84ca9c38, kGotPrograms = 0x84caa4a8;
constexpr uint64_t kGotClearObject = 0x84ca2d50, kGotDepthMode = 0x84ca5858, kGotQueryDefault = 0x84cb5840, kGotQueryArg = 0x84c9e7e8;
constexpr uint64_t kFaceBasis = 0x84ea18c0, kFormatRows = 0x83f47b44, kKindTable = 0x84c20238, kLightDesc = 0x84ea1ba8;
constexpr uint64_t kProjRotation = 0x84e9f6b8, kProjScale = 0x84d61fcc, kProjOffset = 0x84e9f6bc;

struct Mem {
    GuestMemory& g;
    uint8_t* p(uint64_t a, size_t n) const {
        uint8_t* q = g.at(a, n);
        if (!q) __builtin_trap();   // (an address the inputs do not cover: the caller's capture is short)
        return q;
    }
    template <class T> T r(uint64_t a) const { T v; std::memcpy(&v, p(a, sizeof v), sizeof v); return v; }
    template <class T> void w(uint64_t a, T v) const { std::memcpy(p(a, sizeof v), &v, sizeof v); }
    uint64_t q(uint64_t a) const { return r<uint64_t>(a); }
    uint32_t w32(uint64_t a) const { return r<uint32_t>(a); }
    float f(uint64_t a) const { return r<float>(a); }
    uint8_t b(uint64_t a) const { return r<uint8_t>(a); }
};

/// The viewport bounds by mode from a size (w, h): the face's (0x80288f44..0x80288f6c, 0x802891f8..0x8028922c)
void face_bounds(int32_t mode, float w, float h, EnvCubeViewport& vp) {
    const uint32_t um = (uint32_t)mode;
    float s3, s5, s1, s2;
    const float zero = 0.0f;
    if (um == 0 || um - 3u <= 2u) {                                // cbnz w8; sub w8, #3; cmp #2; b.ls
        const float s4 = w;                                        // ldr s4, [x27, #0x3c0]
        s2 = h;                                                    // ldr s2, [x27, #0x3c4]
        s3 = s4 > 0.0f ? zero : s4;                                // fcsel s3, s1, s4, gt
        s1 = s4 > 0.0f ? s4 : zero;                                // fcsel s1, s4, s1, gt
    } else if (um - 1u < 2u) {                                     // sub w9, w8, #1; cmp #2; b.hs
        s1 = h;                                                    // ldr s1, [x27, #0x3c4]
        s2 = w;                                                    // ldr s2, [x27, #0x3c0]
        s3 = s1 > 0.0f ? zero : s1;                                // fcsel s3, s4, s1, gt
        s1 = fmaxnm(s1, zero);                                     // fmaxnm s1, s1, s4
    } else {
        return;                                                    // b 0x80288f70: the bounds stay
    }
    s5 = s2 > 0.0f ? zero : s2;                                    // fcmp s2, #0; fcsel s5, s4, s2, gt (0x80288f60)
    s2 = fmaxnm(s2, zero);                                         // fmaxnm s2, s2, s4
    vp.x0 = f32_bits(s3), vp.y0 = f32_bits(s5);                    // stp s3, s5, [sp, #8]
    vp.x1 = f32_bits(s1), vp.y1 = f32_bits(s2);                    // stp s1, s2, [sp, #0x10]
}

}  // namespace

void env_cube_capture_gate(GuestMemory& gm, uint64_t s, uint64_t v, EnvCubeHooks& h) {
    const Mem m{gm};
    if (!(m.r<uint16_t>(v + 0x54dc) >> 2 & 1)) return;            // ldrh w8, [x2, x8 (0x54dc)]; tbz w8, #2
    if (m.q(s + 0x1f0) == 0) return;                               // ldr x8, [x0, #0x1f0]; cbz
    if (m.b(m.q(s + 8) + 0x540) != 1) return;                      // ldrb w8, [x8, #0x540]; cmp #1; b.ne
    const uint64_t o = m.q(v + 0x5f0);                             // ldr x8, [x2, #0x5f0]
    const uint16_t f = m.r<uint16_t>(o + 0x8a);                    // ldrh w9, [x8, #0x8a]
    uint64_t q;
    if ((f & 0x21) != 0 && (f & 2) != 0 && m.q(o + 0x1f0) != 0) {  // and; and; cmp; ccmp ne; b.ne; ldr x9, [x8, #0x1f0]; cbz
        q = m.q(o + 0x1f0) + 8;                                    // add x0, x9, #8
    } else {
        const uint64_t x8 = m.q(o + 0x78);                         // ldr x8, [x8, #0x78]
        q = x8 == 0 ? m.q(kGotQueryDefault) : x8;                  // csel x0, x9 ([g_84cb5840]), x8, eq
    }
    // (the static guard g_84c9e7f0 taken as done: its block stores [g_84c9e7e8]'s target once)
    const uint64_t fn = m.q(m.q(q));                               // ldr x8, [x0]; ldr x8, [x8]
    const uint64_t a3 = h.gate_query(fn, q, m.q(kGotQueryArg));    // ldr x1, [x1, #0x7e8]; blr x8
    env_cube_capture(gm, m.q(s + 0x1f0), a3, h);                   // b pass_env_cube_capture (w2 = b[V+8], not read)
}

void env_cube_capture(GuestMemory& gm, uint64_t mgr, uint64_t a3, EnvCubeHooks& h) {
    const Mem m{gm};
    if (a3 != 0) {                                                 // cbz x3
        const uint64_t x8 = m.q(a3 + 0x44);                        // ldur x8, [x3, #0x44]
        m.w<uint32_t>(mgr + 0xca0, m.w32(a3 + 0x4c));              // ldr w9, [x3, #0x4c]; str w9, [x20, #0xca0]
        m.w<uint64_t>(mgr + 0xc98, x8);                            // str x8, [x20, #0xc98]
    }
    m.w<uint32_t>(mgr + 0xc88, m.b(mgr + 0xb) == 1 ? 3u : 0u);     // ldrb; cmp #1; csel w8, #3, wzr, eq; str
    if (!(m.r<uint16_t>(mgr + 8) >> 2 & 1)) return;                // ldrh w8, [x20, #8]; tbz #2
    const int32_t count = m.r<int32_t>(mgr + 0xee8);               // ldrsw x8, [x20, #0xee8]
    if (count == 0) return;                                        // cbz w8
    uint64_t e = m.q(mgr + 0xef0);                                 // ldr x22, [x20, #0xef0]
    const uint64_t end = e + (uint64_t)((int64_t)count * 0x1c0);   // smaddl x24, w8, w9, x22
    uint32_t i = 0;                                                // mov w21, wzr
    do {
        if (m.q(e + 0x160) != 0) {                                 // ldr x8, [x22, #0x160]; cbz
            int32_t f = m.r<int8_t>(e + 0x1b8);                    // ldrsb w23, [x22, #0x1b8]
            if (f < 6) {                                           // cmp w23, #6; b.ge
                const int32_t b9 = m.r<int8_t>(e + 0x1b9);         // ldrsb w8, [x22, #0x1b9]
                const int32_t last = b9 < 6 ? b9 : 6;              // csel w26, w8, w25 (6), lt
                if (b9 > f) {                                      // cmp w8, w23; b.le
                    do {
                        env_cube_capture_face(gm, mgr, e, i, (uint32_t)f, h);   // bl pass_env_cube_capture_face
                        i++, f++;                                  // add w21 / w23, #1
                    } while (f < last);                            // cmp w23, w26; b.lt
                }
            }
            if (m.r<int8_t>(e + 0x1b9) > 6 && !(m.b(e + 0x1a0) & 1))   // ldrsb; cmp #6; b.gt; ldrb [#0x1a0]; tbnz #0
                h.cubemap_filter(e);                               // bl pass_cubemap_filter_caller
            if (m.b(e + 0x1a0) == 1 && m.r<int32_t>(e + 0x19c) < 1)   // ldrb; cmp #1; b.eq; ldr w8, [#0x19c]; cmp #0; b.gt
                h.entry_release(e);                                // bl env_cube_entry_release (w1 0)
            m.w<uint8_t>(e + 0x1b8, m.b(e + 0x1b9));               // ldrb w8, [x22, #0x1b9]; strb w8, [x22, #0x1b8]
        }
        e += 0x1c0;                                                // add x22, x22, #0x1c0
    } while (e != end);                                            // cmp x22, x24; b.ne
}

void env_cube_capture_face(GuestMemory& gm, uint64_t mgr, uint64_t e, uint32_t i, uint32_t face, EnvCubeHooks& h) {
    const Mem m{gm};
    const uint64_t t = m.q(m.q(e + 0x150) + 0x10);                 // ldr x8, [x2, #0x150]; ldr x27, [x8, #0x10]
    const uint64_t target = t + 0x3b8;                             // add x24, x27, #0x3b8
    const uint32_t nc = m.w32(mgr + 0x12a8);                       // ldr w8, [x0, #0x12a8]
    h.cluster_dispatch(m.q(mgr + 0x12b0) + (uint64_t)((int64_t)(int32_t)(i < nc ? i : 0u) * 0x600));   // csel lo; smaddl; bl
    EnvCubeListenerInfo info{mgr, target, mgr + 0x258, e, 3u, face, i, 0};   // stp x21, x24 / x22, x20; w8 3; stur w25 / stp w23, wzr
    const uint32_t w3 = 2u | (m.r<uint16_t>(mgr + 8) >> 1 & 1u);   // mov w25, #2; ldrh; bfxil w25, w8, #1, #1
    env_cube_camera(gm, e, 0, h);                                  // bl pass_env_cube_camera (w2 0)
    const uint64_t vpvt = m.q(kGotViewportVt) + 0x10;              // ldr x26, [x26, #0xcf0]; add x9, x26, #0x10
    EnvCubeViewport vp;
    vp.vtable = vpvt;                                              // stp x9, x8, [sp]
    vp.x0 = vp.y0 = 0x7f7fffffu;                                   // x8 = 0x7f7fffff_7f7fffff
    vp.x1 = vp.y1 = 0xff7fffffu;                                   // str x9 (0xff7fffff_ff7fffff), [sp, #0x10]
    vp.depth_near = 0, vp.depth_far = 0x3f800000u;                 // stur x9 (0x3f800000 << 32), [sp, #0x1c]
    const uint32_t depth = (m.w32(mgr + 0xcb8) & 0x20000u) ? 0u : 0x3f800000u;   // tst w8, #0x20000; fcsel s0, s0, s1, eq
    vp.mode = m.r<int32_t>(m.q(kGotViewportMode));                 // ldr w8, [x8]; str w8, [sp, #0x18]
    face_bounds(vp.mode, m.f(t + 0x3c0), m.f(t + 0x3c4), vp);
    h.clear(target, w3, mgr + 0x1c, vp, depth);                    // bl pass_clear_helper (x0 x24, w2 0, x4 M+0x1c, w5 0, x6 sp, w7 1)
    auto listener = [&](uint32_t phase) {
        const uint64_t l = m.q(mgr + 0x1140);                      // ldr x0, [x21, #0x1140]; cbz
        if (!l) return;
        info.phase = phase;                                        // stur w8, [x29, #-0x28]
        info.flags = h.listener(l, m.q(m.q(l)), info);             // ldr x8, [x0]; ldr x8, [x8]; blr x8 (x2 the record)
    };
    auto key_draw = [&](uint32_t k, uint64_t key) {
        const uint32_t n = m.w32(mgr + 0x248);                     // ldr w8 / w9, [x21, #0x248]
        uint32_t idx;
        if (k == 0) idx = 2 * i < n ? 2 * i : 0;                   // lsl w25, w23, #1; cmp; csel lo
        else idx = (2 * i | 1) < n ? 2 * i + 1 : 0;                // bfi w8 (1), w23, #1; cmp; csinc w8, wzr, w25, hs
        const uint64_t s = m.q(mgr + 0x250) + (uint64_t)((int64_t)(int32_t)idx * 0xc0);   // smaddl x24 / x23, w8, w10, x9
        EnvCubeKeyArgs a{};
        std::memcpy(a.setup, m.p(s, 0x88), 0x88);                  // bl libc_memcpy (sp, setup, 0x88)
        std::memcpy(a.s90, m.p(s + 0x90, 0x10), 0x10);             // ldp x9, x8, [x24, #0x90]; stp [sp, #0x90]
        a.viewport_vtable = vpvt;                                  // str x8 (x26 + 0x10), [sp, #0x88]
        a.a0 = m.q(s + 0xa0), a.a8 = m.w32(s + 0xa8);              // ldr x9, [x24, #0xa0]; ldr w8, [x24, #0xa8]
        std::memcpy(a.b0, m.p(s + 0xb0, 0x10), 0x10);              // ldp x9, x8, [x24, #0xb0]; stp [sp, #0xb0]
        a.key = key, a.c8 = 0xffffffff00000000ull;                 // stp x27 / x24, x8 (-1 << 32), [sp, #0xc0]
        a.d0 = 0, a.d8 = 0;                                        // str xzr, [sp, #0xd0]; str wzr, [sp, #0xd8]
        h.key_draw(mgr + 0x258, a);                                // bl pass_key_draw (x0 x22 = M+0x258)
    };
    listener(0);                                                   // stur wzr, [x29, #-0x28] (0x80288f9c)
    if (info.flags & 1) key_draw(0, mgr + 0x48);                   // ldurb w8, [x29, #-0x5c]; tbz #0
    listener(1);                                                   // 0x80289040
    // the face camera C (0x8028905c..0x80289100): its view 3x4 and the explicit projection of its 4x4
    const uint64_t c = m.q(mgr + 0x270) + (uint64_t)((int64_t)(int32_t)i * 0x480);   // smaddl x24, w23, w9, x8
    float view[3][4];
    std::memcpy(view, m.p(c, 0x30), 0x30);                         // libc_memcpy (x28 + 0x38, C, 0x30); then copied to x28 + 8
    float pm[4][4];
    std::memcpy(pm, m.p(c + 0x1a8, 0x40), 0x40);
    view::SeadProjectionMatrix proj{};
    view::ProjectionGlobals pg;
    pg.rotation = m.r<int32_t>(kProjRotation), pg.z_scale = m.w32(kProjScale), pg.z_offset = m.w32(kProjOffset);
    view::SeadProjectionVtable vt;
    vt.update_matrix = m.q(view::ProjectionCode::kMatrixClassVtable + 0x58), vt.rotate_matrix = m.q(view::ProjectionCode::kMatrixClassVtable + 0x60);
    view::projection_from_matrix(proj, pm, 0, pg, &vt);            // bl f_8025d0c0 (sp, C + 0x1a8, 0)
    struct NoHooks final : view::ProjectionHooks {
        void update_matrix(uint64_t, view::SeadProjection&) override { __builtin_trap(); }   // (the class's slots are the defaults)
        void rotate_matrix(uint64_t, view::SeadProjection&, int32_t) override { __builtin_trap(); }
    } ph;
    const int32_t dm = m.r<int32_t>(m.q(kGotDepthMode));
    float(*r)[4] = view::projection_matrix(proj.p, dm, ph);        // bl sead_persp_proj_inline_a
    float s4 = fmul(r[1][1], r[1][1]);                             // fmul s4, s4, s4 (+0x14)
    float s1 = fmul(r[0][1], r[0][1]);                             // fmul s1, s1, s1 (+4)
    float s3 = fmadd(r[1][0], r[1][0], s4);                        // fmadd s3, s3, s3, s4 (+0x10)
    float s0 = fmadd(r[0][0], r[0][0], s1);                        // fmadd s0, s0, s0, s1
    s3 = fmadd(r[1][2], r[1][2], s3);                              // fmadd s3, s5, s5, s3 (+0x18)
    s0 = fmadd(r[0][2], r[0][2], s0);                              // fmadd s0, s2, s2, s0 (+8)
    s3 = fsqrt(s3), s0 = fsqrt(s0);
    const float ratio = fdiv(s3, s0);                              // fdiv s8, s3, s0
    int32_t cache = -1;                                            // mov w8, #-1; stur w8, [x29, #-0x1c]
    r = view::projection_matrix(proj.p, dm, ph);                   // bl sead_persp_proj_inline_a (no update now)
    bake_lights_draw(gm, ratio, m.q(e + 0x160), r, view, cache, h);   // bl f_80289240 (s0, [x20+0x160], holder, x0, x28+8, x29-0x1c)
    if (info.flags & 2) key_draw(1, mgr + 0x148);                  // ldurb w8, [x29, #-0x5c]; tbz #1
    listener(2);                                                   // 0x802891ac
    env_cube_face_end(gm, e, h);                                   // bl pass_env_cube_face_end
}

void env_cube_face_end(GuestMemory& gm, uint64_t e, EnvCubeHooks& h) {
    const Mem m{gm};
    const uint64_t t = m.q(m.q(e + 0x150) + 0x10);                 // ldr x8, [x0, #0x150]; ldr x21, [x8, #0x10]
    const uint64_t l = m.q(m.q(e + 0x1a8) + 0x460);                // ldr x8, [x0, #0x1a8]; ldr x0, [x8, #0x460]
    if (l) h.end_listener(l, m.q(m.q(l)), t + 0x3b8, m.w32(e + 0x18c));   // {T+0x3b8, w[E+0x18c]}; blr [[x0]]
    h.end_target(t);                                               // bl f_802b80d0 (T, holder, 1)
    if (m.b(t + 0x7a8) >> 3 & 1) {                                 // ldrb w8, [x21, #0x7a8]; tbz #3
        if (m.q(t + 0x108) != 0)                                   // ldr x8, [x21, #0x108]; cbz
            h.barrier((m.w32(m.q(m.q(kGotGfx)) + 0x9cc) & 2) ? 0x112u : 0x12u);   // ldr x8, [x8]; ldr w8, [x8, #0x9cc]; tst w8, #2; csel w1, w9 (0x12), w8 (0x112), eq
        const uint64_t dta = m.q(m.q(kGotDta));                    // ldr x22, [x22, #0xc68]; ldr x0, [x22]
        const uint64_t b1 = m.q(t + 0x1f8);
        if (b1) h.dta_free(dta, b1);                               // cbz x1; bl dta_free
        const uint64_t b2 = m.q(t + 0x2c0);
        m.w<uint64_t>(t + 0x1f8, 0);                               // str xzr, [x21, #0x1f8]
        if (b2) h.dta_free(m.q(m.q(kGotDta)), b2);                 // ldr x0, [x22]; bl dta_free
        const uint8_t f = m.b(t + 0x7a8);                          // ldrb w8, [x21, #0x7a8]
        m.w<uint64_t>(t + 0x2c0, 0), m.w<uint64_t>(t + 0x2c8, 0);  // stp xzr, xzr, [x23]
        m.w<uint64_t>(t + 0x2d8, 0), m.w<uint64_t>(t + 0x2e0, 0);  // str xzr, [#0x2d8]; str xzr, [#0x2e0]
        m.w<uint8_t>(t + 0x7a8, f & 0x87);                         // and w8, w8, #0xffffff87; strb
    }
    const uint64_t src = m.q(e + 0x160);                           // ldr x8, [x19, #0x160]
    if ((m.q(src + 0x180) | m.q(src + 0x188)) == 0) {              // ldp x8, x9, [x8, #0x180]; orr; cbz
        m.w<uint8_t>(e + 0x1a0, 1);                                // strb w8 (1), [x19, #0x1a0]
        return;
    }
    const uint32_t n = m.w32(e + 0x18c) + 1;                       // ldr w8, [x19, #0x18c]; add #1; str
    m.w<uint32_t>(e + 0x18c, n);
    if (n >= 6 && (m.b(e + 0x198) & 1)) h.cubemap_filter(e);       // cmp w8, #6; b.lo; ldrb [#0x198]; tbnz #0
}

void env_cube_camera(GuestMemory& gm, uint64_t e, uint32_t a2, EnvCubeHooks& h) {
    const Mem m{gm};
    if (m.w32(e + 0x18c) == 0) {                                   // ldr w8, [x0, #0x18c]; cbz (0x8025e768)
        const uint64_t src = m.q(e + 0x160);                       // ldr x9, [x20, #0x160]
        uint64_t tex = m.q(src + 0x10);                            // ldr x1, [x9, #0x10]
        uint8_t row = m.b(kFormatRows + 21ull * m.b(tex + 0xb8) + 0xa);   // ldrb w8, [x1, #0xb8]; x8 * 21; ldrb w10, [x8, #0xa]
        const uint64_t p = m.q(e + 0x1a8);                         // ldr x8, [x20, #0x1a8]
        uint64_t arg = tex;
        if ((row & 1) || !(m.b(p + 0x473) >> 6 & 1) || m.w32(src + 0x2998) != 0) {   // tbnz w10, #0; tbz [#0x473] #6; cbnz [#0x2998]
            // 0x8025ea58: the depth target's descriptor (sp+8..+0x3b)
            const uint32_t kind = m.w32(e + 0x168);                // ldr w9, [x20, #0x168]
            uint8_t d[0x3c] = {};
            const uint64_t q8 = m.q(kKindTable + 8ull * kind);     // ldr x9, [x10, x9, lsl #3]
            const uint32_t w10 = m.w32(p + 0x2dc), w14 = 8;        // ldr w8, [x8, #0x2dc]; stp w8, w11 (8), [sp, #0x10]
            const uint16_t th = m.r<uint16_t>(tex + 0x40);         // ldrh w8, [x1, #0x40]
            const uint32_t size = th > 1 ? th : 1u;                // cmp w8, #1; csinc w8, w8, wzr, hi
            const uint64_t q20 = 0x100000001ull, q28 = 0;          // stp x8, xzr, [sp, #0x20]
            const uint32_t w30 = (kind & ~2u) != 0;                // tst w9, #0xfffffffd; cset ne; str [sp, #0x30]
            std::memcpy(d + 0x0, &q8, 8), std::memcpy(d + 0x8, &w10, 4), std::memcpy(d + 0xc, &w14, 4);
            std::memcpy(d + 0x10, &size, 4), std::memcpy(d + 0x14, &size, 4), std::memcpy(d + 0x18, &q20, 8), std::memcpy(d + 0x20, &q28, 8);
            std::memcpy(d + 0x28, &w30, 4);                        // (+0x2c..+0x33: stur xzr, [sp, #0x34] covers +0x2c..+0x33 of d)
            h.depth_target(e + 0x170, (kind & ~1u) == 2, d);       // cset w2, eq (w12 == 2); bl f_8353fd20 (E+0x170, holder, w2, sp+8)
            arg = m.q(e + 0x170);                                  // ldr x1, [x20, #0x170]
        }
        const uint64_t o = m.q(e + 0x150);
        h.target_vcall(o, m.q(m.q(o) + 0x28), arg);                // ldr x8, [x0]; ldr x8, [x8, #0x28]; blr x8
        const uint64_t s2 = m.q(e + 0x160);                        // ldr x9, [x20, #0x160]
        if (m.w32(s2 + 0x29c0) == m.w32(s2 + 0x29c8) && (m.b(s2 + 0x2d78) >> 1 & 1)) {   // cmp; b.ne; ldrb [#0x2d78]; tbz #1
            tex = m.q(s2 + 0x10);                                  // ldr x8, [x9, #0x10]
            row = m.b(kFormatRows + 21ull * m.b(tex + 0xb8) + 0xa);
            const bool arr = m.b(m.q(e + 0x1a8) + 0x472) & 1;      // ldr x10, [x20, #0x1a8]; ldrb w10, [x10, #0x472]
            if (row == 1) {                                        // cmp w10, #1; b.ne
                const uint32_t first = arr ? m.w32(s2 + 0x130) * 6 : 0u;   // ldr w9, [x9, #0x130]; *3; lsl #1
                h.cube_clear_array(m.q(m.q(m.q(kGotClearObject)) + 0x18), tex, m.b(tex + 0x49), first);   // bl f_8353c990
            } else {
                h.cube_clear(tex, arr ? m.w32(s2 + 0x130) : 0u);   // bl f_8353ed30 (tex, holder, w2, {0, 0, 0, 1.0})
            }
        }
    }
    if (m.w32(e + 0x190) != m.w32(e + 0x18c)) {                    // ldr w8 / w9; cmp; b.eq (0x8025e778)
        const uint64_t p = m.q(e + 0x1a8);
        m.w<uint8_t>(e + 0xa, (uint8_t)(m.w32(p + 0x470) >> 17 & 1));   // ubfx w10, w10, #0x11, #1; strb [x20, #0xa]
        m.w<uint32_t>(e + 0x8c, m.w32(m.q(kGotViewportMode)));     // str w11, [x20, #0x8c]
        m.w<uint32_t>(e + 0x98, m.w32(e + 0x184)), m.w<uint32_t>(e + 0x9c, m.w32(e + 0x188));   // stp s0, s1, [x20, #0x98]
        m.w<uint64_t>(e + 0xb4, 0);                                // stur xzr, [x20, #0xb4]
        m.w<uint8_t>(e + 0xb, 2);                                  // strb w10 (2), [x20, #0xb]
        m.w<uint64_t>(e + 0xa0, 0x3f3504f33fc90fdbull), m.w<uint64_t>(e + 0xa8, 0x3f8000003f3504f3ull);   // stp x10, x11, [x20, #0xa0]
        m.w<uint16_t>(e + 8, 0x101);                               // strh w12, [x20, #8]
        m.w<uint32_t>(e + 0xb0, 0x3f800000u);                      // str w10, [x20, #0xb0]
        m.w<uint32_t>(e + 0x90, m.w32(m.q(kGotScale))), m.w<uint32_t>(e + 0x94, m.w32(m.q(kGotOffset)));   // stp s2, s3, [x20, #0x90]
        const uint64_t bt = kFaceBasis + (uint64_t)m.w32(e + 0x18c) * 0x24;   // umaddl x9, w9, w10 (0x24), x11
        float b[9];
        std::memcpy(b, m.p(bt, 0x24), 0x24);
        const float ex = m.f(e + 0x178), ey = m.f(e + 0x17c), ez = m.f(e + 0x180);   // ldp s17, s18, [x22, #0xb8]; ldr s20, [#0xc0]
        float rows[3][4];
        for (int k = 0; k < 3; k++) {                              // 0x8025e840..0x8025e888
            float t = fmul(b[3 * k + 1], ey);                      // fmul s19, s1, s18
            t = fmadd(b[3 * k + 0], ex, t);                        // fmadd s19, s0, s17, s19
            t = fnmadd(b[3 * k + 2], ez, t);                       // fnmadd s19, s2, s20, s19
            rows[k][0] = b[3 * k], rows[k][1] = b[3 * k + 1], rows[k][2] = b[3 * k + 2], rows[k][3] = t;
        }
        std::memcpy(m.p(e + 0xf8, 0x30), rows, 0x30);              // stur q0, [x22, #0x38]; stp q3, q6, [x8 (E+0x108)]
        const uint64_t cam = e + 0xc0;
        h.camera_update(cam, m.q(m.q(cam) + 0x20));                // ldr x9, [x22, #0xc0]!; ldr x8, [x9, #0x20]; blr x8 (x0 cam, x1 cam + 8)
        m.w<uint32_t>(e + 0x190, m.w32(e + 0x18c));                // ldr w8, [x22, #0xcc]; str w8, [x22, #0xd0]
    }
    const uint64_t t = m.q(m.q(e + 0x150) + 0x10);                 // ldr x8, [x20, #0x150]; ldr x22, [x8, #0x10]
    h.depth_alloc(t, m.w32(m.q(e + 0x1a8) + 0x470) & 1);           // and w2, w8, #1; bl pass_cubemap_depth_alloc (w3 1)
    if (m.q(e + 0x170) == 0 && (m.b(m.q(e + 0x1a8) + 0x472) & 1))  // ldr x8, [x20, #0x170]; cbnz; ldrb [#0x472]; tbnz #0
        h.cube_face_array(t, m.w32(m.q(e + 0x160) + 0x130), m.w32(e + 0x18c), a2);   // bl f_8353e930
    else
        h.cube_face(t, m.w32(e + 0x18c), a2);                      // bl pass_env_cubemap_face
    // E's viewport E+0x128: the bounds by w[E+0x140] (0x8025e8ec..0x8025e92c, 0x8025ea04..0x8025ea54)
    const uint64_t t2 = m.q(m.q(e + 0x150) + 0x10);                // ldr x8, [x20, #0x150]; ldr x9, [x8, #0x10]
    const uint32_t mode = m.w32(e + 0x140);                        // ldr w10, [x20, #0x140]
    const float zero = 0.0f;
    bool set = true;
    float s1, s0, s3;
    if (mode == 0 || mode - 3u <= 2u) {                            // cbnz w10; sub w10, #3; cmp #2; b.ls
        s1 = m.f(t2 + 0x3c0), s0 = m.f(t2 + 0x3c4);                // ldr s1, [x9, #0x3c0]; ldr s0, [x9, #0x3c4]
        s3 = s1 > 0.0f ? zero : s1;                                // fcsel s3, s2, s1, gt
        s1 = s1 > 0.0f ? s1 : zero;                                // fcsel s1, s1, s2, gt
    } else if (mode - 1u < 2u) {                                   // sub w11, w10, #1; cmp #2; b.hs
        s1 = m.f(t2 + 0x3c4), s0 = m.f(t2 + 0x3c0);                // ldr s1, [x9, #0x3c4]; ldr s0, [x9, #0x3c0]
        s3 = s1 > 0.0f ? zero : s1;                                // fcsel s3, s2, s1, gt
        s1 = fmaxnm(s1, zero);                                     // fmaxnm s1, s1, s2
    } else {
        set = false;                                               // b 0x8025e92c
    }
    if (set) {
        m.w<float>(e + 0x130, s3), m.w<float>(e + 0x138, s1);      // str s3, [x20, #0x130]; str s1, [x20, #0x138]
        if (!(s0 > 0.0f)) m.w<float>(e + 0x134, s0), m.w<uint32_t>(e + 0x13c, 0);   // fcmp s0, #0; b.le (unordered: le)
        else m.w<uint32_t>(e + 0x134, 0), m.w<float>(e + 0x13c, s0);
    }
    h.viewport_scissor(e + 0x128, m.q(m.q(e + 0x150) + 0x10) + 0x3b8);   // bl draw_viewport_scissor (E+0x128, holder, T+0x3b8)
}

void bake_lights_draw(GuestMemory& gm, float ratio, uint64_t src, const float pm[4][4], const float view[3][4], int32_t& cache,
                      EnvCubeHooks& h) {
    const Mem m{gm};
    EnvCubeDrawState st;                                           // bl f_802a2bf0 (sp+0x2c)
    st.w04_or = 1;                                                 // orr w8, w8, #1; str [sp, #0x30]
    st.h00 = 1;                                                    // strh w8 (1), [sp, #0x2c]
    const float depth_term = pm[3][2] < -0.5f ? pm[2][3] : pm[2][2];   // fcmp s0 ([x21+0x38]), s1 (-0.5); csel mi (0x2c, 0x28)
    st.b64 = depth_term > 0.0f ? 7 : 4;                            // fcmp s0, #0; b.gt (7), 4; strb [sp, #0x90]
    st.b65 = 0;                                                    // strb wzr, [sp, #0x91]
    uint64_t last = 0;                                             // mov x24, xzr
    for (uint32_t k = 0; k < 8; k++) {                             // x8 = 0x50 k; cmp #0x280
        const uint64_t slot = src + 0x2af0 + 0x50ull * k;
        if (m.b(slot) != 1) continue;                              // ldrb w11, [x9, x8]; cmp #1; b.eq
        const uint64_t light = m.q(slot + 0x10);                   // ldr x8, [x25, #0x2b00]
        if (!light) continue;                                      // cbz x8 (0x80289364: x24 kept)
        if ((uint32_t)cache != m.w32(slot + 0x48)) {               // ldr w9, [x19]; ldr w8, [x25, #0x2b38]; cmp; b.eq
            cache = (int32_t)m.w32(slot + 0x48);                   // str w8, [x19]
            const uint64_t mode = m.q(slot + 0x48);                // ldr x8, [x25, #0x2b38]
            if (mode == 0) st.blend = true, st.blend_value = 2;    // cbz: w8 2
            else if (mode == 1) st.blend = true, st.blend_value = 6;   // cmp #1; b.ne: w8 6
            h.draw_state(st);                                      // strb w8 [sp, #0x56] / [#0x57]; strh 0x505 [#0x54]; bl draw_state_blend
        }
        const uint64_t set = m.q(m.q(m.q(m.q(m.q(kGotPrograms)) + 0x10) + 0x3b0) + 8);   // [[[[g_84caa4a8]]+0x10]+0x3b0]+8
        const uint64_t variant = m.q(slot + 0x20);                 // ldr x8, [x26, #0x2b10]
        const uint64_t prog = m.q(set + (variant == 0 ? 0x10 : 0x20));   // csel x8, x10 (0x10), x8 (0x20), eq; ldr x24, [x9, x8]
        if (last != prog) {                                        // cmp x8, x24; b.eq
            h.program_bind(prog);                                  // bl shader_program_bind
            h.bind_matrix44(prog, pm);                             // bl f_831e2d10 (P, holder, 0, x21)
            h.bind_matrix34(prog, view);                           // bl f_834c3b40 (P, holder, 1, x20)
            h.bind_float(prog, 3, f32_bits(ratio));                // fmov s0, s8; bl f_831e2b50 (.., 3)
            const uint64_t va = m.q(m.q(kGotVa)) + 0xd28;          // ldr x27, [x8]; add x0, x27, #0xd28
            h.vertex_array(va);                                    // bl f_809f1180; bl agl_vertex_array_buffers_bind
            last = prog;                                           // stur x24, [x29, #-8]
        }
        const float r = m.f(slot + 0x40);                          // ldr s3, [x26, #0x2b30]
        const uint64_t pos = m.q(light + 8);                       // ldr x8, [x8, #8] (0x80289464)
        const float px = m.f(pos), py = m.f(pos + 4), pz = m.f(pos + 8);   // ldp s0, s1, [x8]; ldr s2, [x8, #8]
        const uint32_t v[4] = {f32_bits(fnmul(px, r)), f32_bits(fnmul(py, r)), f32_bits(fnmul(pz, r)), 0x3f800000u};   // fnmul; w8 1.0
        h.bind_vec4(last, v);                                      // bl shader_uniform_block_bind (P, holder, 2, sp+0x1c)
        h.bind_float(last, 4, m.w32(slot + 0x2c));                 // ldr s0, [x26, #0x2b1c]; bl f_831e2b50 (.., 4)
        h.bind_block(last, slot + 0x30);                           // add x3, x8 (L + 0x2b20), x9 (0x50 k); bl f_831f4600 (.., 5, x3)
        h.bind_float(last, 6, m.w32(slot + 0x28));                 // ldr s0, [x26, #0x2b18]; bl f_831e2b50 (.., 6)
        uint64_t desc;
        if (variant == 0) {                                        // ldr x8, [x26, #0x2b10]; cbnz
            desc = m.q(m.q(kLightDesc) + 0x40);                    // ldr x8, [&g_84ea1ba8]; ldr x24, [x8, #0x40]
        } else {
            h.bind_flag(last, m.b(m.q(variant + 8) + 0xf0) & 1);   // ldr x8, [x8, #8]; ldrb w8, [x8, #0xf0]; and w3, #1; bl f_83540a00 (.., 7)
            desc = m.q(m.q(slot + 0x20) + 8);                      // ldr x8, [x26, #0x2b10]; ldr x24, [x8, #8]
        }
        h.program_lock(last);                                      // bl f_80654cc0 (P+0x14, P)
        const int32_t tslot = m.r<int32_t>(m.q(last + 0x70));      // ldr x8, [x25, #0x70]; ldr w25, [x8]
        if (tslot != -1) h.texture_bind(desc, (uint32_t)tslot);    // cmn w25, #1; f_834c1070; f_80298a70
        h.program_flush(last);                                     // bl f_809f1170
        const uint64_t ps = m.q(m.q(kGotPs));                      // ldr x8, [x8, #0xc30]; ldr x8, [x8]
        h.mesh_draw(ps + 0x1f0, m.w32(ps + 0x1fc));                // ldr w2, [x8, #0x1fc]; add x0, x8, #0x1f0; bl agl_index_mesh_draw (w3 1)
    }
}

}  // namespace hr::port::render
