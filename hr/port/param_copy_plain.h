// Verified against 0x814ebae0 .. 0x814ebbb8 by line on 2026-11-27: 0 deviations fixed
//   (the guest takes the record in x0 and reads +0x12 itself; the port takes that byte: same.)
// f_814ebae0 0x814ebae0..0x814ebbbc: a material param without a converter, copied into its uniform block words.
//
// Caller: ubo_param_dirty_write 0x814f2c80 (bl at 0x814f2d4c, as (record, dst, src)) for a record whose +0 slot is
// null (types < 0x1c: f_814ec300 installs converters only for types >= 0x1c).
//
// Fields read: record+0x12 b, the param type (owner: file, the shading model's ResShaderParam); src (the material's
// value store, mat+0x48 + record+0x10).
//
// Rule (C): type <= 0xf (bool..float4): (type & 3) * 4 + 4 bytes. 0x10 <= type <= 0x1b (the matrices): rows of
// n = (type & 3) * 4 + 4 bytes, packed in src, at a 0x10 stride in dst; 2 rows, a 3rd when type - 0x10 >= 4, a 4th
// when (type - 0x10) & ~3 != 4 as well. type > 0x1b: nothing.
//
// hr hand code (hr/model.cpp material_block 116..117): copies param_bytes(type) bytes packed (a float2x3 is 24
// bytes contiguous there; here rows at a 16-byte stride), clipped to the member's room.
#pragma once

#include <cstdint>

namespace hr::port {

/// f_814ebae0 (type = record+0x12)
void param_copy_plain(uint8_t type, uint8_t* dst, const uint8_t* src);

}  // namespace hr::port
