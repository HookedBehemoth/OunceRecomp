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

// ---- the pass ------------------------------------------------------------------------------------------------------
//
// Verified against tera_normalmap_draw 0x809f1e80..0x809f2c3c (the pass) and texture_mip_chain_draw 0x809f13a0..
// 0x809f1bac (tera_mip_levels) by line on 2026-11-27: 0 deviations fixed in the code; 4 in the comments (the mip chain's
// per-level barrier comes before the level's draws; the "sampler" bytes are the scratch view's tail and f_802a2bf0 is
// the draw state's default, not their decoder; [g_84cb4c38] is the viewport's mode word, not depth bounds; the target
// description's fields named). Tests: tests/terrain_normalmap_pass (the pass against the engine's call log),
// tests/terrain_mip_levels (tera_mip_levels against f_809f13a0's event log).
//
// tera_normalmap_draw 0x809f1e80 (880 instructions) whole, as pass-level hooks: steps 1..5 above in the engine's order.
// The format row byte (w19, kept at sp+0x14): == 1 allocates (b.eq 0x809f1ee8); bit 0 set takes the tail without
// looking at b[G+0xaa8] (tbnz 0x809f2520); nonzero copies and frees (cbnz 0x809f2580). A byte with bit 0 clear and not
// 1 (no row of g_83f47b44 holds 2; 8, 10, 12 ... occur) therefore copies the output onto itself and frees the output
// through dta_free when the tail runs (C: x21 stays x1). The six blocks' buffer is [[g_84cb4fd0]+0x78] / [+0x38]
// (ldr x1, [x9, #0x78]: imm12 0xf ·8; ldr x2, [x9, #0x38]: imm12 7 ·8 at 0x809f21d8 / 0x809f21dc; the decompiler's
// +0x3c0 / +0x1c0 are its ·8 artefact).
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
// (Re-derived on 2026-11-27 from the stage's bytes in shaders.pack through tools/shaders' offline translator: the same
// IR, c3 byte 72 = 0x48.) The two inputs of z are read exactly: s = f32 [resource +8] (ldr s0, [x0, #8], imm12 2 ·4 at
// 0x809f1e40; the class is 0x10 bytes), N = u16 [input view +0x40] (ldrh, imm12 0x20 ·2 at 0x809f2138; the view =
// [entry + 8] + 0x2d0).
// s = 8 (the runtime read at HF: block 4 = (0, 260, 1/2080, 0)). Its writers (C): tera_resource_create sets 1.0
// (0x80a36818) and the clone f_83a73770 copies it; then the scene's +0x2c is copied into the NormalMapResource type
// object (descriptor +0x38, cast through vfunc 0 with the type g_84cd90c0) of every descriptor: by tera_scene_load_tscb
// after it makes the descriptors (0x80a35a58..0x80a35a8c, unconditional), by the load's header step when tscb +0x40 > 0
// (0x80a35118..0x80a3517c; +0x40 is 0.0 in all 25 TerrainArc/*.tscb, so not taken), and by f_82ee2d80, which first
// stores the constant 8.0 into scene +0x2c (0x82ee3798 mov w8, #0x41000000; 0x82ee379c str w8, [x20, #0x2c]) and then
// copies it into the types (0x82ee37c4..0x82ee37f4). f_82ee2d80 is a game-side terrain object's vfunc (slot
// 0x84b70d28, x1 the tera scene; it also stores its +8 at scene +0x3438). The scene's constructor sets +0x2c to 1.0
// (tera_scene_ctor). Either call order leaves 8 in the types (I: f_82ee2d80's call order against the load and that
// its path to 0x82ee379c is taken on every call are not traced; the runtime read agrees).

/// The temporary target's description (dta_alloc's x2, x29 - 0x48, 0x38 bytes; stores 0x809f269c..0x809f26dc; +0x34 not
/// written). Field names I: work/assets/native/rt-alloc.md's descriptor, consistent with dta_alloc's entry
/// (0x8005ed58..0x8005eda8 reads +8, +0x10, +0x18 / +0x1c as u16, +0x20, +0x2c, +0x30 into its cache key)
struct TeraNormalmapTargetDesc {
    const char* name = "NormalMap";   // +0x00 (0x83d542a1)
    uint32_t format = 0xa;            // +0x08 agl texture format (the value's name U)
    uint32_t type = 1;                // +0x0c texture type (1: 2D, f_809f13a0's type 1)
    uint32_t width = 0, height = 0;   // +0x10, +0x14: out_w, out_w
    uint32_t depth = 1;               // +0x18 depth / layers
    uint32_t mips = 0xf;              // +0x1c mip levels
    uint64_t ptr = 0;                 // +0x20 (nonzero ors 2 into the key word: 0x8005edc8)
    uint32_t unk_28 = 0, unk_2c = 0;  // +0x28 (stur xzr covers +0x28..+0x2f), +0x2c
    uint32_t flags = 4;               // +0x30 (bits 0, 1, 3, 4 enter the key; bit 2: U)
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
/// view's min and max LOD both l - 1), size max(w >> l, 1) x (type 3: the height, else max(h >> l, 1)), layers
/// (type 4 / 6 / 8 / 9: the depth, else max(d >> l, 1)); the draw by target type: 1 f_809f1bf0, 2 f_83558d70 (with
/// layer / layers), 4 f_83558c80, 8 f_83558e50, 9 f_83558f40 (layer / 6, layer % 6), others none
struct TeraMipLevel {
    uint32_t level, width, height, layers;
    float src_lod;
};
/// The levels f_809f13a0 draws for a target (+0x40 w, +0x42 h, +0x44 d, +0x49 levels, +0x4a type); none when levels < 2
/// (0x809f13d0, b.lo). Shifts take l mod 32 (lsr by register); type 3 keeps h (csinc eq 0x809f15c0); the array types
/// 4 / 6 / 8 / 9 (0x350, ccmp ls 0x809f15e0) keep d. Per level (0x809f15a4..0x809f1858): the scratch view (sp+0xb0, the
/// target's 0xc0-byte view copied, then +0xb8 / +0xba the target's format, the LOD pair +0xd0 / +0xd4 = l - 1 (both;
/// initially {0, 15.0}), +0xd8 = 0, +0xec |= 8); the viewport block (sp+0x10: words +8..+0x14 {0, h > 0 ? 0 : h, w,
/// fmaxnm(h, 0)} over the defaults {FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX}, +0x18 the mode word [g_84cb4c38], +0x1c
/// {0, 1.0}; mode 1 / 2 swaps w and h, mode >= 6 leaves the defaults; I: draw_viewport_scissor not read); then, when
/// the target's +0x10 (64-bit) is nonzero, a barrier 0x12 (0x112 when w[[g_84ca2d60]+0x9cc] bit 1) before the level's
/// draws (0x809f16d4); then per layer (0 .. layers - 1) the render target's level / layer (+0xde / +0xdc of sp+0x1a8),
/// the draw (x1 the view, x2 the viewport block, x3 sp+8 = {lw / max(w, 1), lh / (type 3: h, else max(h, 1))}, s0 the
/// float l - 1 (scvtf s8 0x809f1604)) and the
/// render target's vfunc +0x28. One barrier 0x12 / 0x112 after the chain (0x809f188c).
/// The scratch view's other bytes (0x809f1420..0x809f14a0): +0xc0..+0xe7 is its sampler description (0x28 bytes,
/// hashed and registered by f_802a6e80, built by f_80ce3570 through nvnSamplerBuilder; done lazily by f_802a6d70 when
/// +0xec has a bit of 0x3e): +0xc0 the border colour {0, 0, 0, 1.0}, +0xd0 / +0xd4 the LOD clamp (both l - 1), +0xd8
/// the LOD bias 0, +0xdc..+0xe3 the bytes 01 01 02 07 07 07 01 01 (stur x10 = 0x0101070707020101 at sp+0x18c): mag
/// filter +0xdc = 1 LINEAR, min filter +0xdd + 2 · +0xde = 5 LINEAR_MIPMAP_LINEAR, wrap +0xdf..+0xe1 = 7 CLAMP_TO_EDGE,
/// max anisotropy +0xe2 = 1.0, compare function +0xe3 = 1 (compare off: +0xe6 bit 0 = 0), +0xe4 reduction 0
/// (AVERAGE); +0xe8 the swizzle 2 3 4 5 (R G B A); +0xec 0xff (| 1 | 4 | 8: no change), +0xf2 0xffff (the sampler id,
/// made on use), +0xf0 0. f_802a2bf0 does not decode them: it is the default of the draw state at sp+0x38, which the
/// function then edits (first halfword 0, bit 0 of word +4 cleared) and hands to draw_state_blend.
/// Type 1's level draw f_809f1bf0 (ctx, view, viewport block, scale, [g_84ca23c0], s0 = l - 1) (C, 134 instructions):
/// binds the program [[[[g_84caa4a8]+0x10]+0x48]] = entry 9 of the system program table (heap_graphics_rest's loop over
/// 0x84c23b50: agl_common.sharcb's "texture"), its variation [[prog+8]+0x20] + 0x170 when [[prog+8]+0x18] >= 2 (else
/// + 0): variation 2, ENABLE_TEXTURE_LOD 1 (VS f2f1fee734612e86, FS a2cda556f36fba83); writes s0 into the register
/// buffer at the slot word [[prog+0x40] + 0x30] (uMipLevel, c3[0x100]) as one 4-byte inline update; then f_8028ffc0
/// (the agl quad draw: {w, h, 1 / w, 1 / h} of the view's level 0 into slot word 1, the quad matrix uProjViewWorld
/// from the viewport and scale into slot word 0, the view's texture with its sampler at the program's sampler slot, the
/// primitive shape's vertex arrays and DrawElements). The FS (tools/shaders' offline translator on the stage's bytes):
/// one textureLod(uTexture, uv, uMipLevel), all four components written; the VS's uv is fma(sign(aPosition), 0.5,
/// 0.5) per corner. So level l is one bilinear tap of level l - 1 (the LOD clamped to l - 1: no blend with another
/// level) at the destination texel's centre, clamped to the edge; 2:1 sizes give the 2 x 2 box, odd sizes a bilinear
/// tap at the fractional position. Nothing computes beyond the fullscreen draw, so nothing more is ported.
/// The copy f_80939bd0 (src, ctx, dst) (0x80939c44..0x80939d04, not ported): for each level l < min(src, dst +0x49)
/// and each layer < min over both of (types 4 / 6 / 8 / 9: +0x44, else max(+0x44 >> l, 1)), f_80939d90(src, ctx,
/// {dst, layer, l, layer, l}, 1): level l of the temporary into level l of the output, after f_809ebc00(src, ctx, 0xf)
/// and a blend state with its first word 0 and bit 0 of the second cleared.
uint32_t tera_mip_levels(uint16_t w, uint16_t h, uint16_t d, uint8_t levels, uint16_t type, TeraMipLevel* out);

}  // namespace hr::port::terrain
