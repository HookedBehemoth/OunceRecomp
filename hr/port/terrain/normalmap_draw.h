// Verified against tera_normalmap_draw 0x809f1e80..0x809f2c40 (the clamp 0x809f1ed8..0x809f1ee0, the values
// 0x809f2138..0x809f218c, the six slot reads and writes 0x809f2198..0x809f23d4 with their inline copies, block 2's data
// [g_84ca3490] = 0x83f0ffb0: four zero words) and tera_normalmap_resource_draw 0x809f1e10 by line on 2026-11-27:
// 4 deviations fixed, all in this comment (the caller's entry choice; [G+0x78] / [G+0xaa8] read as [G+0x3c0] /
// [G+0x5540], the long-indexed offsets x8; step 5's gate is bit 0 of the format byte; dta_alloc's address); the code had
// none. Differential test: tests/terrain_normalmap.
// tera_normalmap_draw 0x809f1e80 (880 instructions): the normal map draw's inputs, the part hr takes (row 4,
// `terrain-normal-k`). Called by tera_normalmap_resource_draw 0x809f1e10 (the NormalMapResource vfunc +0x40: in the null-ended
// pointer list x3, the first entry whose byte +0x10 is 0; it draws only when that entry's bit 13 of +0x14 is set (else it
// returns 0 without looking further), with s = the resource's float +8, x0 = its x1, the output texture x1 = its x2 and
// the input [entry + 8] + 0x2d0 as x2).
//
// What the function does, in order (C, 0x809f1e80..0x809f25a4):
//  1. out_w = max(u16 output +0x40, 1) (0x809f1ed8). When the output's format row (g_83f47b44 + 0x15 b[output +0xb8])
//     has byte +0xa == 1, it allocates a temporary target out_w x out_w ("NormalMap", dta_alloc 0x809f26e0) and draws
//     into it.
//  2. Binds the target (f_809f3900), the program gen_normalmap [[[[G+0x78]+0x750]+8]+0x10] (shader_program_bind), and
//     the input texture through a copy of the input's 0xc0-byte texture view into the scratch view f_809f2c40(G, 0, 1)
//     (shader_program_texture_bind 0x802a67c0).
//  3. Writes six uniform blocks, each one 16-byte inline update (nvnCommandBufferUpdateUniformBuffer, command words
//     0x91130002 / 0x200408e0 / ...), in the order 3, 4, 5, 0, 1, 2: tera_normalmap_blocks below. Block k goes to the
//     slot word [[prog+0x40] + 0x10 k] when w[prog+0x38] > k (unsigned), else to slot 0's; a slot word of -1 skips it
//     (tera_normalmap_block_slot_offset).
//  4. Binds the primitive shape's vertex arrays ([g_84ca9c38] +0x13e4 / +0x1428, the attribute buffers +0x13d8 x
//     +0x13d0) and draws its quad ([g_84ca9c30] +0x4b0 / +0x4b4 / +0x4d8: DrawElements, command word 0xa0050e04).
//  5. f_809f2f10 (unbind); then when bit 0 of the format byte +0xa is set (the temporary case) or (b[G+0xaa8] & 1) == 0:
//     unless b[output +0x49] == 1, a barrier (0x9b, or 0x19b when w[[g_84ca2d60]+0x9cc] bit 1) and f_809f13a0 (the
//     mip chain, on the target drawn); then when that byte is nonzero, f_80939bd0 (copy to the output) and dta_free.
// Steps 1, 2, 4 and 5 are engine draws: hr does them with its own Vulkan code, so they are not ported. Step 3's values
// and slot choice are ported here (pure).
#pragma once

#include <cstdint>

namespace hr::port::terrain {

/// gen_normalmap's six uniform blocks (16 bytes each), indexed by block
struct TeraNormalmapBlocks {
    float block[6][4];
};

/// The block values (0x809f2138..0x809f218c, stores 0x809f2164..0x809f218c, 0x809f2148..0x809f2150):
/// 0 {1, 1, 0, 0}; 1 {r, r, (1 - r) 0.5, (1 - r) 0.5} with r = out_w / in_w; 2 {0, 0, 0, 0}; 3 {0, 0, 0, 0};
/// 4 cTextureInfo {0, in_w, 1 / (s in_w), 0}; 5 {1, 1, 1, 1}. out_w / in_w are the u16 +0x40 of the output / input,
/// each raised to 1 (csinc hi)
TeraNormalmapBlocks tera_normalmap_blocks(float s, uint16_t output_w, uint16_t input_w);
/// The byte offset into the program's slot table [prog+0x40] block k is written through: 0x10 k when the program's
/// block count w[prog+0x38] > k, else 0 (0x809f21ac..0x809f21b4 and the five copies)
uint32_t tera_normalmap_block_slot_offset(uint32_t block_count, uint32_t block);
/// The order the blocks are written in
constexpr uint32_t kTeraNormalmapBlockOrder[6] = {3, 4, 5, 0, 1, 2};

}  // namespace hr::port::terrain
