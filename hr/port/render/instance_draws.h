// Verified against 0x836a9000..0x836b7fe0 and 0x80523890..0x80523cb4 (keys 3, 4, 8, 16, 20, 34, 40, 48 by line, 56
//   and 63 their calls, indices and stores) by line on 2026-11-27: 0 deviations fixed. The key -> function map
//   re-derived from the 446 loops' bl targets of the table 0x84c304a0 (C). All 61 functions emulated (unicorn, every
//   NVN op by its pfn) against this port over 29064 scenarios (null / set blocks, view bit, the context's conditional
//   cache, LOD in / past the count, view slot 1 / 34, per-view 4 / 0xffffffff (the u32 wrap), flag_count above / at /
//   below the slot): identical event logs, the state at each call included (work/re-scratch/p2/verify_inst_draws/:
//   emu.py, port.cpp, scen.py). Every field one width in all 61 (ldrb +0x38 / +0xf / +0x69c, ldrh +0xc / +0x12 /
//   +0x18, w +0x18 / +0x4c / +0x50 / +0xc8 / +0x268), one b.ge each. U: a negative LOD (not emulated; read: b.ge,
//   smaddl / sxtw), the inline NVN forms (the hooks').
//
// Translation unit: 0x836a9000..0x836b7fe0, one engine region: the per-instance draws of the instance loops, one
// template instantiated in key order (60 functions, keys 3..63 without 34), plus key 34's 0x80523890 (an identical
// body the linker kept elsewhere, I). The region directly follows the drawer templates 0x8366d820..0x836a8efc
// (render/instance_drawers.h): the same unit; this file would merge with instance_drawers.* (kept apart only because
// that file was under verification when this one was written). Likely original unit (I): the instanced shape item's
// drawer class, these its per-instance draw member template.
//
// The key (render/instance_drawers.h instance_draw_key): gate | list << 1 | selects << 2, the selects the drawer
// index bits 5..8 (DrawerIndex::kPassQueueBit0, kMaskSel20, kMaskSel40, kMaskSel80). What the bits change (C: the
// 61 bodies; the porter's work/re-scratch/p2/inst_draws/, re-checked in work/re-scratch/p2/verify_inst_draws/: 46
// distinct bodies after register renaming):
//   gate (key bit 0)    occl_gating_a(query, job, view slot, index) first (its result unused)
//   list (bit 1)        the draw: the LOD's precompiled list (command_call_list), else the shape's LOD mesh
//                       (shape_lod_draw, one instance)
//   kPassQueueBit0      without kMaskSel20: the instance's conditional block (Instance::unk_90): conditional render
//                       on its report slot 0 when its view bit is set (InstanceConditional below)
//   kMaskSel20          conditional render on the query block's report at index = blocks_per_view · view slot +
//                       shape index (kPassQueueBit0 then changes nothing: keys 8/12, 9/13, 10/14, 11/15, 24/28,
//                       25/29, 26/30, 27/31, 40/44, 41/45, 43/47, 56/60, 57/61, 58/62 are byte-identical after
//                       renaming, also 59/63; 42/46 differ in block layout and frame only, same events by emulation)
//   kMaskSel40          ResetCounter before, ReportCounter at index after the draw (into the query block)
//   kMaskSel80          ResetCounter before (a second one with kMaskSel40), the block's unk_28 = the context's
//                       unk_4c, ReportCounter at index + the slot count after (after kMaskSel40's)
// A query block of 0 with kMaskSel40 / kMaskSel80 takes the plain path (the conditional, the draw; no query).
// Common to all: the model's blocks-per-view function called (always; its result only used for the index), nothing
// at a LOD at or past the shape's LOD count (signed: b.ge), the LOD's triangles added to the context's count.
//
// The porter's proof (C for the sequences; the operands now C on the emulated grid above): for each of the 61 functions every path
// through its control flow graph (branch outcomes on unchanged registers kept consistent) reduced to its events
// (occl_gating_a, the 0x1e8 call, Reset / Report / SetRenderEnable / SetRenderEnableConditional / CallCommands in
// either form, the inline NVN words or the pfn call, draw_shape_lod, the stores to ctx+0xc0 / +0xc8 / +0x50, the
// block's +0x28 store, the flag byte) equals the path set this template produces for its key (model.py: "mismatching
// keys 0"). Read line by line: keys 3, 4, 5, 8, 16, 20, 24, 32, 36, 40, 48, 52, 56 (the operands: the indices, the
// address products, the cmd sources, the LOD sign).
//
// What a per-instance draw decides: nothing about which submeshes: the whole LOD (shape_lod_draw: all submeshes of
// the LOD mesh Fshp::q18[lod], or the mesh tasks; or the LOD's precompiled list) is drawn once per call; the data is
// the shape resource's (file + load) and the LOD (the loop's: the call's or the visible entry's). The rest is the
// GPU visibility state: conditional render (the context's +0xc0 / +0xc8 cache) and the occlusion counters, with the
// blocks from the instance / view records (game logic: captures).
#pragma once

#include <cstdint>

#include "port/render/instance_drawers.h"
#include "port/render/occlusion_gated_draw_types.h"

namespace hr::port::render {

// ---- the key ------------------------------------------------------------------------------------------------------

/// The key's fields (instance_draw_key): bit 0 the gate, bit 1 the list, bits 2..5 the drawer index bits 5..8
namespace InstanceDrawKeyBits {
constexpr uint32_t kGate = 1u << 0;
constexpr uint32_t kList = 1u << 1;
constexpr int kSelectShift = 2;          // key >> 2 << 5: the selects as drawer index bits
constexpr int kDrawerSelectShift = 5;
}  // namespace InstanceDrawKeyBits

/// The template's parts for key K
template <uint32_t K>
struct InstanceDrawKey {
    static constexpr uint32_t kSelects = K >> InstanceDrawKeyBits::kSelectShift << InstanceDrawKeyBits::kDrawerSelectShift;
    static constexpr bool kGate = (K & InstanceDrawKeyBits::kGate) != 0;
    static constexpr bool kList = (K & InstanceDrawKeyBits::kList) != 0;
    static constexpr bool kQueryConditional = (kSelects & DrawerIndex::kMaskSel20) != 0;
    static constexpr bool kInstanceConditional = (kSelects & DrawerIndex::kPassQueueBit0) != 0 && !kQueryConditional;
    static constexpr bool kCounted = (kSelects & DrawerIndex::kMaskSel40) != 0;         // report at index
    static constexpr bool kCountedOffset = (kSelects & DrawerIndex::kMaskSel80) != 0;   // report at index + slots
    static constexpr bool kQueried = kCounted || kCountedOffset;
    static constexpr bool kIndexed = kQueryConditional || kQueried;   // the index (blocks per view · view + shape)
};

// ---- the instance's conditional block -----------------------------------------------------------------------------

/// The instance's conditional block (InstanceDrawCall::conditional_block: Instance::unk_90 with
/// InstanceFlag::kEntryFrom90; the same object as cull::NearViewBits, a query block with the views' bits at +0x12, I)
struct InstanceConditionalBlock : QueryReportBlock {
    uint16_t near_views = 0;   // +0x12: bit v set: the conditional render is set for view slot v (cull::NearViewBits)
};

/// Hook: the host block of InstanceDrawCall::conditional_block (nullptr for 0: the code tests the pointer)
const InstanceConditionalBlock* instance_conditional_block_from_handle(uint64_t handle);

// ---- the region's functions ---------------------------------------------------------------------------------------

/// The per-instance draw of key K (0x836a9000..: the function kInstanceDrawFunctions[K]; key 2 is
/// instance_lod_list_draw, keys 0 and 1 none). Arguments as the loops pass them (InstanceDrawCall)
template <uint32_t K>
void instance_draw(const ShapeItem& item, const JobHolder* job, InstanceDrawContext& ctx, const InstanceDrawCall& call);

/// The key of a function of kInstanceDrawFunctions, kInstanceDrawKeys when none
uint32_t instance_draw_key_of(uint64_t function);

// instance_draw_call (render/instance_drawers.h) is defined in instance_draws.cpp: the key of `function`, then
// instance_draw<key> (instance_lod_list_draw for key 2; nothing for a function not in the table).

}  // namespace hr::port::render
