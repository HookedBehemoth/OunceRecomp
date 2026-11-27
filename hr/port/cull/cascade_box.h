// Verified against 0x836225e0 .. 0x83622778 by line on 2026-11-27: 1 deviation fixed, 1 listed (on the literal form,
//   hr/port/cascade_box_test.{h,cpp}; this file is its readability pass, object code identical:
//   work/handover/tools/port_neutral.py)
//   cascade_box_test: the view's shadow index is signed (smaddl): shadows[(int32_t)c].
//   Bitwise against the image's code under qemu-aarch64 (300000 cases, the default class function direct and through
//   the vtable, plane counts -2..27, NaN / inf boxes and planes): work/re-scratch/p2/verify/ccs_shapes/.
//   Listed: cascade_skip_limit holds 16 entries; the engine reads f[A+0x2a8 + 8k] for every k < w[F+0x250] (the bound
//   is not known).
//
// Translation unit: 0x836225e0..0x83622778, one function with no ported neighbour (the next, cull_instances_view
// 0x8363c470, lies 175 functions away). Likely original unit (I): the sun shadow's cascade culling class.
//
// The per-cascade box test, cascade_box_test(A, t, view, box, a3, mask) (102 instructions): which shadow cascades of
// the view's sun shadow an AABB is in. docs/graphics/shadows.md "Recipe: the per-cascade CPU cull", step 4 (the
// multi-part branch), is the prose. Callers: cull_cpu_shapes 0x800a36b0 (the multi-part branch, t = 1.0, a3 =
// cull_cpu_shapes' w5, mask = the variant byte's cascades), terrain_views_update 0x8079d830.
//
// The shadow F's box test is a C++ pointer to member (F+0x1c0 the function or vtable offset, F+0x1c8 the this
// adjustment << 1 | virtual); the code inlines the default 0x83565d60 and calls any other through a hook. The same
// engine objects appear as CascadeSet / CascadeContext in cull/model_sphere.h with a different host layout (the
// planes there by pointer): the two ports were written against their own readers and are kept apart so that each
// stays object-code identical.
#pragma once

#include <cstdint>

namespace hr::port::cull {

/// A cascade's planes R ([F+0x390] + 0x628·k)
struct ShadowCascadePlanes {
    int32_t plane_count = 0;            // +0x490
    float planes[24][4] = {};           // +0x494 + 0x10·j: (nx, ny, nz, d)
};

/// F, the view's sun shadow ([ctx+0xd60] + 0x15d0·view; game logic: sun_shadow_cascade_setup 0x80733120 and
/// cascade_planes_build 0x80731c40 write the planes; the pointer-to-member words' writer is unknown)
struct SunShadow {
    uint64_t box_test_fn = 0;           // +0x1c0: cascade_box_test's class function (the code address, or the vtable
                                        // offset with box_test_adj bit 0)
    int64_t box_test_adj = 0;           // +0x1c8: the this adjustment << 1 | virtual
    uint64_t sphere_test_fn = 0;        // +0x1d0: the sphere test's class function (cull_cpu_shapes 0x800a05b4)
    int64_t sphere_test_adj = 0;        // +0x1d8
    const SunShadow* box_test_this = nullptr;      // F + (box_test_adj >> 1): the object the function runs on (nullptr: F)
    const SunShadow* sphere_test_this = nullptr;   // F + (sphere_test_adj >> 1)
    uint64_t box_test_vfn = 0;          // [[box_test_this] + box_test_fn]: read when box_test_adj bit 0 is set
    uint64_t sphere_test_vfn = 0;       // [[sphere_test_this] + sphere_test_fn]: read when sphere_test_adj bit 0 is set
    int32_t cascade_count = 0;          // +0x250
    int32_t unk_2b0 = 0;                // +0x2b0: 2: cull_cpu_shapes does not take the multi-part branch (0x800a04e4)
    uint32_t planes_count = 0;          // +0x388: the entries of cascade_planes (an index at or past it reads entry 0)
    const ShadowCascadePlanes* cascade_planes = nullptr;   // +0x390
};

/// A = the calc context + 0xae0 (cull_cpu_shapes passes x4 + 0xae0); the reads by their context offsets
struct ShadowContext {
    uint32_t shadow_count = 0;          // A+0x278 (ctx+0xd58): a view at or past it uses shadow 0
    const SunShadow* shadows = nullptr; // A+0x280 (ctx+0xd60): 0x15d0 bytes each
    float cascade_skip_limit[16] = {};  // A+0x2a8 + 8k (ctx+0xd88 + 8k): t <= it skips cascade k (meaning unknown);
                                        // written per frame by sun_shadow_split_update (shadow/
                                        // sun_shadow_split_update.h: lerp(Q+0xf4, Q+0xf8, Q+0xf0) for k < n)
};

/// The engine's default box test (the code address the pointer to member names; adr at 0x83622660)
constexpr uint64_t kDefaultCascadeBoxTest = 0x83565d60u;

/// Resolves a pointer to member (fn, adj) on F: the object it runs on (adjusted, or F) and the code address (the
/// vtable entry vt when adj bit 0 is set)
uint64_t resolve_member_function(const SunShadow& f, uint64_t fn, int64_t adj, const SunShadow* adjusted, uint64_t vt,
                                 const SunShadow*& obj);

/// Hook: the class function [F+0x1c0] when it is not the default: (obj, box, a3, skip) -> the cascade bits
uint32_t call_cascade_box_function(uint64_t fn, const SunShadow& obj, const float box[6], uint32_t a3, uint32_t skip);

/// cascade_box_test: box = (min x, y, z, max x, y, z); the result's bit k: the box is in cascade k
uint32_t cascade_box_test(const ShadowContext& a, float t, uint32_t view, const float box[6], uint32_t a3,
                          uint32_t mask);

/// The per-shape cascade test's sphere part (cull_cpu_shapes 0x800a054c..0x800a069c, inline there): the shadow mask
/// bits of a shape item whose sphere is `sph` (shape_item_sphere: the model's sphere, or the item's vfunc +0x40, or the
/// shape entry's world sphere). It returns the bits & 0xdf.
///   view: the pass view index (a view at or past shadows.shadow_count uses shadow 0).
///   T: the cascades the caller allows (bit k = cascade k); skip = T ^ 0xff.
///   a5: passed through to a non-default class function only.
///   default_sphere_test: the code address of the default sphere test ([g_84cb5928]); when F's resolved class
///   function equals it, the inline plane test runs, else call_cascade_sphere_function.
/// What hr fills: shadows.shadow_count (A+0x278), shadows.shadows (A+0x280, one SunShadow per view),
/// shadows.cascade_skip_limit[k] (A+0x2a8 + 8k; cascade k is skipped when it is >= 1.0); in each SunShadow F:
/// sphere_test_fn / sphere_test_adj / sphere_test_this / sphere_test_vfn (+0x1d0 / +0x1d8; the default function makes
/// the inline test run), cascade_count (+0x250), planes_count (+0x388) and cascade_planes (+0x390: per cascade
/// plane_count and up to 24 planes (nx, ny, nz, d); the sphere is outside a plane when r < n·c - d).
/// The multi-part branch of the same test (an item with 2 or more parts, unless F+0x2b0 == 2) does not come here: it
/// ORs cascade_box_test(shadows, 1.0f, view, box, a5, T) & 0xff over the part boxes (item_part_box: the boxes
/// from [entry+0x40]), with the box initialised once to (FLT_MAX ×3, -FLT_MAX ×3) and not reset between parts:
/// each call overwrites it with part p's sorted box (no union), and a null [entry+0x40] leaves the previous value.
uint32_t cascade_sphere_bits(const ShadowContext& shadows, uint32_t view, uint32_t T, const float sph[4],
                             uint32_t a5, uint64_t default_sphere_test);
/// The sun shadow's sphere class function when not g_84cb5928: (obj, x1 = the sphere, w2 = a5, w3 = the skip mask)
uint32_t call_cascade_sphere_function(uint64_t fn, const SunShadow& obj, const float sph[4], uint32_t a5,
                                      uint32_t skip);

}  // namespace hr::port::cull
