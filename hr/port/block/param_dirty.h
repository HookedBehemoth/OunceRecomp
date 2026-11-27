// Verified against 0x814f1400 .. 0x814f14b0, 0x814f2c80 .. 0x814f2df0 by line on 2026-11-27: 0 deviations fixed (on the
//   literal form, hr/port/param_dirty_spread.cpp and material_block.cpp; this file is its readability pass, object
//   code identical: work/handover/tools/port_neutral.py)
//   (hygiene, no behaviour change: the spread's madd index done in uint32 so it wraps as madd w does.) Checked: the
//   converter's size (0xc0000000 + (x0 << 30)) asr 30 & ~3 equals the port's for a w0 result (upper x0 bits zero); the
//   guest's converter scratch is 0x40 bytes (sp+0x20..0x60), the port's 0x80.
//
// Translation unit: 0x814f1400..0x814f2df0 (ubo_param_dirty_spread and, 17 functions on, ubo_param_dirty_write).
// Likely original unit (I): the material object's parameter-block class of nn::g3d (MaterialObj's dirty-flag
// handling: both work on the same dirty state, by name and use).
//
// A material's parameters reach its uniform block (c5) in two steps. A parameter set by the game marks a bit in the
// material's shared dirty mask; before a copy of the block is written, the shared bits are spread into every copy's
// own mask (each copy of the block is written in a different frame, so each must see the change). The writer then
// walks the copy's mask (ORed with the shading's own mask) and writes each marked parameter, through its converter or
// the plain copy (block/param_convert.h).
//
// Callers: ubo_material_copy_write 0x8009b7b0 (render/cull_cpu_shapes.h) is the only caller of both
// (ubo_param_dirty_spread at 0x8009b7d8 with mat + 0x10, ubo_param_dirty_write at 0x8009b834). The fields and
// their owners are in block/types.h (Material, MaterialDirty, MaterialShading, ParamRecord).
#pragma once

#include <cstdint>

#include "port/block/types.h"

namespace hr::port::block {

/// ubo_param_dirty_spread 0x814f1400: with DirtyFlag::kSharedPending, when there are at least 2 copies, unk_18 >= 1
/// and a word or more, each word of the shared mask is ORed into that word of every copy's mask and cleared; then
/// every copy is marked dirty and the flag is cleared (also when the gate fails).
void ubo_param_dirty_spread(MaterialDirty& d);

/// ubo_param_dirty_write 0x814f2c80: the parameters set in copy_mask | the shading's mask into dst (the mapped
/// copy), word by word, from the highest bit of each word down
void ubo_param_dirty_write(const Material& mat, uint8_t* dst, const uint32_t* copy_mask);

}  // namespace hr::port::block
