// Verified against 0x8364f5d0 .. 0x8366c1d0, 0x8009bd3c .. 0x8009bdd4 by line on 2026-11-27: 1 deviation fixed
//   Read: entries 0 (0x8364f5d0) and 31 (0x8365d720) by line; 19, 27, 51 by a register-normalized diff of their
//   listings against 31 / 27 / 19 (every differing line read); each index bit against the entries that differ in it
//   (1, 2, 3 / 4, 20, 52 / 8, 24, 40 / 16, 48 / 32, 36, 56, 59, 63; the calls of all 64 by listing).
//   Fixed: ccs_model_views: the model sphere of a model with an instance set is taken through a re-read
//     [model+0x48] (0x8365d880 / 0x8365d88c, csel eq), the null test through the copy read once (was the copy for both).
//   The inlined copies in cull_cpu_shapes (19 from 0x8009be88, 27 from 0x8009bfb8, 51 from 0x8009be0c, to 0x800a7f00;
//   not read line by line): their float operations equal the entry's plus its inlined callees' (f_835c1d10,
//   f_836b82e0, f_8366cdc0 twice, for 27 f_835c21b0 / f_835c2370) by mnemonic count, the vfunc +0x1e8 / +0x1f0 call
//   counts match; the three fcsel done there as fcmp + b.gt + fmov (the fade clamp 0x8009ed30, the occluder near
//   clamp 0x8009edac, the LOD's 0x8009f00c) read: same operands and NaN result; 27's mask-loop limit test is
//   fcmp limit, 1.0 / b.ge (s = 1.0 folded, same on NaN), its lo.z <= hi.z test b.le (same on NaN), its box planes
//   select lo.x / hi.x as f_835c2370; the query pool there is [[g_84cb5640]] = [g_84ea2cc8]. Nothing listed.
// The model's view loop of cull_cpu_shapes: one template, 64 instances, the code pointers of the table 0x84c30038
// (16 bytes an entry, the second word 0: member function pointers), 0x8364f5d0..0x8366c1d0 (376..564 instructions each;
// entry i at the address the table holds, e.g. 0 0x8364f5d0, 16 0x83655a10, 19 0x836571f0, 27 0x8365b460,
// 31 0x8365d720, 51 0x83665810, 63 0x8366b950).
//
// Callers: cull_cpu_shapes 0x8009bb80 only: the index (ccs_model_views_index, 0x8009bd3c..0x8009bdd4), the entry
// called at 0x8009c108 as entry(model, views, count, &sp_188 (the records), calc, [model+8] & [calc+0x3b2c], F, a5,
// [sp] = &sp_180, the six selection bytes, not read by any entry: C, no read above the frames); entries 19, 27 and 51
// are inlined there instead (0x8009be88.. / 0x8009bfb8.. / 0x8009be0c..; "The inlined copies" below). The result goes
// to w[model+0xc] (0x8009f9fc).
//
// The index bits and what each changes (C, from a listing diff of all 64 entries, by the calls and the operations):
//   bit 0 (F bit 2): the model-level record's query words T+0x68..+0x8f: f_8366cb40 (alone) / f_8366cdc0 (with bit 1)
//                    instead of zeroing them, at both of its exits.
//   bit 1 (F bit 1): with bit 0 see above; alone: T+0x80..+0x8f = 0, T+0x78 = vfunc+0x1e8 · count, T+0x68 = a new
//                    query block of that many slots (f_8366d570) or 0.
//   bit 2 (F bit 0): the model-level record: z + r below f[V+4] sets R+0x1b bit 1 (after the LOD); with bit 4, every
//                    kept record (either path, the finish 0x8365dc68): h[[model+0x50]+0x12] |= 1 << h[V] when
//                    [model+0x50] and R+0x1b bit 1.
//   bit 3 (F bit 3, [m38+0x2c] bit 5 and b[views+2] bit 0): R+0x1b bits 3 and 4 both from F bit 8 (else bit 3 only);
//                    without bit 5, the cascade bits by f_835c2370 (the instance set's box, when lo <= hi) and
//                    f_835c21b0 (the model's sphere, s = R+0x28).
//   bit 4 (F bit 3): the view tests: the second sphere object call (mode 3, h[model+0x12] bit 3), the instance set's
//                    box against the camera's box and 5 planes (f_8356d490's operations inlined) and, with R+0x24 bit 3,
//                    against the second camera (f_8356d490); the model's sphere by f_835c1d10. Without it neither the
//                    instance set nor the model sphere is tested here (the mask stays the full mask).
//   bit 5 ((F & 0x48) == 0x48 and no instance set): R+0x1b bit 3 set (bits 3 and 4 with bit 3), and bit 3's cascade
//                    calls dropped. The instance set path is kept in the code (dead: [model+0x48] is 0).
//   The per-view instance cull's entry (table 0x84c2f838) is 4·(index & 31) + (first view ? 2 : 0) + (last view ? 1 : 0).
//   Reachable indices: bit 3 and bit 5 each need F bit 3, so bit 4: 0..7, 16..31, 48..63 (8..15 and 32..47 never).
//
// The inlined copies in cull_cpu_shapes (19 from 0x8009be88, 27 from 0x8009bfb8, 51 from 0x8009be0c; 2141 / 2329 /
// 2130 instructions; work/re-scratch/p2/B/inline_check.txt): the standalone entry with f_835c1d10, the LOD choice,
// f_8366cdc0 (both sites) and for 27 f_835c21b0 / f_835c2370 inlined (f_8366d570 and f_8356ae30 inside them too);
// f_8356d490 and the instance cull stay calls (the same table offsets). The float operations are the same by count
// (fmadd / fmla / fmul / fadd / fsub / fcmp / fdiv / conversions); three fcsel are compare + branch + fmov there, all
// three checked to keep the operand order. This port is the standalone entries'.
//
// Arguments: x0 the model, x1 the views (0x830 bytes each), w2 their count, x3 the records R (0x38 bytes each; the
// caller's 33), x4 the calc context K (the read-back set at +0x130, the cascade context at +0xae0), w5 the view mask
// (bit h[V]: test the view), x6 the flags F (bit 5: n = b[model+0x17], bit 8: R+0x1b, & 0xffff to the callees), w7 a5
// (the arena slot, to the instance cull and the cascade calls).
// Result (w0): the view mask with each culled view's bit cleared; R[k] for each kept view, R[count].q00 = 0.
//
// Fields read (offset, owner):
//   model+0x10 h (bit 9: no view), +0x12 h (bit 2: sphere object mode 2, bit 3: mode 3), +0x17 b (the LOD count),
//   +0x38 m38, +0x40 the LOD blocks (0x100 bytes a view), +0x48 X, +0x50 (h+0x12, written), +0x60 the model sphere,
//   +0x88 the LOD owner S, +0x90 the sphere object (vfuncs +0x10, +0); vfuncs +0x1e8 / +0x1f0 (the query objects,
//   +0x24 / +0x28 cleared per view)                                                   port (the model) / game logic
//   m38+0x22 b, +0x23 b, +0x24 b (bits 1, 2), +0x2c w, +0x31 b                       file (the model's resource)
//   X+0x24 h (the instance count), X+0x74..+0x88 the box, X+0x8c the sphere           port (the instance set update)
//   T+0x00.. (the LOD choice's), T+0x50 the record (InstanceViewRecord), T+0x70..+0x8f    port (this) / U (T's writer)
//   V+0 h, +2 b, +3 b, +4 f, +8 f, +0x10 w, +0x18 + 8k, +0x30, +0x818                 game logic (cull_view_setup)
//   C+0xc8..+0xd7, +0x1c8, +0x1e0, +0x1e4, +0x1f0..+0x267                             game logic (the camera)
//   K+0x130 w, +0x138 the read-back records (0x5548 bytes: h+0x54dc, b+0x54e1, queues +0x54e8)   game logic (U)
//   the LOD choice's fields (hr/port/instance_lod.h)
//
// Callees: the sphere object's vfunc +0x10 (twice, every entry) / +0 (hooks); the model's vfuncs +0x1e8 / +0x1f0
// (hooks, ccs_query_records.h); cull_instance_lod_choose f_836b82e0 (ported); f_835c1d10 (ccs_model_sphere), f_8356d490
// (ccs_camera_aabb), f_835c2370 / f_835c21b0 (ccs_cascade_mask), f_8366cb40 / f_8366cdc0 (ccs_query_records);
// f_8366d570 (hook); the instance cull through the table 0x84c2f838 (hook_ccs_instance_cull; one of its entries is
// cull_instances_view, hr/port/cull_instances_view.h; ccs_view_cull_variants.h for the others).
//
// Where the hand code in hr/renderer.cpp (the model-level record, "a model without an instance set", ~line 2370)
// differs from this code: the record's mask is taken as the view bit (here R+0x24: the view's bit, R+0x24 bit 3 / 9 and
// the cascade bits 5..8, then f_835c1d10's near / plane / occluder tests and the second camera, and f_835c21b0's cascade
// bits, with index bit 4 / bit 3); no record is dropped (here a mask 0 without [m38+0x24] bit 2 drops the view: no LOD,
// the view's bit cleared from the result); P+0x24 (the occluder bits R+0x30) and P+0x30 (f[V+8]) are 0 there; rec+0
// is &rec+0x14 there (here T+0x50 as the table holds it); the LOD is clamped to n - 1 there, here R+0x19 =
// min(b[m38+0x23] + LOD, n - 1) (the bias b[m38+0x23] is not applied there) and R+0x1a the raw LOD; the query objects'
// view bits (cleared per view, set back from the occlusion queries only with index bit 0) and the read-back request
// are not there; C+0x1e0 from std::tan there. For an instance set: X's box against the camera's box and planes
// (index bit 4) is not done there before the per-instance cull.
#pragma once

#include <cstdint>

#include "port/ccs_cascade_mask.h"
#include "port/ccs_query_records.h"
#include "port/ccs_types.h"
#include "port/instance_lod.h"

namespace hr::port {

/// T: one view's 0x100-byte block of [model+0x40]
struct CcsLodBlock {
    const uint8_t* q00 = nullptr;   // the block's bytes as the LOD choice reads them (P+0: f[T+0], f[T+8], b[T+0x4c])
    InstanceViewRecord r50;         // T+0x50..+0x6f: the model-level record (rec of the LOD choice; q18 = T+0x68,
                                    // w28 = T+0x78)
    CcsQueryExt x70;                // T+0x70..+0x8f
};

/// X = [model+0x48], the instance set (the fields this loop reads; the per-view instance cull reads +0x10..+0x38)
struct CcsViewsInstanceSet {
    uint16_t h024 = 0;              // the instance count
    float f074[6] = {};             // X+0x74: the box (lo x, y, z, hi x, y, z)
    float f08c[4] = {};             // X+0x8c: the sphere (x, y, z, r)
    const void* cull = nullptr;     // the object as the instance cull takes it (InstanceSet, cull_instances_view.h)
};

/// [model+0x50]
struct CcsViewsModel50 {
    uint16_t h012 = 0;              // the views whose instance cull set R+0x1b bit 1 (index bit 2 with bit 4)
};

/// x0, the model
struct CcsViewsModel {
    const void* self = nullptr;     // the model, for its vfunc hooks
    uint16_t h010 = 0;
    uint16_t h012 = 0;
    uint8_t b017 = 0;
    const CcsViewsModel38* q038 = nullptr;
    CcsLodBlock* q040 = nullptr;    // one per view index
    CcsViewsInstanceSet* q048 = nullptr;
    CcsViewsModel50* q050 = nullptr;
    const float* q060 = nullptr;    // the model sphere (x, y, z, r)
    const LodOwner* q088 = nullptr;
    const void* o090 = nullptr;     // &model+0x90, the sphere object
    const ModelUnit* unit = nullptr;   // the model as the LOD choice's P+0x38 reads it ([model+0x78] → +0x18 Q)
};

/// The read-back request of the model-level record (K+0x138 records; the instance cull's ReadbackSet with the
/// model in the entry)
struct CcsReadbackEntry {
    uint8_t b00 = 0;                // 0 for a model (1 for an instance)
    const void* q08 = nullptr;      // the model
};

struct CcsReadbackQueue {
    uint32_t w00 = 0;               // the capacity
    CcsReadbackEntry* q08 = nullptr;
    uint32_t w10 = 0;               // the counter (ldadd)
};

struct CcsReadbackRecord {
    uint16_t h54dc = 0;             // bits 9 and 10: queue
    uint8_t b54e1 = 0;
    CcsReadbackQueue* q54e8 = nullptr;
};

/// x4, the calc context K (the fields this loop and its callees read)
struct CcsCalc {
    uint32_t w130 = 0;
    CcsReadbackRecord* q138 = nullptr;
    CcsCascadeCtx kae0;             // K+0xae0
    const void* self = nullptr;     // K, as the instance cull takes it (x3)
};

/// The system values
struct CcsGlobals {
    LodGlobals lod;
    CcsQueryGlobals query;
};

/// The sphere object's vfunc 0 argument record (fp-0x60..-0x18 of the entry)
struct CcsSphereHookArgs {
    uint32_t w00 = 0;               // 2: the sphere (q30), 3: the box (q38, q40)
    const CcsViewsModel* q08 = nullptr;
    uint64_t q10 = 0, q18 = 0;
    uint32_t w20 = 0;               // the view index
    const CcsCamera* q28 = nullptr;
    float* q30 = nullptr;           // mode 2: the sphere copy
    float* q38 = nullptr;           // mode 3: the box low corner copy
    float* q40 = nullptr;           // mode 3: the high corner copy
};

/// HOOK (virtual, [[model+0x90]+0x10] called with model+0x90; the same slot as hook_cull_sphere_gate): its w0, and-ed
/// with h[model+0x12] bit 2 (the first call) / bit 3 (the second)
uint32_t hook_ccs_sphere_gate(const void* o90);

/// HOOK (virtual, [[model+0x90]+0] called with model+0x90 and the record): may rewrite the copies
void hook_ccs_sphere_adjust(const void* o90, CcsSphereHookArgs& args);

/// HOOK: the per-view instance cull, entry `entry` of the table 0x84c2f838, called as (model, R, count, K, flags &
/// 0xffff, a5); bit 0 of the result: some instance is visible (ported: ccs_instance_cull_call, ccs_view_cull_variants.h)
uint32_t hook_ccs_instance_cull(uint32_t entry, const CcsViewsModel& model, CcsViewRecord& r, int32_t count,
                                const CcsCalc* k, uint32_t flags16, int32_t a5);

/// The entry's index (cull_cpu_shapes 0x8009bd3c..0x8009bdd4; F = the flags & h[model+0x10])
uint32_t ccs_model_views_index(uint32_t F, const CcsViewsModel& model, const CcsView* views);

/// One entry of the table 0x84c30038
template <uint32_t Index>
uint32_t ccs_model_views(CcsViewsModel& model, const CcsView* views, int32_t count, CcsViewRecord* recs, CcsCalc* k,
                         uint32_t mask, uint64_t flags, int32_t a5, const CcsGlobals& g);

/// The table: entry index (0..63)
uint32_t ccs_model_views_call(uint32_t index, CcsViewsModel& model, const CcsView* views, int32_t count,
                              CcsViewRecord* recs, CcsCalc* k, uint32_t mask, uint64_t flags, int32_t a5,
                              const CcsGlobals& g);

}  // namespace hr::port
