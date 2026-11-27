// STATUS: verified against g_83f47b44 (95 x 21 bytes, 0x83f47b44..0x83f4830e), the accessors f_8353e280..f_8353e480 and
// the inline row index (0x807fb4f4, 0x809f1ec0, 0x802fa7d8) by line on 2026-11-27: 0 deviations fixed (the table end in
// the comments corrected); tests/terrain_texture_format seeds 1..3: 0 differ, coverage 100 / 100, mutations 12 / 12.
//
// The texture format table g_83f47b44: 95 rows of 21 bytes (formats 0x00..0x5e; the image continues at 0x83f48310
// with an unrelated word table after one zero pad byte, C). The engine never calls a function for the row: each
// reader inlines `g_83f47b44 + 21 * format` (ubfiz x8, x0, #2, #0x20; add x8, x8, w0, uxtw; lsl x8, x8, #2; add x8, x8,
// w0, uxtw: the format zero-extended, the product 64-bit), as do the one-byte accessors f_8353e280 (+8), f_8353e2b0
// (+w1, sxtw), f_8353e2e0 (+0xa), f_8353e310 (+0xb), f_8353e340 (+0xd), f_8353e370 (+0xe), f_8353e3a0 (+0x12),
// f_8353e3f0 (+0x10), f_8353e420 (+0x11) and f_8353e480 (+0x13). The port: the table as a constant (kTeraTextureFormats),
// tera_texture_format_offset (the inline index) and tera_texture_format_entry (the row).
//
// The fields the terrain code reads (C, every g_83f47b44 reference in the terrain functions):
//   +0x08 texel_bytes      tera_cpu_image_header 0x802fa7ec: level 0's stride and its size (n + 2b)^2 x stride;
//                          f_80a33220 0x80a334e8: the descriptor's +0x1c (the CPU image's size) = dims^2 x it.
//   +0x0a block_compressed tera_normalmap_draw 0x809f1ed4 and f_809f3900 0x809f39e0: == 1 draws through a temporary
//                          target (normalmap_draw.h). The name is I: the rows with 1 are exactly 0x30..0x59, whose
//                          +0x13 / +0x14 hold 4..12 (block sizes) and whose +0..+3 are 0.
//   +0x0d float_texels     tera_ground_node_test 0x807fb508 (the sampler's +0xa) and f_80a3c690 0x80a3c8a4 (w3):
//                          bit 0 set reads the height texels as float, clear as u16 / 65535 (height_sample.cpp B1).
// The other bytes have no terrain reader; they are unk_ with their offsets.
#pragma once

#include <cstddef>
#include <cstdint>

namespace hr::port::terrain {

/// One row of g_83f47b44 (21 bytes)
struct TeraTextureFormatInfo {
    uint8_t unk_00[8];                  // +0x00
    uint8_t texel_bytes;                // +0x08 (the stride of one texel, or of one block)
    uint8_t unk_09;                     // +0x09
    uint8_t block_compressed;           // +0x0a (1: the normal map draws through a temporary target)
    uint8_t unk_0b;                     // +0x0b
    uint8_t unk_0c;                     // +0x0c
    uint8_t float_texels;               // +0x0d (bit 0: float texels)
    uint8_t unk_0e[7];                  // +0x0e .. +0x14
};
static_assert(sizeof(TeraTextureFormatInfo) == 21);
static_assert(offsetof(TeraTextureFormatInfo, texel_bytes) == 0x08);
static_assert(offsetof(TeraTextureFormatInfo, block_compressed) == 0x0a);
static_assert(offsetof(TeraTextureFormatInfo, float_texels) == 0x0d);
static_assert(offsetof(TeraTextureFormatInfo, unk_0e) == 0x0e);

inline constexpr uint32_t kTeraTextureFormatCount = 95;
/// g_83f47b44 (the image's bytes)
extern const TeraTextureFormatInfo kTeraTextureFormats[kTeraTextureFormatCount];

/// The inline row index: 21 x format, the format zero-extended, 64-bit
uint64_t tera_texture_format_offset(uint32_t format);
/// g_83f47b44 + 21 x format (formats past 0x5e give the engine's address past the table, as the engine does)
const TeraTextureFormatInfo* tera_texture_format_entry(uint32_t format);

}  // namespace hr::port::terrain
