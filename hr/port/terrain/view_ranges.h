// Verified against tera_lod_ratios 0x80a3c0d0, tera_lod_ranges_scale 0x80a3bfc0, tera_view_ranges_update 0x80a3a1f0 and
// tera_view_set_size 0x80a3a2d0 by line on 2026-11-27: 2 deviations fixed (and by differential test,
// hr/port/tests/terrain_view_ranges/). Fixed: the stage loops ran a negative count's sign-extended value as the
// iteration count (the code counts x8 << 3 down by 8: (count << 3 mod 2^64) / 8 iterations); the stage's vfunc +0x20
// and the read of view +0x55c were one call's arguments (unspecified order; the code calls first, then loads).
//
// A tera view's LOD ranges: the distances at which the terrain's quadtree levels switch, the view's own (view +0x44)
// and each stage's (the stage's vfunc +0x20; the Ground stage's at stage +0x18, f_807fae20). Ports: tera_lod_ratios
// 0x80a3c0d0 (65 instructions), tera_lod_ranges_scale 0x80a3bfc0 (67), tera_view_ranges_update 0x80a3a1f0 (53) and
// tera_view_set_size 0x80a3a2d0 (83); view_setup.h declares the last two (it calls them).
//
// The ranges block r (C): r[0] the base distance, r[1] the leaf size, then 16 pairs (start_k, end_k) at r + 8 + 8k,
// each = f x r[0] x the ratio pair k (tera_lod_ranges_scale: s = f x r[0], then s x ratio, one rounding each). The
// ratios (tera_lod_ratios(m, h)): end_k = h^k by repeated products (end_0 = 1), start_15 = 0, start_14 = fma(end_14,
// m, +0), start_k = fma(end_k - start_k+1, m, start_k+1) down to start_0 = fma(1 - start_1, m, start_1): level k's
// range starts m of the way from level k+1's start to its own end.
//
// The sources (C): r[0] = 2 x S+0x20 x S+0x24 (tera_view_set_size: W + W, W = the root tile size x the world scale;
// the view's and every stage's; fmul s0, [S+0x20], [S+0x24]; fadd s9, s0, s0 at 0x80a3a300), r[1] = the size argument
// when it is > 0 (fcmp s8, #0.0; b.le at 0x80a3a2fc: NaN or <= 0 keeps r[1] and the view's +0x48; 16 from
// tera_scene_view_setup 0x80a39d3c, 0 from tera_scene_load_tscb 0x80a35924 and f_83a793f0 0x83a795b8);
// tera_scene_view_setup (view_setup.cpp) then scales the Ground stage's r[0] by f11 and sets its r[1] = 16 before
// tera_view_ranges_update(view, 1). m = view +0x3c (0.7: tera_view_init 0x80a3a048 stores 0x3f333333), h = 0.5 (fmov
// in all four callers of tera_lod_ratios: tera_view_init, f_80a3bd70 and the two here), f = 1 for the view's own
// ranges and view +0x55c for the stages' (1.0 from tera_view_init 0x80a3a09c; rewritten by tera_view_update 0x80a3bbd0
// from its s0 when it differs (0x80a3bd44), passed by tera_scene_view_update 0x80a3ba20, with the dirty flag 0x10). Both functions also pick the view's six grid meshes (tera_view_meshes_select 0x80a3abe0 with r =
// g_83f8e73c[b view+0xc] = {4, 8, 16, 32, 64}, else 16; hook), store b view+0xc to g_84d66840 (hook) and set h view
// +0x5a0 |= 0x20; tera_view_ranges_update with arg bit 0 clear only sets h view +0x5a0 |= 0x10.
#pragma once

#include <cstdint>

#include "port/terrain/view_setup.h"

namespace hr::port::terrain {

/// tera_lod_ratios 0x80a3c0d0 (out: 16 (start, end) pairs, m, h)
void tera_lod_ratios(float out[32], float m, float h);
/// tera_lod_ranges_scale 0x80a3bfc0 (r, ratios, f): r[2 + i] = (f x r[0]) x ratios[i], i < 32
void tera_lod_ranges_scale(float* r, const float ratios[32], float f);

// ---- engine functions the integration defines ----

/// tera_view_meshes_select 0x80a3abe0 (view +0x128, r)
void tera_view_meshes_select(uint8_t* meshes, uint32_t r);
/// the store of b view+0xc to g_84d66840 (w)
void tera_view_resolution_store(uint32_t value);

}  // namespace hr::port::terrain
