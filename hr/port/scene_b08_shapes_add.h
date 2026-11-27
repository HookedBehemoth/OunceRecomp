// Verified against 0x8051a860 .. 0x8051a994 by line on 2026-11-27: 0 deviations fixed
// A model's shapes into the list of the scene object [scene+0xb08]: f_8051a860, 0x8051a860..0x8051a994 (78
// instructions).
//
// Each shape k < h[model+0x24] (id h[[model+0x30] + 2k], the shape from [[model]+0x1f0], a virtual call) whose material
// h[[[model+0x38]+8] + 0x14·h[shape+0x1a] + 0xe] has bit 5 takes a record from the pool [O+0x10] (the counter O+8, no
// limit but the pool's capacity) and goes to the list [O+0x18]. The record's +0xe carries the LOD nibble
// b[[model+0x40]+0x64] & 0xf in bits 6..9. Result: 1 when a shape went, else 0. (C, every block.)
//
// Callers: cull_cpu_shapes (0x8009bb80) at 0x800a3114, region F (hr/port/ccs_model80.cpp), when [scene+0xb08] is set
// and h[[model+0x38]+0x2a] bit 5; f_8051a9a0 (the same code, not inlined); 1 more bl (not read).
//
// Fields read (owner): O+8 w, O+0x10 q → pool +8 w, +0x10 q; O+0x18 q → list +0x20 q, +0x2c w (game logic, U: what O
// is); model+0x24 h, +0x30 q, +0x38 q → +8 q, +0x40 q → +0x64 b (port); shape+8 q → +0x38 q → +8 q, shape+0x1a h,
// +0x1e h, material +0xe h, +0x10 b (port).
//
// Hand code (hr/, read only): no list of material bit 5 shapes (U: which pass draws [scene+0xb08]'s list).
#pragma once

#include <cstdint>

#include "port/ccs_model80_types.h"

namespace hr::port {

/// f_8051a860(O, model)
uint32_t scene_b08_shapes_add(CcsSceneB08& o, const CcsM80Model& model);

}  // namespace hr::port
