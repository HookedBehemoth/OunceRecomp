// Verified against tera_scene_view_setup 0x80a39c40..0x80a39e8c and tera_view_select 0x80a3c1e0..0x80a3c68c by line on 2026-11-27: 1 deviation fixed (and by differential test, hr/port/tests/terrain_height_view/)
// The tera views' parameters and level choice: tera_scene_view_setup 0x80a39c40 (147 instructions) and
// tera_view_select 0x80a3c1e0 (299). Both read the drawer S (shape_lookup.h TeraDrawer: +0x20 the root size, +0x24
// the world scale, W = their product); the views are S's view entries' tera views (TeraDrawView, read here as bytes).
//
// tera_scene_view_setup (C): per view i < S+0x1e28, tera_view_set_size(view, S, 16) (hook), then for each stage its
// vfunc +0x20 (the LOD ranges, hook); a stage named "Ground" (+8) gets r[1] = 16 and r[0] *= f11, f11 = 0.75 x
// (W > 8000 (hi: NaN too) ? (mode == 1 ? 2.5 : 0.75) : (mode == 1 ? 1.5 : 0.75)). The view's bytes +0xd..+0x13, +0x28
// and +0x35 are kept across set_size (saved before, stored back); then it stores: +0xc = (mode == 1 ? 4 : 3), +0x14 =
// 5, +0x18 = (W > 499 ? 32 : 60), +0x1c = (W > 499 ? 40 : 70), +0x20 = 300, +0x24 = 350, +0x34 = (mode == 1 ? 0 :
// 2), +0x44 *= 0.75 x f[[S+0x3438]+0x24], +0xcc = (W > 8000, hi ? 15 : 0), +0x560 = 2, +0x564 = 2.5, +0x568 = 25,
// h[+0x5a0] |= 0x10, and calls tera_view_ranges_update(view, 1) (hook). The view block +0xc is TeraViewParams.
//
// tera_view_select (C): under the view's mutex (+0x580), when w[+0x560] != 0 and S's texture list (+0x80 count,
// +0x88 entries) has an entry whose byte +0 is 0 (kind 0): L = round(log2(S+0x20)) (math_logf x 1.442695, rounded
// half away from zero with saturation), the patch size n = ceil(view+0x568 / (W / 2^L / h[entry+2])) (the first
// kind-0 entry; the default entry g_84cac5c8 is unreachable there), its bit length b; the ground height under the eye
// is the largest of five f_80a3c690 queries (hook; the eye and the four points eye ± +0x568 in x / z; the first
// through fmaxnm with 0, where a quiet NaN loses and a signalling NaN wins, quieted; the rest by fcsel gt); d = eye y
// - height. The level k counts down from b[S+7] + 1 while d >= f[+0x564] x W / 2^(k - 1) (pl: NaN too), stopping at
// 0; then b[+0x37] = k - w[+0x560] + 1 and b[+0x39] = min(max(b[S+7] - sxtb(+0x37), 0), 2). Always: the
// view context {view + 0xc, eye, [+0x128] vfunc +0x60, 0} goes to every stage's vfunc +0x40 (stage, S, &context, i,
// h[+0x5a0] & 1) (hook); with h[+0x5a0] bit 3, every record of every stage (through its vtable[0] cast) whose x / z
// extent (centre +8 / +0xc, size +0x10) overlaps the rectangle +0x56c..+0x578 gets b[+5] bit 3 cleared.
#pragma once

#include <cstdint>

namespace hr::port::terrain {

/// tera_scene_view_setup 0x80a39c40 (x1 = S, w2 = the mode; x0 is not read)
void tera_scene_view_setup(uint8_t* drawer, uint32_t mode);
/// tera_view_select 0x80a3c1e0 (x0 = the tera view, x1 = S, x2 = the eye)
void tera_view_select(uint8_t* view, const uint8_t* drawer, const float eye[3]);

// ---- engine functions the integration defines ----

/// tera_view_set_size 0x80a3a2d0 (view, S, s0 = 16)
void tera_view_set_size(uint8_t* view, uint8_t* drawer, float size);
/// tera_view_ranges_update 0x80a3a1f0 (view, 1)
void tera_view_ranges_update(uint8_t* view, uint32_t arg);
/// A stage's vfunc +0x20 (its LOD ranges: r[0], r[1] floats); for the Ground stage f_807fae20 (stage + 0x18)
float* tera_stage_ranges(void* stage);
/// os_lock_mutex / os_unlock_mutex on the view's +0x580
void tera_view_lock(uint8_t* view);
void tera_view_unlock(uint8_t* view);
/// f_80a3c690 (699 instructions; x0 = the result word, read back and kept between calls; x1 = {x, z}; S; level;
/// bits; 0; 0): the ground height query
void tera_height_query(float* result, const float point[2], const uint8_t* drawer, int32_t level, int32_t bits);
/// [view+0x128] vfunc +0x60: the resolution word of the view context
uint32_t tera_view_resolution(uint8_t* view);
/// The default texture list entry (the pointer at g_84cac5c8; also ground_binds' default kind)
const uint8_t* tera_default_texture_entry();
/// A stage's vfunc +0x40 (stage, S, &context, index, flag): the per-view selection (C: tera_ground_select for the
/// Ground stage, ground_select.h)
void tera_stage_select(void* stage, const uint8_t* drawer, void* context, uint32_t index, uint32_t flag);
/// The stage's vtable[0](stage, g_84ca7bf0's type info): the RTTI cast (null: not a record stage); also precull.h
void* tera_stage_cast(void* stage);

}  // namespace hr::port::terrain
