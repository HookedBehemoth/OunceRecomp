// STATUS: verified against f_808c3880 0x808c3880..0x808c3984 and f_808c3990 0x808c3990..0x808c3d38 by line on
// 2026-11-27: 0 deviations fixed (operand order through a64_arith, fmadd only at the four fused sites, the fcsel
// conditions, ldrsb / ldrsh / ldrh / ldrb widths); tests/terrain_node_residency seeds 1..3: 0 differ, coverage 299 /
// 299, mutations 8 / 8 caught bitwise (the unfused fmadd by the fused cases).
//
// The residency bitset tera_ground_select / tera_ground_node_test read (TeraResidency +0 / +8, ground_select.h) is
// computed, not streamed: f_80a3b500 (the residency update, from f_80a3bd70 under tera_view_update) clears the current
// bitset and fills it through the residency's functor (TeraResidency +0x228, vtable 0x84c77b08, capture +0x230 = the
// tera view) when its vfunc +8 (f_83ab6900) returns 1; it then diffs the new words against the previous bitset and
// requests / drops the streamed resources per changed bit (f_80a3b380 / f_80a3b210 for word 0, f_80a3a6a0 for word 1;
// streaming, handed over). This file ports the fill:
//
// tera_residency_fill = the functor's vfunc +0 f_808c3880 (65 instructions; x0 = the functor, x1 = the bitset, x2 =
// the scene, x3 = the eye; the port takes the functor's view): builds TeraResidencyContext on its stack and, when the
// scene has a root, calls f_808c3990(s0 = view +8, &context, root, centre = view +0, index = ~max(view +0x40, -1)).
//
// tera_residency_mark = f_808c3990 (234 instructions, recursive). Per node, with index i (the level index into the
// view's LOD range pairs at view +0x4c):
//   i < 1: k = 1.
//   otherwise: the node's height range is the view's [lo, hi] (view +0x2c / +0x30) scaled by the resource of the
//   context descriptor's slot (int16 +0x1c / +0x1e, scvtf #14; no resource: 0 / 1) with fmadd; the node's box is
//   centre +- size / 2 (x, z) and that height range (y), each pair ordered by fcsel mi; the eye is clamped into the
//   box in x and z (fcsel gt, then mi), and in y only when context +0x44 == 1 (else dy is ey - ey).
//   size < min_size (mi): k = 0. Otherwise d = sqrt(dx^2 + dz^2 + dy^2 by fmul / fmadd / fmadd) + context +0x40, and
//   d > range[i - 1].end returns without marking (gt). With n = context +0x34: n == 0 gives k = (d <= range[i].end,
//   le: NaN too); otherwise k is the largest j in n..1 with d < range[i + j - 1].end (mi), 0 when none (a negative n
//   returns at the first mi).
//   Marking: with s = i - level + k, word 0 gets the bit of the ancestor max(n - s, 0) levels up (at most level,
//   signed), word 1 the bit of the ancestor max(context +0x38 - s, 0) levels up (at most level, unsigned); a bit id
//   sits at byte (id >> 2) & 0x3ff0 (word 0) or ((id >> 2) | 8) & 0x3ff8 (word 1), bit id mod 64.
//   k != 0 and context +8 > level (unsigned): the four children (+0x20..+0x38; the node itself where null) with
//   size / 2, index i + 1 and the centres centre + (-+, -+) size / 4, in the order (-,-), (+,-), (-,+), (+,+).
//
// Which flag is what (C, every writer traced): TeraNode bits kHasData (+0 bit 7) is file data (tera_scene_load_tscb:
// the area record's +0x40 byte; f_80a36ff0 sets it on every intermediate node); the residency bitsets are computed
// here; a resource's readiness (+8 data, +0x14 bit 2, +0x18 state) is streaming state (the stream manager
// [g_84eb0cf8] + 0x80; f_80a34820 sets state 0x40000000 at teardown), handed over from captures.
#pragma once

#include <cstddef>
#include <cstdint>

#include "port/terrain/ground_select.h"

namespace hr::port::terrain {

/// f_808c3880's stack block (sp + 8), the context f_808c3990 reads
struct TeraResidencyContext {
    uint64_t* bits;                     // +0x00 (the bitset being filled: x1)
    int32_t max_level;                  // +0x08 (min(scene +7, sxtb view +0x36), signed; compared unsigned)
    float min_size;                     // +0x0c (view +0x48; at most 0x35a00000 = 1.25 x 2^-20 becomes that, ls: NaN kept)
    const float* ranges;                // +0x10 (view + 0x4c: {start, end} pairs by level index)
    const TeraDescriptor* descriptor;   // +0x18 (the scene's first descriptor with id == view +0xe8, else the default)
    float height_lo;                    // +0x20 (view +0x2c)
    float height_hi;                    // +0x24 (view +0x30)
    float eye[3];                       // +0x28
    int32_t span;                       // +0x34 (sxtb view +0x34: the range count and word 0's ancestor offset)
    int32_t span_second;                // +0x38 (sxtb of the smaller unsigned byte of view +0x34 / +0x35: word 1's)
    int32_t unk_3c;                     // +0x3c (max(view +0x40, -1) + 1; not read by f_808c3990)
    float distance_bias;                // +0x40 (view +0xcc)
    uint8_t vertical_clamp;             // +0x44 (view +0x3a; 1: the eye's y is clamped into the box)
};
static_assert(offsetof(TeraResidencyContext, max_level) == 0x08);
static_assert(offsetof(TeraResidencyContext, ranges) == 0x10);
static_assert(offsetof(TeraResidencyContext, descriptor) == 0x18);
static_assert(offsetof(TeraResidencyContext, height_lo) == 0x20);
static_assert(offsetof(TeraResidencyContext, eye) == 0x28);
static_assert(offsetof(TeraResidencyContext, span) == 0x34);
static_assert(offsetof(TeraResidencyContext, span_second) == 0x38);
static_assert(offsetof(TeraResidencyContext, distance_bias) == 0x40);
static_assert(offsetof(TeraResidencyContext, vertical_clamp) == 0x44);
static_assert(sizeof(TeraResidencyContext) == 0x48);

/// f_808c3880's context build (B0..B3, B7..B9): the view is the functor's +8 (the tera view, read as bytes)
TeraResidencyContext tera_residency_context(const uint8_t* view, uint64_t* bits, const TeraScene* scene,
                                            const float eye[3]);
/// f_808c3880 (the residency functor's vfunc +0): the context, then the root's marking when the scene has a root
void tera_residency_fill(const uint8_t* view, uint64_t* bits, const TeraScene* scene, const float eye[3]);
/// f_808c3990 (s0 = size, x0 = the context, x1 = the node, x2 = its centre {x, z}, w3 = the level index)
void tera_residency_mark(float size, const TeraResidencyContext* ctx, const TeraNode* node, const float centre[2],
                         int32_t index);

// The default descriptor g_84eb0920 comes through ground_select.h's hook tera_default_descriptor.

}  // namespace hr::port::terrain
