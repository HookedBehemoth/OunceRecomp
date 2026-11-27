// Verified against 0x835c21b0 .. 0x835c236c, 0x835c2370 .. 0x835c2540, 0x835c2550 .. 0x835c2668 by line on 2026-11-27: 0 deviations fixed
// The cascade bits of a view record: which shadow cascades the model's box or sphere is in.
//
//   f_835c2370  0x835c2370..0x835c2540  cull_cascade_mask_box(s, R, K, box, a4)     (117 instructions)
//   f_835c21b0  0x835c21b0..0x835c2370  cull_cascade_mask_sphere(s, R, K, sph, a4)  (112 instructions)
//   f_835c2550  0x835c2550..0x835c266c  cull_cascade_mask_instance(s, R, K, sph)     (69 instructions)
//
// Both: nothing unless b[R+0x1b] bit 6. S = [K+0x280] + 0x15d0·(h[V] < w[K+0x278] ? h[V] : 0); the skip mask
// M = b[m38+0x2c] ^ 0xff; for i < w[S+0x250]: bit (1 << i) & 0xff not in M and s <= f[K+0x2a8 + 8i] (b.ls) adds it to M.
// Then the member function pointer at S+0x1c0 (box) / S+0x1d0 (sphere) (ptr, adj; this = S + (adj >> 1); adj bit 0:
// virtual, the slot [[this] + ptr]): when it is the default (0x83565d60 / 0x83565e40) the code inlines it, else it is
// called as fn(this, box | sphere, a4, M). The default: for each cascade c < w[this+0x250] whose bit (1 << c) is not in
// M, the cascade's planes E = [this+0x390] + 0x628·(c < w[this+0x388] ? c : 0), k = w[E+0x490] planes at E+0x494 + 0x10j
// (j >= 24 reads plane 0): the cascade's bit is set unless some plane has the box outside / the sphere outside. Result:
// R+0x10 = (R+0x10 & ~0x1e0) | (bits & 0xff) << 5.
//   box (C): a plane (nx, ny, nz, d) has the box outside when nx·sx + ny·sy + nz·sz > d, s the corner lo where the
//     normal component > 0, else hi (fmul y, fmadd x, fmadd z; b.gt); s (s0) is 1.0 from every caller.
//   sphere (C): none set when w[this+0x250] < 1 or r <= 0 (b.ls); a plane has the sphere outside when
//     r < nx·x + ny·y + nz·z - d (fmul y, fmadd x, fmadd z, fsub; b.mi); s (s0) is the view record's screen size R+0x28.
//
// f_835c2550 (C), the per-view instance cull's (index bit 3): no member pointer, the cascades of S itself; none set
// when w[S+0x250] < 1 or r <= 0 (b.ls); cascade c (bit 1 << c, 32 bits) is tested only when its bit is in b[m38+0x2c]
// and f[K+0x2a8 + 8c] < s (b.pl skips: >= or unordered), with the planes of [S+0x390] and the sphere test above; s is
// the instance record's screen size rec+0xc. (f_835c21b0 tests c when the bit is in b[m38+0x2c] and not
// s <= f[K+0x2a8 + 8c]: the two differ for an unordered compare only.)
//
// Callers: the model view loop's template instances with index bit 3 and not bit 5 (ccs_model_views.cpp): the box one
// for the instance set's box (when lo <= hi on each axis), the sphere one for the model's sphere after f_835c1d10.
//
// Fields read (owner):
//   R+0 → h+0 (the view index), R+8 → b+0x2c, b[R+0x1b] bit 6, R+0x10 (written)          port (ccs_model_views)
//   K = calc context + 0xae0: w+0x278, q+0x280 (records 0x15d0 bytes), f+0x2a8 + 8i        game logic (U: the shadow setup)
//   S+0x1c0 / +0x1c8, S+0x1d0 / +0x1d8 (member pointers), S+0x250 w                          game logic (U)
//   this+0x250 w, +0x388 w, +0x390 q (entries 0x628: w+0x490, planes from +0x494)           game logic (U)
#pragma once

#include <cstdint>

#include "port/ccs_types.h"

namespace hr::port {

/// A cascade's planes (0x628 bytes each in the engine)
struct CcsCascadePlanes {
    uint32_t w490 = 0;                 // the plane count k
    const float (*p494)[4] = nullptr;  // E+0x494: the planes (nx, ny, nz, d); index 0..23 (j >= 24 reads plane 0)
};

/// The cascade set S (0x15d0 bytes each, one per view; also the object `this` a member pointer adjusts to)
struct CcsCascadeSet {
    uint64_t q1c0 = 0;                         // the box test's member pointer: the function or the vtable offset
    int64_t q1c8 = 0;                          // its adjustment (this = S + (adj >> 1); bit 0: virtual)
    uint64_t q1d0 = 0;                         // the sphere test's
    int64_t q1d8 = 0;
    const CcsCascadeSet* this1c8 = nullptr;    // S + (q1c8 >> 1) (S itself when the adjustment is 0 or 1)
    const CcsCascadeSet* this1d8 = nullptr;    // S + (q1d8 >> 1)
    uint32_t w250 = 0;                         // the cascade count
    uint32_t w388 = 0;                         // the planes' count (an index at or past it reads entry 0)
    const CcsCascadePlanes* q390 = nullptr;
};

/// K = the calc context + 0xae0
struct CcsCascadeCtx {
    uint32_t w278 = 0;                         // the view count of q280 (a view at or past it uses set 0)
    const CcsCascadeSet* q280 = nullptr;
    const float* f2a8 = nullptr;               // K+0x2a8 + 8i: the cascade's limit (one float every 8 bytes: f2a8[2i])
};

/// HOOK (virtual): [[self] + slot], the vtable entry a member pointer with adjustment bit 0 names
uint64_t hook_ccs_vtable_slot(const CcsCascadeSet* self, uint64_t slot);

/// HOOK: a non-default cascade test fn(self, x1 = the box (lo, hi) or the sphere, w2 = a4, w3 = M) → the bits (w0)
uint32_t hook_ccs_cascade_call(uint64_t fn, const CcsCascadeSet* self, const float* shape, uint32_t a4, uint32_t mask);

/// f_835c2370: box = (lo x, y, z, hi x, y, z), s = 1.0 from its callers
void cull_cascade_mask_box(float s, CcsViewRecord& r, const CcsCascadeCtx& k, const float box[6], uint32_t a4);

/// f_835c21b0: sph = (x, y, z, r), s = the screen size R+0x28
void cull_cascade_mask_sphere(float s, CcsViewRecord& r, const CcsCascadeCtx& k, const float sph[4], uint32_t a4);

/// f_835c2550: sph = the instance's sphere (x, y, z, r), s = its record's screen size
void cull_cascade_mask_instance(float s, CcsViewRecord& r, const CcsCascadeCtx& k, const float sph[4]);

}  // namespace hr::port
