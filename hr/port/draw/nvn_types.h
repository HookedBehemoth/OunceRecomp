// Verified against 0x812c3480..0x812c348c, 0x812c3490..0x812c34dc (the vfx binds' additions) by line on 2026-11-27: 0
//   deviations fixed; table g_83e79c9c read from the image (stages 0..8; hr/port/tests/vfx_bind/ kinds 14 / 15)
// Verified against 0x812c3470 .. 0x812c347c, 0x812c34e0 .. 0x812c34ec, 0x812c3500 by line on 2026-11-27: 0 deviations
//   fixed (on the literal form, hr/port/rjr_submesh_draw.{h,cpp}; this file is its readability pass, object code
//   identical: work/handover/tools/port_neutral.py). Tables read from the image: g_83e79c60, g_83e7a994.
//
// Translation unit: 0x812c3470..0x812c3500, three tiny functions side by side (nvn_primitive_from_g3d,
// nvn_index_type_from_g3d, the address pass-through 0x812c3500), far from their caller draw_elements_instanced
// 0x8008f840. Likely original unit (I): the g3d -> NVN enum conversion helpers of the graphics backend.
//
// The g3d -> NVN enum conversions draw_elements_instanced runs before nvnCommandBufferDrawElementsInstanced. The
// functions are header-inline: their one caller (render/job_record.cpp) compiles them inline, as the literal form did.
// 0x812c3500 returns its first argument (an index buffer address) unchanged and has no port of its own.
//
// Tables (I: read from the data, 0x83e79c60 / 0x83e7a994): primitive {0, 1, 3, 4, 5, 0xa, 0xb, 0xc, 0xd, 0xe} for g3d
// 0..9; index type {0, 1, 2} for 0..2. Unknown (rule C): an index past a table (the code reads the next data, no
// bound).
#pragma once

#include <cstdint>

namespace hr::port::draw {

/// g_83e79c60: the NVN draw primitive of a g3d primitive 0..9
inline constexpr uint32_t kNvnPrimitiveFromG3d[10] = {0, 1, 3, 4, 5, 0xa, 0xb, 0xc, 0xd, 0xe};
/// g_83e7a994: the NVN index type of a g3d index format 0..2 (log2 of the index size)
inline constexpr uint32_t kNvnIndexTypeFromG3d[3] = {0, 1, 2};

/// nvn_primitive_from_g3d 0x812c3470: g3d primitive -> NVN draw primitive (unknown: prim >= 10)
inline uint32_t nvn_primitive_from_g3d(uint32_t prim) { return kNvnPrimitiveFromG3d[prim]; }   // 0x812c3478
/// nvn_index_type_from_g3d 0x812c34e0: g3d index format -> NVN index type (unknown: fmt >= 3)
inline uint32_t nvn_index_type_from_g3d(uint32_t fmt) { return kNvnIndexTypeFromG3d[fmt]; }   // 0x812c34e8

/// g_83e79c9c: the NVN shader stage of a g3d stage 0..8 (I: read from the data; the next table starts after 9 words)
inline constexpr uint32_t kNvnShaderStageFromG3d[9] = {0, 3, 4, 2, 1, 5, 8, 6, 7};
/// nvn_shader_stage_from_g3d 0x812c3480: g3d stage -> NVN shader stage (ldr w0, [x8, w0, uxtw #2]; unknown: >= 9)
inline uint32_t nvn_shader_stage_from_g3d(uint32_t stage) { return kNvnShaderStageFromG3d[stage]; }
/// nvn_stage_bits_from_g3d 0x812c3490: g3d stage bits -> NVN stage bits, bit by bit (the same permutation as the
/// table: g3d bit 0 -> 0, 1 -> 3, 2 -> 4, 3 -> 2, 4 -> 1, 5 -> 5, 6 -> 8, 7 -> 6, 8 -> 7; higher bits dropped)
inline uint32_t nvn_stage_bits_from_g3d(uint32_t bits) {
    uint32_t r = (bits << 2) & 8;                                          // bit 1 -> 3
    r = (r & ~1u) | (bits & 1);                                            // bfxil: bit 0 -> 0
    r = (r & ~0x10u) | (((bits >> 2) & 1) << 4);                           // bfi: bit 2 -> 4
    const uint32_t s1 = bits >> 1;
    r |= (s1 & 4) | ((bits >> 3) & 2) | (bits & 0x20);                     // bit 3 -> 2, 4 -> 1, 5 -> 5
    r = (r & ~0x100u) | (((bits >> 6) & 1) << 8);                          // bfi: bit 6 -> 8
    return r | (s1 & 0x40) | (s1 & 0x80);                                  // bit 7 -> 6, 8 -> 7
}

}  // namespace hr::port::draw
