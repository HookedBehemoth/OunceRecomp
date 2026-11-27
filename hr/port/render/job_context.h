// UNVERIFIED (line verification pending; tested by emulation: hr/port/tests/job_context)
//
// Ports: render_job_record 0x80084de0's job context setup, 0x80085560..0x80085b8c with its out-of-line blocks
// 0x8008666c..0x80086674, 0x800865dc..0x800865e4, 0x800869a4..0x800869ac, 0x8008699c..0x800869a0, 0x80086c68..
// 0x80086c8c, 0x80086d2c..0x80086d58, 0x80086d94..0x80086dac, 0x80086ebc..0x80086f64, 0x80086ff0..0x80086ffc (about 400
// instructions inside the 6516-instruction function). Two parts:
//   job_viewport_set: 0x80085560..0x800855a8, the three NVN calls (scissor, viewport, depth range); the rectangle is
//     computed before 0x80085560 (0x800854a0.., not ported);
//   job_context_setup: 0x800855ac..0x80085b8c, the draw context ctx = sp+0x108 (0x180 bytes, JobContext). It ends
//     where the pass observer's enabled test starts (0x80085b90..0x80085ba8, then 0x800869b0..: the observer of
//     record_loop_plain.h, not ported here); the job mask (render/job_record.h job_mask_compute, 0x80085bac) follows.
//
// Translation unit: render/job_record (render_job_record 0x80084de0; the render/ neighbourhood 0x8007fe60..0x800acf98).
// Likely original unit (I): the render job recorder.
//
// Registers: x25 = the pass key K ([sp+0xc8]), x27 = the pass P ([sp+0x98]; the command buffer before 0x800855ac),
// x28 = the job holder ([sp+0x88]), x20 = K+0x18 (the pass word; returned updated: job_context_setup's result).
// The setup:
//   flags = q K+0x18; mode = (flags >> 20 & 4) | (flags >> 16 & 8) | 0x10 / 0x20 when the selector (1 when flags bit
//     21, else b P+9) is 1 / 2: ctx+0x3a;
//   the blend colour source: K+0x3c when flags bit 15 (before the next step), else P+0x550; flags |= 0x8000 when the
//     selector is 1 or 2; |= 0x50000 when h P+0xc bit 3;
//   the pass word ctx+0 = flags | (b [view i]+0x46a bit 2) << 4, view i = P.views + 0x480·i, i = w K+8 when below
//     w P+0x10 else 0 (smaddl);
//   the constants (the class / group binds' resets, record_loop_plain.h StateBindContext): depth func 4 / 7 (pass word
//     bit 6), the blend targets 8 · (s, s, d, d, 1, 1) with (s, d) by flags bit 15 / 14 / 13 ((0x61, 0x64), (2, 2),
//     (9, 1)) else (5, 6) and target 0's src alpha 1 when flags bit 16;
//   the channel mask ctx+0x70 = (q K+0x20 when its bit 32, else q P+0x5c8) & (0xffffffff / 0x77777777 / 0x88888888 /
//     0 by the pass byte and flags bits 7, 8, 9, 11) | 1 << 32;
//   ctx+0x5c flags: 0x7c unless pass word bit 32 or b P+0xa bit 2; 0x80; 0x200 when pass word bit 20 or h P+0xc bit
//     2; 0x80000 when h P+0xc bit 8; 0x100 when the view (b K+8) is set, h P+0xc bit 1, h [view]+0x468 bit 4 and pass
//     word bit 28 clear;
//   when w K+8 != 0xff: ctx+0x63 = b K+8, [view b]+0x46a |= 1 (b = the byte, umaddl; out of range: 0), ctx+0x30 =
//     view b + 0x3e0, ctx+0xe8 = [view b+0x2d0] when h P+0xc bit 4 (else 0), ctx+0x54 = w [view b+0x2e8];
//   ctx+0xa0 = (s0·s3, s1·s3, s2·s3, s3) of the blend colour source (fmul, operands in that order);
//   the scratch: ctx+0x168 = slot c's cursor, ctx+0x170 = w slot c'+1 +0 + (w slot c' +8 - w slot c' +0x10) (two core
//     indices, os_core.h; the arena slots of cull/bookkeeping.h);
//   ctx+0x3c = K+0x78..+0x87 (the rectangle x0, y0, x1, y1), ctx+0x4c = fcvtzu(x1 - x0) · fcvtzu(y1 - y0) (0 when x0 >
//     x1 or y0 > y1, fcmp gt: NaN compares false);
//   ctx+0xb8 = when w K+0x14 != -1: entry e = [P+0x450] + 0x18·(w K+0x14 when below w P+0x448, else 0) (smaddl),
//     [[e+8] + 8·(b e+0x10 when below w e, else 0)];
//   ctx+0x68 = w K+0x4c unless flags bit 1; ctx+0x6c = w K+0x4c when flags bit 31.
// Bytes ctx+0x14, +0x65..+0x67, +0xb4, +0xcc, +0x15f, +0x164 are not written (left as they were).
//
// Exactness: fmul through a64::fmul; fcvtzu saturating (NaN 0); the view index is sign-extended for the first two
// lookups (smaddl) and zero-extended for the byte ones (umaddl); the 32-bit csel constants are zero-extended (mov w).
#pragma once

#include <cstddef>
#include <cstdint>

#include "port/cull/bookkeeping.h"
#include "port/render/job_record_types.h"

namespace hr::port::render {

/// K, the pass key as the setup reads it (exact offsets; render/job_record_types.h PassKey is the draw path's subset)
struct JobKey {
    uint32_t item_mask;              // +0x00: ctx+0x08
    uint32_t pass_byte;              // +0x04: its low byte: ctx+0x39
    uint32_t view_index;             // +0x08: ctx+0x63 (0xff: none)
    uint32_t unk_0c;
    uint32_t unk_10;                 // +0x10: ctx+0x0c
    int32_t table_index;             // +0x14: -1: none; P+0x450's entry
    uint64_t pass_flags;             // +0x18: x20
    uint64_t channel_mask;           // +0x20: taken when bit 32 is set
    uint32_t unk_28;                 // +0x28: ctx+0x61 (low byte)
    uint32_t unk_2c;                 // +0x2c: ctx+0x10
    uint32_t slot_override;          // +0x30: ctx+0x62 (low byte)
    uint32_t pass_kind;              // +0x34: ctx+0x9c
    uint32_t cascade;                // +0x38: ctx+0x64 (low byte)
    uint32_t blend_color[4];         // +0x3c: the float bits (with pass_flags bit 15)
    uint32_t state_class_mask;       // +0x4c: ctx+0x68 / +0x6c
    uint8_t unk_50[0x28];
    uint32_t rect[4];                // +0x78: x0, y0, x1, y1 (float bits)
    uint8_t unk_88[0x1c];
    uint32_t depth_range[2];         // +0xa4: near, far (float bits)
    uint32_t unk_ac;
};
static_assert(offsetof(JobKey, pass_flags) == 0x18);
static_assert(offsetof(JobKey, state_class_mask) == 0x4c);
static_assert(offsetof(JobKey, rect) == 0x78);
static_assert(offsetof(JobKey, depth_range) == 0xa4);

/// A view of the pass (0x480 bytes, P.views + 0x480·i; render/job_record_types.h PassView)
struct JobPassView {
    uint8_t unk_000[0x2d0];
    uint64_t occluder;               // +0x2d0
    uint8_t unk_2d8[0x10];
    int32_t occluder_index_threshold;   // +0x2e8
    uint8_t unk_2ec[0x17c];
    uint16_t flags_468;              // +0x468: bit 4
    uint8_t flags;                   // +0x46a: bit 2 into the pass word's bit 6; bit 0 set by the setup
    uint8_t unk_46b[0x15];
};
static_assert(offsetof(JobPassView, flags_468) == 0x468);
static_assert(sizeof(JobPassView) == 0x480);

/// An entry of P+0x450 (0x18 bytes; meaning unknown)
struct JobPassTableEntry {
    uint32_t count;                  // +0x00
    uint32_t unk_04;
    const uint64_t* items;           // +0x08
    uint8_t index;                   // +0x10
    uint8_t unk_11[7];
};
static_assert(sizeof(JobPassTableEntry) == 0x18);

/// P, the render pass as the setup reads it (exact offsets up to +0x5d0; render/job_record_types.h RenderPass)
struct JobPass {
    uint8_t unk_00[8];
    uint8_t view_slot;               // +0x08: ctx+0x38
    uint8_t mode_select;             // +0x09: 1 / 2: ctx+0x3a bits 0x10 / 0x20
    uint8_t queue_flags;             // +0x0a: bit 2: no 0x7c
    uint8_t unk_0b;
    uint16_t flags;                  // +0x0c: bits 1, 2, 3, 4, 8
    uint16_t unk_0e;
    uint32_t view_count;             // +0x10
    uint32_t unk_14;
    JobPassView* views;              // +0x18
    uint8_t unk_20[0x428];
    uint32_t table_count;            // +0x448
    uint32_t unk_44c;
    const JobPassTableEntry* table;  // +0x450
    uint8_t unk_458[0x68];
    uint16_t unk_4c0;                // +0x4c0: ctx+0xb0
    uint8_t unk_4c2[0x8e];
    uint32_t blend_color[4];         // +0x550 (float bits)
    uint8_t unk_560[0x68];
    uint64_t channel_mask;           // +0x5c8
};
static_assert(offsetof(JobPass, table_count) == 0x448);
static_assert(offsetof(JobPass, unk_4c0) == 0x4c0);
static_assert(offsetof(JobPass, blend_color) == 0x550);
static_assert(offsetof(JobPass, channel_mask) == 0x5c8);

/// ctx = sp+0x108, the job's draw context (exact layout; render::DrawContext and record_loop_plain.h StateBindContext
/// name the fields the draw path and the binds use)
struct JobContext {
    uint64_t pass_word;              // +0x000
    uint32_t item_mask;              // +0x008: K+0
    uint32_t unk_0c;                 // +0x00c: K+0x10
    uint32_t unk_10;                 // +0x010: K+0x2c
    uint32_t unk_14;                 // (not written)
    uint64_t pass;                   // +0x018: P
    uint64_t pass_20;                // +0x020: P+0x20
    uint64_t job;                    // +0x028: the holder
    uint64_t view_block;             // +0x030: view + 0x3e0 (0: none)
    uint8_t view_slot;               // +0x038
    uint8_t pass_byte;               // +0x039
    uint8_t unk_3a;                  // +0x03a: the mode
    uint8_t geometry_mode;           // +0x03b: 0
    uint32_t rect[4];                // +0x03c: K+0x78 (float bits)
    uint32_t rect_area;              // +0x04c
    int32_t triangle_count;          // +0x050: 0
    int32_t occluder_index_threshold;   // +0x054
    uint8_t polygon_offset_mode;     // +0x058: 0
    uint8_t group_bits;              // +0x059: 0
    uint8_t state_class;             // +0x05a: 0xff
    uint8_t state_group;             // +0x05b: 0xff
    uint32_t flags;                  // +0x05c
    uint8_t unk_60;                  // +0x060: 0xff
    uint8_t unk_61;                  // +0x061: K+0x28
    uint8_t slot_override;           // +0x062: K+0x30
    uint8_t view_index;              // +0x063: K+8 (0xff: none)
    uint8_t cascade;                 // +0x064: K+0x38
    uint8_t unk_65[3];               // (not written)
    uint32_t state_class_mask;       // +0x068
    uint32_t unk_6c;                 // +0x06c
    uint32_t channel_mask;           // +0x070
    uint32_t unk_74;                 // +0x074: 1
    uint64_t unk_78[4];              // +0x078: -1
    int32_t unk_98;                  // +0x098: -1
    uint32_t pass_kind;              // +0x09c: K+0x34
    uint32_t blend_color_source[4];  // +0x0a0 (float bits)
    uint16_t unk_b0;                 // +0x0b0: P+0x4c0
    uint16_t unk_b2;                 // +0x0b2: 0
    uint32_t unk_b4;                 // (not written)
    uint64_t table_item;             // +0x0b8: 0, or P+0x450's item
    uint64_t render_disabled;        // +0x0c0: 0
    int32_t unk_c8;                  // +0x0c8: -1
    uint32_t unk_cc;                 // (not written)
    uint64_t unk_d0[3];              // +0x0d0: 0
    uint64_t occluder;               // +0x0e8
    uint8_t depth_test;              // +0x0f0: 1
    uint8_t depth_write;             // +0x0f1: 1
    uint8_t unk_f2;                  // +0x0f2: 0
    uint8_t stencil_test;            // +0x0f3: 0
    uint32_t blend_targets;          // +0x0f4: 0
    uint32_t blend_color[4];         // +0x0f8: 1.0f (bits)
    uint32_t unk_108;                // +0x108: 0
    int32_t bound_channel_mask;      // +0x10c: -1
    uint32_t stencil_ref;            // +0x110: 0
    int32_t stencil_value_mask;      // +0x114: -1
    uint8_t blend[8][6];             // +0x118: record_loop_plain.h BlendTarget
    uint32_t offset_factor;          // +0x148: 0
    uint32_t offset_units;           // +0x14c: 0
    uint32_t offset_clamp;           // +0x150: 0
    uint8_t depth_func;              // +0x154: 4 / 7
    uint8_t cull_face;               // +0x155: 2
    uint8_t unk_156;                 // +0x156: 5
    uint8_t stencil[4];              // +0x157: 1 (fail, depth fail, depth pass, func)
    uint8_t polygon_mode;            // +0x15b: 2
    uint8_t polygon_mode_last;       // +0x15c: 2
    uint8_t polygon_offset_enables;  // +0x15d: 0
    uint8_t depth_clamp;             // +0x15e: 0
    uint8_t unk_15f;                 // (not written)
    int32_t unk_160;                 // +0x160: -1
    uint32_t unk_164;                // (not written)
    uint64_t scratch;                // +0x168: the per-core scratch
    uint32_t scratch_size;           // +0x170
    uint32_t unk_174;                // +0x174: -1
    uint64_t unk_178;                // +0x178: [sp+0xc0] (the caller's; meaning unknown)
};
static_assert(offsetof(JobContext, rect) == 0x3c);
static_assert(offsetof(JobContext, flags) == 0x5c);
static_assert(offsetof(JobContext, channel_mask) == 0x70);
static_assert(offsetof(JobContext, occluder) == 0xe8);
static_assert(offsetof(JobContext, blend) == 0x118);
static_assert(offsetof(JobContext, depth_func) == 0x154);
static_assert(offsetof(JobContext, scratch) == 0x168);
static_assert(sizeof(JobContext) == 0x180);

/// The other inputs
struct JobContextInputs {
    uint64_t job = 0;                       // x28 ([sp+0x88]): the holder
    uint64_t unk_c0 = 0;                    // [sp+0xc0]
    const cull::ArenaSlot* slots = nullptr; // [[g_84cb5a10]]
    uint32_t core_tls_slot = 0;             // w[[g_84ca78d0]]
};

/// HOOK [[g_84cada90]] (nvnCommandBufferSetScissor; 0x80085568)
void command_set_scissor(uint64_t cmd, int32_t x, int32_t y, int32_t w, int32_t h);
/// HOOK [[g_84cae7d8]] (nvnCommandBufferSetViewport; 0x80085590)
void command_set_viewport(uint64_t cmd, int32_t x, int32_t y, int32_t w, int32_t h);
/// HOOK [[g_84cad9e0]] (nvnCommandBufferSetDepthRange; 0x800855a8)
void command_set_depth_range(uint64_t cmd, float n, float f);

/// 0x80085560..0x800855a8: scissor and viewport (x = w19, y = w24, w = w28, h = w23), the depth range K+0xa4
void job_viewport_set(uint64_t cmd, int32_t x, int32_t y, int32_t w, int32_t h, const JobKey& key);

/// 0x800855ac..0x80085b8c: fills ctx (in place; see the header for the bytes left), sets the view's +0x46a bit 0;
/// returns x20, the pass flags updated
uint64_t job_context_setup(JobContext& ctx, const JobPass& pass, const JobKey& key, const JobContextInputs& in);

/// The draw path's DrawContext values of ctx (the pointers are the caller's: pass, job, occluder, scratch)
void draw_context_values(DrawContext& out, const JobContext& ctx);

}  // namespace hr::port::render
