// Verified bitwise 2026-11-27: every float operation on math/a64_arith.h in the code's operand order (NaN results
// A64's); tests/terrain_height_view seeds 1..3, 20000 cases of each of 5 kinds: 0 differ; instructions reached
// 693 / 710 with view_setup.cpp (unreached: tera_view_select's default-entry paths and its static guard).
// Verified against f_83a6ce60 0x83a6ce60..0x83a6cf80, 0x83ab6450..0x83ab6578, 0x83ab6580..0x83ab6758 by line on 2026-11-27: 0 deviations fixed (and by differential test, hr/port/tests/terrain_height_view/)
// The node test's corner height samplers (mode 3D: TeraViewParams::mode_3d == 1): tera_height_sample 0x83ab6580 (118
// instructions), tera_height_sample_bounded 0x83ab6450 (74) and their cell split f_83a6ce60 (72). Declared in
// terrain/ground_select.h (the node test calls them, ground_select.cpp); defined in height_sample.cpp.
//
// Both read a resource's height bounds (TeraResourceData +0x4d8: the layer count byte, then the levels at +0x4e0, 0x20
// bytes each). The sample point (u, v) is moved by the level's offset and scaled by its scale into texels, split into
// a cell and a fraction (clamped to the level, f_83a6ce60 with clamp 1), and the cell's texel address is texels +
// (row * dim_x + column) * stride - bias (32 bits, zero-extended; the bias is level 0's size when the layer count
// byte is 0, which it never is: f_802fa780). tera_height_sample takes level 0 and filters the four texels of the cell bilinearly (floats
// when the format byte's bit 0 is set, else u16 / 65535); tera_height_sample_bounded takes the given level and clamps
// the eye's t by the texel's two u16 values (min with the first, then max with the second: a t between them
// stays). The result is the view's height range at that t:
// lo + (hi - lo) * t, fused.
//
// Mode 3D in OoT (C, static): the byte (view +0x3a, the parameter block +0x2e) is written 0 by tera_view_init
// 0x80a3a104 (strb wzr) and by no other tera view function (tera_scene_view_setup 0x80a39c40, tera_view_set_size,
// tera_view_ranges_update, tera_view_update, tera_view_select write +0x34 / +0x37 / +0x38 / +0x39 only). OoT's views
// therefore run the 2D path; the samplers are not reached. f_80a249e0, which also copies a +0x3a byte, is not a tera
// view's: it is vfunc +0x20 of a UI part layout object (vtable 0x84c41970, written by ui_part_layout_clone 0x80791f70).
// U: the other +0x3a byte stores outside the tera functions are not traced one by one.
#pragma once

#include <cstdint>

#include "port/terrain/ground_select.h"

namespace hr::port::terrain {

/// f_83a6ce60's result (x0: four words)
struct TeraCell {
    int32_t x;                         // +0x0 floor(u') after the wrap / clamp
    int32_t y;                         // +0x4
    float fx;                          // +0x8 u' - x
    float fy;                          // +0xc
};

/// f_83a6ce60 (out, clamp; u, v, size_u, size_v): per axis, a coordinate below 0 becomes 0 (clamp, or below -size)
/// or coordinate + size; one with coordinate + 1 > size becomes size - 1 (clamp, or above 2 size) or coordinate -
/// size; then floor and fraction
void tera_cell_split(TeraCell* out, bool clamp, float u, float v, float size_u, float size_v);

}  // namespace hr::port::terrain
