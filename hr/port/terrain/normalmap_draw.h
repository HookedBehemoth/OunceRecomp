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

// ---- the pass (UNVERIFIED) ------------------------------------------------------------------------------------------
//
// tera_normalmap_draw 0x809f1e80 (880 instructions) whole, as pass-level hooks: steps 1..5 above in the engine's order.
// Tested by emulation against the engine's call log (tests/terrain_normalmap_pass); line verification pending.
// Not ported (engine detail behind the hooks): the per-core record write (target at +0x170, +0x178 = 0, +0x1260 |=
// 0x80000001) before f_809f3900; the scratch view's fill (the input's 0xc0-byte view copied, +0xdc = 0, +0xde = 1,
// +0xec |= 5, the descriptor refcounts at +0x68 through [g_84ca2d60]); the program's +0x14 sync before each block
// (f_80654d70 / the sleep loop); each block's inline command form when [g_84ca2dd8] != 0 (the same update, encoded as
// 0x91130002 / 0x200408e0 / 0x600408e48000068b / 0x91000002 words); the draw's inline form (0xa0050e04).
//
// The program: gen_normalmap, [[[[G+0x78]+0x750]+8]+0x10] = entry 7 of the tera_common table 0x84c78418 (tera_common.sharcb
// variation 0: VS b82e1e8f2efb9d5b, FS 4a0bcdc7f43821ff). Its block k lives at the program's slot word (16 k in bank 3:
// the VS reads c3[0x10..0x1c] = block 1 as uv · r + (1 - r) / 2 and c3[0x34] = block 3's y as the depth; the FS reads
// c3[0x48] = block 4's z). The blocks are inline updates of one buffer: address [[g_84cb4fd0]+0x78], size +0x38.
//
// The FS (the stage's IR, through the translator): four texels of the input at explicit LOD 0 at the interpolated uv
// with integer offsets (1,0) = h10, (0,0) = h00, (0,1) = h01, (1,1) = h11 (component x), then
//   z2 = c3[0x48] + c3[0x48]; dx = (h00 - h10) + (h01 - h11); dy = (h00 - h01) + (h10 - h11);
//   q = rsqrt(fma(dy, dy, fma(dx, dx, z2 · z2))) · 0.5; out = (fma(dx, q, 0.5), fma(dy, q, 0.5), 0, 0).
// So the normal is normalize(dx, dy, 2 · cTextureInfo.z), cTextureInfo.z = 1 / (s · in_w).

/// The temporary target's description (dta_alloc's x2, x29 - 0x48, 0x38 bytes; field meanings beyond the size: I)
struct TeraNormalmapTargetDesc {
    const char* name = "NormalMap";   // +0x00
    uint32_t format = 0xa;            // +0x08 (dta's format enum; not decoded)
    uint32_t unk_0c = 1;              // +0x0c
    uint32_t width = 0, height = 0;   // +0x10, +0x14: out_w, out_w
    uint32_t unk_18 = 1;              // +0x18
    uint32_t unk_1c = 0xf;            // +0x1c (I: the level limit)
    uint64_t unk_20 = 0, unk_28 = 0;  // +0x20, +0x28
    uint32_t unk_30 = 4;              // +0x30
};

/// The pass's inputs (game logic / engine state the function reads)
struct TeraNormalmapPassInput {
    float s = 1;                          // s0: the resource's +8
    void* output = nullptr;               // x1: the output texture
    uint16_t output_w = 0;                // output +0x40
    uint8_t output_levels = 0;            // output +0x49 (1: no mips)
    uint8_t format_flag = 0;              // b[g_83f47b44 + 0x15 b[output +0xb8] + 0xa]: 1 temporary target
    const void* input = nullptr;          // x2: the input's texture view
    uint16_t input_w = 0;                 // input +0x40
    uint32_t block_count = 0;             // w[prog+0x38]
    const int32_t* slot_words = nullptr;  // [prog+0x40]: the word at byte 0x10 k (-1: the block is not bound)
    uint8_t g_aa8 = 0;                    // b[G+0xaa8]: bit 0 clear: mips (and the copy) even without a temporary
    uint32_t device_flags = 0;            // w[[g_84ca2d60]+0x9cc]: bit 1 selects the barrier bits
};

/// The pass's hooks, in the engine's terms
struct TeraNormalmapPassHooks {
    virtual ~TeraNormalmapPassHooks() = default;
    virtual void* alloc_target(const TeraNormalmapTargetDesc& d) = 0;     // dta_alloc 0x8005ed00 ([g_84ca9c68], ctx, d, 1)
    virtual void set_target(void* target) = 0;                            // f_809f3900 (G, ctx), target in the core record
    virtual void bind_program() = 0;                                      // shader_program_bind 0x802a1760 (gen_normalmap)
    virtual void bind_input(const void* input) = 0;                       // shader_program_texture_bind 0x802a67c0 (slot 0)
    virtual void update_block(uint32_t block, int32_t offset, const float v[4]) = 0;   // UpdateUniformBuffer, 16 bytes
    virtual void draw_quad() = 0;                                         // the primitive shape: attrib / stream states,
                                                                          // vertex buffers, DrawElements
    virtual void unbind() = 0;                                            // f_809f2f10 (G, ctx)
    virtual void barrier(uint32_t bits) = 0;                              // nvnCommandBufferBarrier
    virtual void build_mips(void* target) = 0;                            // f_809f13a0 (target, ctx)
    virtual void copy_target(void* src, void* dst) = 0;                   // f_80939bd0 (src, ctx, dst)
    virtual void free_target(void* target) = 0;                           // dta_free 0x802737a0 ([g_84ca9c68], target)
};

/// tera_normalmap_draw 0x809f1e80 (see above)
void tera_normalmap_pass(const TeraNormalmapPassInput& in, TeraNormalmapPassHooks& h);

/// One level of f_809f13a0's mip chain (0x809f15a4..0x809f1848): level l (1 .. levels - 1) drawn from level l - 1 (the
/// sampler's min and max LOD both l - 1), size max(w >> l, 1) x (type 3: the height, else max(h >> l, 1)), layers
/// (type 4 / 6 / 8 / 9: the depth, else max(d >> l, 1)); the draw by target type: 1 f_809f1bf0, 2 f_83558d70 (with
/// layer / layers), 4 f_83558c80, 8 f_83558e50, 9 f_83558f40 (layer / 6, layer % 6), others none
struct TeraMipLevel {
    uint32_t level, width, height, layers;
    float src_lod;
};
/// The levels f_809f13a0 draws for a target (+0x40 w, +0x42 h, +0x44 d, +0x49 levels, +0x4a type); none when levels < 2.
/// Read from 0x809f13cc..0x809f1848 only: not tested. Per level the target's view is drawn with the sampler built at
/// 0x809f1400..0x809f1580 (raw: min / max LOD both l - 1, LOD bias pair {0, 1.0}, the byte words 0x0101070707020101
/// with byte 2 set to 1, and 0xff05040302 | 0x500000000 | 0x800000000; field names U: f_802a2bf0 decodes them), viewport
/// width x height (draw_viewport_scissor), the depth / reverse-depth bounds from [g_84cb4c38], then a barrier 0x12
/// (0x112 when w[[g_84ca2d60]+0x9cc] bit 1) after a level whose view has +0x10 set, and one after the chain.
/// The copy f_80939bd0 (src, ctx, dst) (0x80939c44..0x80939d04, not ported): for each level l < min(src, dst +0x49)
/// and each layer < min over both of (types 4 / 6 / 8 / 9: +0x44, else max(+0x44 >> l, 1)), f_80939d90(src, ctx,
/// {dst, layer, l, layer, l}, 1): level l of the temporary into level l of the output, after f_809ebc00(src, ctx, 0xf)
/// and a blend state with its first word 0 and bit 0 of the second cleared.
uint32_t tera_mip_levels(uint16_t w, uint16_t h, uint16_t d, uint8_t levels, uint16_t type, TeraMipLevel* out);

}  // namespace hr::port::terrain
