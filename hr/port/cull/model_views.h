// Verified against 0x8364f5d0 .. 0x8366c1d0 by line on 2026-11-27: 1 deviation fixed (on the literal form,
//   hr/port/ccs_model_views.{h,cpp}; this file is its readability pass, object code identical:
//   work/handover/tools/port_neutral.py)
//   Read: entries 0 (0x8364f5d0) and 31 (0x8365d720) by line; 19, 27, 51 by a register-normalized diff of their
//   listings against 31 / 27 / 19 (every differing line read); each index bit against the entries that differ in it
//   (1, 2, 3 / 4, 20, 52 / 8, 24, 40 / 16, 48 / 32, 36, 56, 59, 63; the calls of all 64 by listing).
//   Fixed: the model sphere of a model with an instance set is taken through a re-read [model+0x48] (0x8365d880 /
//   0x8365d88c, csel eq), the null test through the copy read once (was the copy for both).
//   The inlined copies in cull_cpu_shapes (19 from 0x8009be88, 27 from 0x8009bfb8, 51 from 0x8009be0c, to 0x800a7f00;
//   not read line by line): their float operations equal the entry's plus its inlined callees' (cull_model_sphere_
//   view_test, the LOD choice, cull_query_rotate_pair twice, for 27 cull_cascade_mask_sphere / _box) by mnemonic
//   count, the vfunc +0x1e8 / +0x1f0 call counts match; the three fcsel done there as fcmp + b.gt + fmov (the fade
//   clamp 0x8009ed30, the occluder near clamp 0x8009edac, the LOD's 0x8009f00c) read: same operands and NaN result;
//   27's mask-loop limit test is fcmp limit, 1.0 / b.ge (s = 1.0 folded, same on NaN), its lo.z <= hi.z test b.le
//   (same on NaN), its box planes select lo.x / hi.x as cull_cascade_mask_box; the query pool there is [[g_84cb5640]]
//   = [g_84ea2cc8].
//
// Translation unit: 0x8364f5d0..0x8366c1d0, the 64 instances of one C++ template (cull_model_views_0..31 and the
// index-bit-5 half), the code pointers of the table 0x84c30038 (16 bytes an entry, the second word 0: member function
// pointers); 376..564 instructions each (entry i at the address the table holds: 0 0x8364f5d0, 16 0x83655a10,
// 19 0x836571f0, 27 0x8365b460, 31 0x8365d720, 51 0x83665810, 63 0x8366b950). Next: model_cube_cull 0x8366c1d0
// (cull/visible_list). Likely original unit (I): the model culler of the cull subsystem, the template beside the
// per-view instance cull's (cull/instances_view).
//
// The model's view loop: for each view of the view mask, the view record R (the camera's view bits, the second
// camera, the cascade bits), the model's query objects lose the view's bit, then either the instance set (its box
// against the camera's box and 5 planes, the cascade box, then the per-view instance cull of the table 0x84c2f838)
// or the model's own sphere (the view depth and screen size, cull_model_sphere_view_test, the cascade sphere, the
// LOD, the read-back request and the query tail); a kept record gets its finish (the LOD, the biased LOD, the fade).
// Callers: cull_cpu_shapes 0x8009bb80 only: the entry called by the blr at 0x8009c120 (arguments set up from 0x8009c108) as entry(model, views, count, &sp_188 (the
// records), calc, [model+8] & [calc+0x3b2c], F, a5, [sp] = &sp_180, the six selection bytes, not read by any entry: C,
// no read above the frames). This template is also the port of the inlined copies of entries 19, 27 and 51 in
// cull_cpu_shapes (0x8009be88.. / 0x8009bfb8.. / 0x8009be0c..; 2141 / 2329 / 2130 instructions,
// work/re-scratch/p2/B/inline_check.txt): the same operations, with cull_model_sphere_view_test, the LOD choice,
// cull_query_rotate_pair (both sites) and for 27 the cascade masks inlined; cull_camera_aabb_test5 and the instance
// cull stay calls. The entry's index (cull_cpu_shapes 0x8009bd3c..0x8009bdd4) is not here: it is cull_cpu_shapes'
// own code (hr/port/ccs_model_views.cpp's ccs_model_views_index, the render/cull_cpu_shapes batch).
// The result goes to w[model+0xc] (0x8009f9fc).
//
// The index bits and what each changes (C, from a listing diff of all 64 entries, by the calls and the operations):
//   bit 0 (F bit 2): the model-level record's query words: cull_query_rotate (alone) / cull_query_rotate_pair (with
//                    bit 1) instead of zeroing them, at both of its exits.
//   bit 1 (F bit 1): with bit 0 see above; alone: the result words zeroed, the slot count = model_query_count ·
//                    count, a new query block of that many slots (cull_query_block_alloc) or 0.
//   bit 2 (F bit 0): the model-level record: z + r below CullView::near_flag_depth sets RecordFlag::kNearDepth (after
//                    the LOD); with bit 4, every kept record (either path, the finish 0x8365dc68): the view's bit in
//                    the model's NearViewBits when it has one and RecordFlag::kNearDepth.
//   bit 3 (F bit 3, ModelCullParams::cull_bits bit 5 and ViewFlag::kCascadeIndexBit): RecordFlag::kFlags8Bits both
//                    from CullFlag::kRecordFlags8Bit (else kFlags8Bit3 only); without bit 5, the cascade bits by
//                    cull_cascade_mask_box (the instance set's box, when lo <= hi) and cull_cascade_mask_sphere (the
//                    model's sphere, s = the screen size).
//   bit 4 (F bit 3): the view tests: the second query object call (QueryKind::kBox, ModelQueryFlag::kMoveBox), the
//                    instance set's box against the camera's box and 5 planes (cull_camera_aabb_test5's operations)
//                    and, with ViewMask::kSecondCamera, against the second camera; the model's sphere by
//                    cull_model_sphere_view_test. Without it neither is tested here (the mask stays the full mask).
//   bit 5 ((F & 0x48) == 0x48 and no instance set): RecordFlag::kFlags8Bit3 set (both with bit 3), and bit 3's
//                    cascade calls dropped. The instance set path is kept in the code (dead: [model+0x48] is 0).
//   The per-view instance cull's entry is 4·(index & 31) + (first view ? 2 : 0) + (last view ? 1 : 0).
//   Reachable indices: bit 3 and bit 5 each need F bit 3, so bit 4: 0..7, 16..31, 48..63 (8..15 and 32..47 never).
//
// Arguments: x0 the model, x1 the views (0x830 bytes each), w2 their count, x3 the records R (0x38 bytes each; the
// caller's 33), x4 the calc context K, w5 the view mask (bit CullView::view_index: test the view), x6 the flags F
// (CullFlag; & 0xffff to the callees), w7 the arena slot (to the instance cull and the cascade calls).
// Result (w0): the view mask with each culled view's bit cleared; R[k] for each kept view, R[count].view = null.
//
// Where the hand code in hr/renderer.cpp (the model-level record, "a model without an instance set", ~line 2370)
// differs from this code: the record's mask is taken as the view bit (here the full mask: the view's bits, the
// second camera, ViewMask::kBit9 and the cascade bits, then cull_model_sphere_view_test's near / plane / occluder
// tests and the second camera, and cull_cascade_mask_sphere's cascade bits, with index bit 4 / bit 3); no record is
// dropped (here a mask 0 without ModelCullFlag::kKeepEmptyBit drops the view: no LOD, the view's bit cleared from the
// result); LodQuery::occluder_bits and view_depth_limit are 0 there; lod_source is &rec.lod there (here the record
// as the block holds it); the LOD is clamped to n - 1 there, here biased_lod = min(lod_bias + LOD, n - 1) and lod
// the raw LOD; the query objects' view bits (cleared per view, set back from the occlusion queries only with index
// bit 0) and the read-back request are not there; inv_tan_half_fovy from std::tan there. For an instance set: its
// box against the camera's box and planes (index bit 4) is not done there before the per-instance cull.
#pragma once

#include <cstdint>

#include "port/cull/instances_view.h"
#include "port/cull/model_sphere.h"
#include "port/cull/types.h"
#include "port/cull/visible_list.h"
#include "port/lod/instance_lod.h"

namespace hr::port::cull {

/// T: one view's 0x100-byte block of [model+0x40]
struct ModelLodBlock {
    const uint8_t* lod_table = nullptr;   // +0x00: the block's bytes as the LOD choice reads them (LodQuery::lod_table)
    InstanceViewRecord record;            // +0x50..+0x6f: the model-level record (query_block at +0x68,
                                          // query_slot_count at +0x78)
    QueryRecordTail query_tail;           // +0x70..+0x8f
};

/// X = [model+0x48], the instance set (the fields this loop reads; the per-view instance cull reads InstanceSet)
struct ViewsInstanceSet {
    uint16_t instance_count = 0;          // +0x24
    float box[6] = {};                    // +0x74: the world box (lo x, y, z, hi x, y, z)
    float sphere[4] = {};                 // +0x8c: the world sphere (x, y, z, r)
    const void* cull_set = nullptr;       // the object as the instance cull takes it (InstanceSet)
};

/// Bits of ViewsModel::flags (h[model+0x10])
namespace ModelFlag {
constexpr int kNoViewsBit = 9;            // no view is tested (meaning unknown)
}  // namespace ModelFlag

/// x0, the model (port: the model; game logic: its query objects)
struct ViewsModel {
    const void* self = nullptr;                   // the model, for its vfunc hooks (+0x1e8, +0x1f0)
    uint16_t flags = 0;                           // +0x010: see ModelFlag
    uint16_t query_flags = 0;                     // +0x012: see ModelQueryFlag
    uint8_t lod_count = 0;                        // +0x017
    const ModelCullParams* params = nullptr;      // +0x038
    ModelLodBlock* lod_blocks = nullptr;          // +0x040: one per view index
    ViewsInstanceSet* instance_set = nullptr;     // +0x048
    NearViewBits* near_view_bits = nullptr;       // +0x050
    const float* sphere = nullptr;                // +0x060: the model sphere (x, y, z, r)
    const lod::SceneLodSettings* lod_owner = nullptr;   // +0x088
    const void* query_object = nullptr;           // &model+0x90 (the hooks' this)
    const lod::ModelUnit* unit = nullptr;         // the model as LodQuery::subject reads it ([model+0x78] -> +0x18)
};

/// x4, the calc context K (the fields this loop and its callees read)
struct CullCalc {
    uint32_t readback_count = 0;          // +0x130: a view at or past it uses record 0
    ReadbackRecord* readback = nullptr;   // +0x138 (0x5548 bytes each)
    CascadeContext cascades;              // +0xae0
    const void* self = nullptr;           // K, as the instance cull takes it (x3)
};

/// The system values
struct ViewsGlobals {
    lod::LodGlobals lod;
    QueryGlobals query;
};

/// The query object's adjust record for the model (fp-0x60..-0x18 of the entry)
struct ModelQuery {
    QueryKind kind{};                     // +0x00 (the caller sets it)
    const ViewsModel* model = nullptr;    // +0x08
    uint64_t unk_10 = 0, unk_18 = 0;      // +0x10, +0x18
    uint32_t view_index = 0;              // +0x20
    const ViewCamera* camera = nullptr;   // +0x28
    float* sphere = nullptr;              // +0x30: kSphere: the sphere copy
    float* box_min = nullptr;             // +0x38: kBox: the box's low corner copy
    float* box_max = nullptr;             // +0x40: kBox: the high corner copy
};

/// Hook (virtual, [[model+0x90]+0] called with model+0x90 and the record): may rewrite the copies
void query_object_adjust(const void* query_object, ModelQuery& args);

/// Hook: the per-view instance cull, entry `entry` of the table 0x84c2f838, called as (model, R, count, K, flags &
/// 0xffff, arena); bit 0 of the result: some instance is visible (ported: cull_instances_view_call)
uint32_t call_instances_view(uint32_t entry, const ViewsModel& model, ViewCullRecord& r, int32_t count,
                             const CullCalc* k, uint32_t flags16, int32_t arena);

/// One entry of the table 0x84c30038 (cull_model_views_<Index & 31>; index bit 5 the second half)
template <uint32_t Index>
uint32_t cull_model_views(ViewsModel& model, const CullView* views, int32_t count, ViewCullRecord* recs, CullCalc* k,
                          uint32_t mask, uint64_t flags, int32_t arena, const ViewsGlobals& g);

/// The table: entry index (0..63)
uint32_t cull_model_views_call(uint32_t index, ViewsModel& model, const CullView* views, int32_t count,
                               ViewCullRecord* recs, CullCalc* k, uint32_t mask, uint64_t flags, int32_t arena,
                               const ViewsGlobals& g);

}  // namespace hr::port::cull
