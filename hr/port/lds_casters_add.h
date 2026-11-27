// Verified against 0x80521420 .. 0x805215ac, 0x80b96390 .. 0x80b9651c by line on 2026-11-27: 0 deviations fixed
// A model's shapes into a local depth shadow's casters' list: two functions with the same body and different gates.
//
//   lds_casters_add_a  f_80521420  0x80521420..0x805215ac (99 instructions)  gate: b[sb+0xbfc] bit 0 or b[sb+0xbfd] bit 0
//   lds_casters_add_b  f_80b96390  0x80b96390..0x80b9651c (99 instructions)  gate: b[sb+0xbfe] == 1 and b[sb+0xbff]
//                                                                           bit 0 clear
//
// Each shape k < h[model+0x24] (id h[[model+0x30] + 2k], the shape from the model's getter [[model]+0x1f0], always a
// virtual call here) whose material h[[[model+0x38]+8] + 0x14·h[shape+0x1a] + 0xe] has bit `bit` (a2; 2 at every
// call in cull_cpu_shapes) takes a record from the pool [sb+0xb40] (the counter sb+0xb48, at most 0x2000) and goes to
// the list [sb+0xb28]. When one did, the model goes to the model list [sb+0xb38] (count sb+0xb30, capacity
// sb+0xb34) and the result is 1; else 0. (C, every block.)
//
// Callers: cull_cpu_shapes (0x8009bb80) at 0x800a3130 (a) and 0x8009fb34 (b), region F (hr/port/ccs_model80.cpp);
// f_8051a9a0 (the same code, not inlined); 2 more bl each (not read).
//
// Fields read (owner): sb+0xbfc..+0xbff b, +0xb40 q → pool +8 w, +0x10 q; +0xb48 w; +0xb28 q → list +0x20 q, +0x2c w;
// +0xb30 w, +0xb34 w, +0xb38 q (game logic: the local depth shadow's frame state); model+0x24 h, +0x30 q, +0x38 q →
// +8 q (port); shape+8 q → +0x38 q → +8 q, shape+0x1a h, +0x1e h, material +0xe h, +0x10 b (port).
//
// Hand code (hr/, read only): hr/model.cpp takes the static casters from the render infos
// (gsys_static_depth_shadow_only / gsys_dynamic_depth_shadow: Draw::static_caster) and hr/renderer.cpp draws them in
// the static layer for every model; no model-level gate on sb+0xbfc..+0xbff, the 0x2000 limit or the model list.
#pragma once

#include <cstdint>

#include "port/ccs_model80_types.h"

namespace hr::port {

/// f_80521420(sb, model, bit)
uint32_t lds_casters_add_a(CcsLds& sb, const CcsM80Model& model, uint32_t bit);

/// f_80b96390(sb, model, bit)
uint32_t lds_casters_add_b(CcsLds& sb, const CcsM80Model& model, uint32_t bit);

}  // namespace hr::port
