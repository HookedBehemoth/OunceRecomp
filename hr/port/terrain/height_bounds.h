// Verified against f_83a71270, f_802fa780, f_802fa900, f_83a71300 (format 0x14), f_83a72dc0 and f_83a72a40 by line on
// 2026-11-27: 0 deviations fixed (and by differential test, hr/port/tests/terrain_height_bounds/).
//
// A height resource's hierarchical bounds: the min / max pyramid that tera_ground_node_test reads (TeraResourceData
// +0x4d8 .. +0x6c8, ground_select.h) and the resource's own height range (TeraResource +0x1c / +0x1e). Ports:
// f_83a71270 (34 instructions: the pyramid's level offsets and size), f_802fa780 (96: the data's CPU image header,
// level 0), f_802fa900 (61: the pyramid's levels 1.. of that header), f_83a71300 (1484: the pyramid from the CPU
// texels; the format 0x14 path and the level reduction), f_83a72dc0 (34: the resource's range from its file record)
// and f_83a72a40 (212: a resource's range from its pyramid top and its children's ranges).
//
// The chain (C from the code):
//   1. The HeightMapResource type object (tera_resource_create 0x80a36820: vtable [g_84cd9050] + 0x10, 0x84c76fd0)
//      is the descriptor's +0x38. Its vfunc +0x48 (f_83a71270) runs from f_80a33220 (the descriptor's sizes, 0x80a33464)
//      with x1 = descriptor +0x20: +0x20 = 4 (alignment), +0x24 = the pyramid's size, and the level offsets at type
//      +0x08 + 4k (15 words: level k of n >> (k + 1) texels square, 4 bytes each; the unused words the size).
//   2. A data object's set-up (f_802fa070, 0x802fa5bc..0x802fa610) stores +0x4c0 (the CPU texels), +0x4c8 (the
//      pyramid) and +0x4d0 = descriptor +0x1c, then the type's vfunc +0x30 (f_802fa900 for HeightMapResource; f_802fa780
//      without a type) fills a 0x1e8-byte header on the stack; +0x4d8 = its half-word +0, +0x4e0..+0x6c0 = its +8..+0x1e8,
//      +0x4da = its half-word +2.
//   3. The pyramid: terrain_tile_load 0x80c17040 calls the type's vfunc +0x50 (f_83a71300, 0x80c17688) with the CPU
//      texels it decoded or copied (the TARB part at +0x1c; the hght files have no part at +0x24) when the descriptor's
//      +0x24 is not 0, then sets data +0x4d4 |= 0xa. For a polished tile (resource +0x14 bit 5, from the area file
//      record's +6 bit 0: tera_area_file_resource 0x808fa324) terrain_tera_polish 0x80d7e090 reads the GPU texels back
//      (terrain_polish_readback 0x83a6d170), which calls it through f_83a6fec0 (0x83a6d364: x1 = data +0x4c8, x2 = data
//      +0x4c0; f_83a6fec0 tail-calls the descriptor +0x38 type's vfunc +0x50 with x3 = x2, w2 = desc +0x24, w4 = desc
//      +0x1c, x5 = desc, or returns 0 without a type or with +0x24 = 0).
//   4. A resource's range: tera_area_file_resource 0x808fa364 calls the type's vfunc +0xa0 (f_83a72dc0) with the area
//      file record when the resource is made: +0x1c = floor(record +0x20 x 2^14), +0x1e = ceil(record +0x24 x 2^14),
//      saturated to int16. f_83a72a40 (vfunc +0x78) widens a node's range by its pyramid top and its four children's.
//      U: f_83a72a40's caller. No bl / b to it; its three pointers are vtable slots (0x84c77048, 0x84c77130,
//      0x84c779e0). A scan of the whole image for `ldr xT, [xN, #0x78]` followed within 7 instructions by blr / br xT
//      (1369 blr, 114 br) found no site with x0 loaded from a +0x38 field and x2 = that base (the descriptor's type),
//      and the terrain-range sites (0x808f822c / 0x808f833c / 0x808f8590 / 0x808f86ec: x0 = [x20 +0x10];
//      0x83a52554: w1 = 0; 0x83a69e24; 0x80c264d8: x1 = sp +0xb0) do not take (type, node, desc, job).
//
// The header (f_802fa780 / f_802fa900; the fields as TeraResourceData reads them from +0x4d8): byte +0 = the
// descriptor's layer count ((+6 >> 12 & 7) + 1, so never 0: tera_ground_node_test's bias (ldrb +0x4d8; cmp #0; csel eq
// at 0x807fb25c..0x807fb278) is not taken; every TeraResource type vtable at 0x84c76f18..0x84c779b8 has +0x30 =
// f_802fa780 or f_802fa900, and f_802fa070 calls f_802fa780 without a type), byte +1 = the level count, half-word +2 =
// the level mask; level 0 (+8) = the CPU texels: size (n + 2b)^2 x
// stride, the format (descriptor +5, 0x30..0x59 through the table at g_83f8ce48), the format table's byte +8 as the
// stride, dims n + 2b, scale n, offsets b / n; level k >= 1 = pyramid level k - 1: texels [data +0x4c8] + offset k - 1,
// size (n >> k)^2 x 4, format 0x15, stride 4, dims and scale n >> k, offsets 0 / (n >> k) (+0). n = descriptor +2, b =
// descriptor +4. A texel of the pyramid is {u16 max, u16 min} of the height in 0..1 x 65535; level 0's texel (x, y)
// covers the 3 x 3 texels (b + 2x .. b + 2x + 2, b + 2y .. b + 2y + 2) of the CPU texels, a level above takes the 2 x 2
// texels below.
//
// OoT: the height descriptors are format 0x14 (C: f_80a34dd0 maps 0x40 to 0x14 (0x80a34ddc: case 0x20 -> 0x80a34e4c),
// and tera_scene_load_tscb stores its result to the descriptor's +5 (0x80a352a8); I (the files, not re-read here): the
// tscb type's +0x20 is 0x40 in all 25 TerrainArc/*.tscb), 256 texels with a border of 2: the pyramid has 8 levels
// (128 .. 1), 87380 bytes. The pyramid fill's format check is per texel (0x83a71490: cmp w8, #0x14; b.ne 0x83a7167c),
// so the hand-over below takes the whole call for any other mapped format.
// Not ported (U for OoT): f_83a71300's other formats (0x83a7167c..: the integer, normalised and half formats through
// its jump table); the port hands them to tera_height_bounds_build_engine.
#pragma once

#include <cstdint>

#include "port/terrain/ground_select.h"

namespace hr::port::terrain {

/// f_83a71270's x1 (descriptor +0x20): the alignment, the size
struct TeraBoundsLayout {
    uint32_t align;     // +0x0
    uint32_t size;      // +0x4
};

/// f_83a71270 (type, layout, descriptor): layout = {4, the pyramid's size}; the level offsets at type +8 (15 words)
void tera_height_bounds_layout(uint8_t* type, TeraBoundsLayout* layout, const uint8_t* desc);
/// f_802fa780 (x0 unused, header, data, descriptor): the header's level 0 (the CPU texels); returns level 0's size
uint32_t tera_cpu_image_header(uint8_t* header, const uint8_t* data, const uint8_t* desc);
/// f_802fa900 (type, header, data, descriptor): f_802fa780, then the pyramid's levels when n >= 2
void tera_height_bounds_header(const uint8_t* type, uint8_t* header, const uint8_t* data, const uint8_t* desc);
/// f_83a71300 (type, out, size, texels, cpu size, descriptor): the pyramid; returns 1
uint32_t tera_height_bounds_build(const uint8_t* type, uint8_t* out, uint32_t size, const uint8_t* texels,
                                  uint32_t cpu_size, const uint8_t* desc);
/// f_83a72dc0 (type, resource, area file record): the resource's range from the record's +0x20 / +0x24; returns 1
uint32_t tera_height_range_from_record(TeraResource* res, const uint8_t* record);
/// f_83a72a40 (type, node, descriptor, x3): the node's resource of the descriptor's slot gets the range of its
/// pyramid top and its children's resources of that slot
void tera_height_range_merge(const uint8_t* type, TeraNode* node, const uint8_t* desc, uint8_t* x3);

// ---- engine functions the integration defines ----

/// g_83f47b44 + 21 x format (ground_select.h)
const uint8_t* tera_texture_format_info(uint32_t format);
/// f_83a71300 for a format the port does not take (mapped format != 0x14): the engine's function as a whole
uint32_t tera_height_bounds_build_engine(const uint8_t* type, uint8_t* out, uint32_t size, const uint8_t* texels,
                                         uint32_t cpu_size, const uint8_t* desc);
/// f_83ac87d0 ([[g_84eb0cf8] + 0x80], address): bit 0 of its result
uint32_t tera_resident_test(uint64_t address);
/// f_8093dc50 (the 0x20-byte block: x3's +0x00 (8), +0x08 (4; +0x0c the stack's), +0x10 (16))
void tera_range_job_post(const uint8_t* block);

}  // namespace hr::port::terrain
