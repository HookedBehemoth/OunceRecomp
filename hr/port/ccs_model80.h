// Verified against 0x8009fa10 .. 0x8009fffc, 0x800a2740 .. 0x800a2750, 0x800a2ba4 .. 0x800a2ba8, 0x800a2c3c .. 0x800a2c44, 0x800a2cb0 .. 0x800a2d90, 0x800a2f28 .. 0x800a2f2c, 0x800a2f68 .. 0x800a3284 (F's blocks), 0x800a34c4 .. 0x800a34c8, 0x800a3714 .. 0x800a3734, 0x800a3c6c .. 0x800a3c80 by line on 2026-11-27: 0 deviations fixed
//   x9 at 0x8009fffc (C): every path into 0x8009fff8 carries x9 = [sp+0xe8]; it is reloaded at 0x8009fafc,
//   0x8009ffcc, 0x8009fdfc, 0x800a2740, 0x800a2d8c, 0x800a3118, 0x800a3134, 0x800a372c, and the blocks after those
//   loads (0x8009fb00..0x8009fb24, 0x800a2f28, 0x8009ffd0..0x8009fff8) write only w8 / x0 / x20 / w23. With E1's
//   exits (all reload x9 = [sp+0xe8]) and h2a == 0 (0x8009fa18, no write), E2 always sees x9 = [sp+0xe8].
// cull_cpu_shapes (0x8009bb80), region F: the model manager's shadow-list submit, the [model+0x80] object's vfunc
// +0x10 inlined. 0x8009fa10..0x8009fa88 (the gates), 0x8009fa8c..0x8009fff8 (the inlined body) with its out-of-line
// blocks 0x800a2740..0x800a2750, 0x800a2ba4..0x800a2ba8, 0x800a2c3c..0x800a2c44, 0x800a2cb0..0x800a2d90,
// 0x800a2f28..0x800a2f2c, 0x800a2f68..0x800a3284 (but 0x800a2f30..0x800a2f64, 0x800a3170..0x800a31e4, 0x800a3210..
// 0x800a321c, 0x800a323c..0x800a3264: other regions'), 0x800a34c4..0x800a34c8, 0x800a3714..0x800a3734,
// 0x800a3c6c..0x800a3c80. The out-of-line function is f_8051a9a0 (428 instructions, the vtable slot 0x84bab518 and
// g_84ca9eb0 hold it); the inlined copy reads the scene through g_84c9e740, f_8051a9a0 through g_84e5e258 (C).
//
// What it decides (C unless marked):
//   - The object [model+0x80] is the model manager's second base (vtable 0x84bab508 with offset-to-top -8; the manager
//     is [[g_84c9e740]+0x1e0], model_mgr_ctor 0x80eed9f0) (C for the vtable, I for the object's identity). When its
//     vfunc +0x10 is the image's (g_84ca9eb0 = 0x8051a9a0) the code is inlined, else called (hook).
//   - sb, the local depth shadow (LocalDepthShadow, local_depth_shadow_ctor 0x80d05a10): [scene+0xcc0] when P+0x8b
//     bit 3, else [scene+0xba8]; P = [[model+0x78]+0x18]. Used only when set and b[sb+0xc0c] bit 0.
//   - h[[model+0x38]+0x2a] (the OR of the materials' h+0xe) selects the lists:
//     bit 0: f_8051b050([scene+0xb90], model) first (hook; writes P+0x2c);
//     bit 1 (b[sb+0xbfc] bit 0 and b[sb+0xbfd] bit 0 clear): the local light P+0x28 (slot [sb+0xa90] + 0x20·i, light
//       L = [slot+0x10]) when L+0x5f8 has bit 1 and not bits 4 / 9, L's box (L+0x680..+0x694) meets the camera
//       [sb+0xb00] (its AABB +0x250..+0x264 and six planes +0x1f0..+0x24f), f_8051b130([sb+0xb08], the box) bit 0,
//       L+0x7c0 != 0 and L+0x7c8 != 0: every shape whose material has bit 1 takes a record of the pool [sb+0xb40]
//       (counter sb+0xb48, < 0x2000) with +0xc = the sub-index P+0x28 − d·(P+0x28 / d), d = g_83ca34e0[sb+0xc60],
//       +0xe bits 6..9 = b[[model+0x40]+0x64], into the list [[sb+0xb18] + 0x10·(P+0x28 / d) + 8]. L+0x5f8 bits 5 / 6
//       take the sign of P+0x2c (when P+0x8a bit 0); with a record (and P+0x2c not 0 / NaN when P+0x8a bit 0), L+0x5f8
//       bit 2 is set and the slot goes once to sb's light list [sb+0xc48]; the result is 1.
//     bit 2 (P+0x8b bit 6 clear): f_80521420 when b[sb+0xbfc] bit 0 or b[sb+0xbfd] != 0 (the whole byte); else
//       f_80b96390 when (b[sb+0xbfe] == 1 ? b[sb+0xbff] : 1) has bit 0 clear and P+0x8c bit 0: the material bit 2
//       shapes into sb's casters' list (hr/port/lds_casters_add.h). With bit 1 set too, bit 2 runs after bit 1.
//     bit 3 ([scene+0xc18] set): every shape, no material test, into [scene+0xc18]'s list (+0xc = P+0x30); result 1.
//     bit 5 ([scene+0xb08] set): f_8051a860 (hr/port/scene_b08_shapes_add.h).
//   - The result w23 is ORed into w22 at 0x8009fff8; bit 0 of w22 runs region G (0x800a1c60: vfunc +0x2a8, the block
//     writes) at 0x8009fa2c. So a model in any of these lists has its blocks written even when no view drew it.
//
// Callers: cull_cpu_shapes only (this is a piece of it); the region before (E1, 0x8009f9f8..0x8009fdf8) hands w22
// (0, 1 from the env cube cull's shape loop at 0x8009fdec / 0x800a34d8, or vfunc +0x258's w0) and falls in at
// 0x8009fa10. After: 0x8009fffc reads
// w[model+0xc] (the views' result) -> 0x800a0004 (E2's shape loop) or 0x8009fa28 (-> G when w22 bit 0, else the end
// 0x8009fa30).
//
// Fields read (owner):
//   model: [model]+0x1f0 (the shape getter's address), +0x24 h, +0x30 q, +0x38 q → +8 q (materials: +0xe h, +0x10 b),
//     +0x2a h; +0x40 q → +0x64 b; +0x78 q → +0x18 q (P); +0x80 q → [obj]+0x10; +0x158 q (port: the model unit)
//   shape: +8 q → +0x38 q → +8 q; +0x1a h, +0x1e h (port)
//   P: +0x28 w, +0x2c f, +0x30 w, +0x88 w (b+0x8a, b+0x8b), +0x8c w (game logic / file; U: the writers of +0x28, +0x30)
//   scene [[g_84c9e740]+0x1e8]: +0xb08 q, +0xb90 q, +0xba8 q, +0xc18 q (→ +0x4c w, +0x50 q, +0x58 q), +0xcc0 q (game
//     logic)
//   sb: +0xa88 w, +0xa90 q, +0xb00 q (→ +0x1f0..+0x267 f), +0xb08 q, +0xb10 w, +0xb18 q, +0xb40 q, +0xb48 w,
//     +0xbfc..+0xbff b, +0xc0c b, +0xc40 w, +0xc44 w, +0xc48 q, +0xc60 w (game logic: the local depth shadow's frame)
//   L: +0x5f8 w, +0x680..+0x694 f, +0x7c0 f, +0x7c8 f (game logic: the light)
//   globals: g_84ca9eb0 (0x8051a9a0), g_84ca3100 (0x80517340, model_shape_item_get), g_83ca34e0 (an int table;
//     the image shows 0xfa, 0x10, 0x5460, 0x11940 at +0..+0xc, U: what it holds at run time and what it is)
//
// Hand code (hr/, read only): none of this region is in hr/. hr/model.cpp + hr/renderer.cpp draw the static depth
// shadow's casters from the render infos (Draw::static_caster) for every model, without sb's mode bytes
// (+0xbfc..+0xbff), P+0x8b bits 3 / 6, P+0x8c bit 0, the 0x2000 record limit or the model list [sb+0xb38]. There are
// no local light shadow lists (material bit 1, the light's box tests, L+0x5f8 bits 2 / 5 / 6, the sub-index +0xc),
// no [scene+0xc18] list (bit 3) and no [scene+0xb08] list (bit 5). hr writes every drawn model's blocks; the game
// gates region G on w22 bit 0, which this region can set for a model no view took.
#pragma once

#include <cstdint>

#include "port/ccs_model80_types.h"

namespace hr::port {

/// The globals and the scene region F reads (game logic / the image)
struct CcsModel80Env {
    CcsScene* scene = nullptr;            // [[g_84c9e740]+0x1e8]
    uint64_t g_84ca9eb0 = 0x8051a9a0;     // the image's vfunc +0x10 (f_8051a9a0)
    uint64_t g_84ca3100 = 0x80517340;     // the image's shape getter (model_shape_item_get)
    const int32_t* g_83ca34e0 = nullptr;  // the divisor table, indexed by w[sb+0xc60] (U)
};

/// HOOK [[obj]+0x10](obj, model) when it is not g_84ca9eb0 (0x800a3720..0x800a3730, blr): a derived manager's
/// submit; returns w0 (ORed into w22). Not seen in the image (I: only the manager's vtable holds the slot).
uint32_t hook_model80_vf10(const CcsModel80& obj, const CcsM80Model& model);

/// HOOK f_8051b050 0x8051b050 (53 instructions; calls f_80519840, f_831ef790): (O = [scene+0xb90], model). Reads
/// P+0x88 bits 6, 15, 16 and O+0xc / O+0x10 floats; writes P+0x2c (±O+0xc, or 0 when bit 16 is clear and P+0x2c was
/// not 0). Not ported: its two callees are unknown. Called at 0x8009faa4 / 0x800a2c40, before P+0x2c is read.
void hook_scene_b90_model_update(void* o, const CcsM80Model& model);

/// HOOK f_8051b130 0x8051b130 (219 instructions; calls f_834bcf00): the occluder O's test of the world box (min x, y,
/// z, max x, y, z) in s0..s5. Returns w0 (Ghidra: `u7 != 1`); bit 0 clear makes region F skip the light (0x8009ffa8).
/// The box form of cull_occluder_sphere_test (hr/port/cull_occluder.h: the same O fields +0x5c0..+0x6df) (I).
uint32_t hook_occluder_aabb_test(const Occluder& o, float minx, float miny, float minz, float maxx, float maxy,
                                 float maxz);

/// Region F, 0x8009fa10..0x8009fff8: returns w23 (the caller ORs it into w22 at 0x8009fff8; the paths that skip the
/// OR, h2a == 0 at 0x8009fa18 and [model+0x80] null at 0x8009fa70, return 0). [model+0x78] must be set (C: a null one
/// faults at 0x8009fab8).
uint32_t ccs_model_mgr_submit(const CcsM80Model& model, const CcsModel80Env& env);

}  // namespace hr::port
