// Verified against 0x836225e0 .. 0x83622778 by line on 2026-11-27: 1 deviation fixed, 1 listed
//   cascade_box_test: the view's shadow index is signed (smaddl): qd60[(int32_t)c].
//   Bitwise against the image's code under qemu-aarch64 (300000 cases, the default class function direct and through
//   the vtable, plane counts −2..27, NaN / inf boxes and planes): work/re-scratch/p2/verify/ccs_shapes/.
//   Listed: fd88 holds 16 entries; the engine reads f[A+0x2a8 + 8k] for every k < w[F+0x250] (U: the bound).
// The per-cascade box test: cascade_box_test(A, t, view, box, a3, mask), 0x836225e0..0x83622778 (102 instructions).
// docs/graphics/shadows.md "Recipe: the per-cascade CPU cull", step 4 (the multi-part branch), is the prose.
//
// A is the calc context + 0xae0 (cull_cpu_shapes passes x4 + 0xae0), so A+0x278 / +0x280 / +0x2a8 are the context's
// +0xd58 / +0xd60 / +0xd88. F = [A+0x280] + 0x15d0·(view < w[A+0x278] ? view : 0) is the view's shadow.
//   1. skip = 0xff & ~mask; for k < w[F+0x250]: a cascade not skipped whose f[A+0x2a8 + 8k] >= t (fcmp t, f; b.ls:
//      t <= f, ordered) is skipped.
//   2. The class function: obj = F + (q[F+0x1c8] >> 1) (asr), fn = q[F+0x1c0], or [[obj] + fn] when q[F+0x1c8] bit 0
//      is set. When fn is not 0x83565d60 (adr, a code address), the result is fn(obj, box, a3, skip) (a hook).
//   3. Otherwise for each cascade k < w[obj+0x250] not in skip: R = [obj+0x390] + 0x628·(k < w[obj+0x388] ? k : 0);
//      with w[R+0x490] < 1 planes the bit is set; else plane j (R+0x494 + 0x10·(j < 24 ? j : 0): nx, ny, nz, d) takes
//      the box's n-vertex (min where n > 0 (fcsel gt: unordered takes the max), else max) and the box is outside when
//      fma(nz, z, fma(nx, x, ny·y)) > d. The result is the OR of the cascade bits (1 << k) not outside.
//
// Callers: cull_cpu_shapes 0x800a36b0 (the multi-part branch, t = 1.0, a3 = cull_cpu_shapes' w5, mask = the variant
// byte's cascades; hr/port/ccs_shapes.cpp), terrain_views_update 0x8079d830.
//
// Fields read (owner: the sun shadow's per-view record F, sun_shadow_cascade_setup 0x80733120 and
// cascade_planes_build 0x80731c40 write the planes; game logic, U for the class-function words): A+0x278, A+0x280,
// A+0x2a8 + 8k; F+0x1c0, F+0x1c8, F+0x250 (signed), F+0x388, F+0x390; R+0x490 (signed), R+0x494. The box (24 bytes):
// min (x, y, z) at +0, max at +0xc.
#pragma once

#include <cstdint>

namespace hr::port {

/// A cascade record R ([F+0x390] + 0x628·k)
struct CcsCascadeRecord {
    int32_t w490 = 0;                   // the plane count
    float f494[24][4] = {};             // the planes (nx, ny, nz, d)
};

/// F, the view's sun shadow ([ctx+0xd60] + 0x15d0·view; game logic: sun_shadow_cascade_setup)
struct CcsShadow {
    uint64_t q1c0 = 0;                  // cascade_box_test's class function (a pointer to member: the code address, or
                                        // the vtable offset with q1c8 bit 0)
    int64_t q1c8 = 0;                   // its this adjustment << 1 | virtual
    uint64_t q1d0 = 0;                  // the sphere test's class function (cull_cpu_shapes 0x800a05b4)
    int64_t q1d8 = 0;
    const CcsShadow* adj1c8 = nullptr;  // F + (q1c8 >> 1): the object the function runs on (nullptr: F itself)
    const CcsShadow* adj1d8 = nullptr;  // F + (q1d8 >> 1)
    uint64_t vt1c0 = 0;                 // [[adj1c8] + q1c0]: read when q1c8 bit 0 is set
    uint64_t vt1d0 = 0;                 // [[adj1d8] + q1d0]: read when q1d8 bit 0 is set
    int32_t w250 = 0;                   // the cascade count
    int32_t w2b0 = 0;                   // 2: the multi-part branch is not taken (cull_cpu_shapes 0x800a04e4)
    uint32_t w388 = 0;                  // the record count
    const CcsCascadeRecord* q390 = nullptr;
};

/// A = ctx + 0xae0 (the reads, by their context offsets)
struct CcsShadowSet {
    uint32_t wd58 = 0;                  // A+0x278: the shadow count
    const CcsShadow* qd60 = nullptr;    // A+0x280: the shadows (0x15d0 bytes each)
    float fd88[16] = {};                // A+0x2a8 + 8k: f[ctx+0xd88 + 8k] (fd88[k]; U: the meaning, the bound on k)
};

/// The class function resolution of a pointer to member (fn, adj) on F: the code address and the object
uint64_t ccs_shadow_class_fn(const CcsShadow& f, uint64_t fn, int64_t adj, const CcsShadow* adjusted, uint64_t vt,
                             const CcsShadow*& obj);

/// HOOK the class function [F+0x1c0] when it is not 0x83565d60: (obj, box, a3, skip) -> the cascade bits
uint32_t hook_cascade_box_fn(uint64_t fn, const CcsShadow& obj, const float box[6], uint32_t a3, uint32_t skip);

/// cascade_box_test
uint32_t cascade_box_test(const CcsShadowSet& a, float t, uint32_t view, const float box[6], uint32_t a3, uint32_t mask);

}  // namespace hr::port
