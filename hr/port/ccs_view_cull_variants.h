// Verified against 0x8363c470 .. 0x8363c968 by line on 2026-11-27: 0 deviations fixed
//   Read: entry 76 by line; each entry bit by a register-normalized diff against entries that differ in it: last 77,
//   first 78 (G0 + G1), 66 (neither), 70 (G0), 74 (G1), 67 (first and last), G2 80, G3 32 / 124, no G4 0 / 16;
//   the 128 table words dumped (79 0x812342c0, 111 0x83647b20 outside the template's address run).
// The per-view instance cull's other template instances: the table 0x84c2f838 (128 code pointers, 16 bytes an entry),
// called by the model view loop (ccs_model_views.cpp) for a model with an instance set, entry
// e = 4·(index & 31) + (first tested view ? 2 : 0) + (last tested view ? 1 : 0). cull_instances_view
// (hr/port/cull_instances_view.h, 0x8363c470) is entry 76 (group 19, a middle view); this file is the routine with
// the parts each entry bit selects, ported from a listing diff of the entries against entry 76 (C unless marked):
//
//   e bit 0 (last view): f_835b21f0(I) (the instance's LOD nibbles to the GPU when I+0x86 bit 5) for an instance
//                 with records but I+0x86 bit 0 clear (then the next instance), and after cull_instance_lod_nibble_store.
//   e bit 1 (first view): each instance with records (I+0x86 bit 6) gets the model view loop's query tail on its record
//                 [I+8] + 0x40·view, right after rec+8 = 0 (before the I+0x86 bit 0 test): group bit 0 f_8366cb40,
//                 bit 1 the allocation, both f_8366cdc0, none rec+0x18 / +0x28 / +0x30..+0x3f = 0 (x0 the model,
//                 w3 the tested view count).
//                 Middle and last entries do not read group bits 0, 1: entries 64, 68, 72, 76 are the same code.
//   group bit 2:  after the tests: when the mask has the record's view bits, I+0x86 bit 9 and q = [I+0x90] != 0:
//                 f[R+0x1c] (the running max z + r) < f[V+4] (b.pl) sets h[q+0x12] bit h[V] and R+0x1b bit 1, else
//                 clears h[q+0x12] bit h[V].
//   group bit 3:  f_835c2550 (cull_cascade_mask_instance, hr/port/ccs_cascade_mask.h) on the instance's sphere with
//                 s = rec+0xc, after the group bit 2 part; R+0x10 is re-read for the mask test.
//   group bit 4:  the view tests (near, the 4 side planes, the occluder when flags bit 4 and V+0x818). Without it no
//                 test: the instance's mask is R+0x24 (the occluder is never read).
//   Entries 79 (0x812342c0, 1526 instructions, cull_cpu_occlusion_reader) and 111 (0x83647b20, 1524 instructions;
//   the label there, ubo_transient_buffer_wrap, is wrong: this is the per-view cull's code reading [x1], [x0+0x40],
//   V+0x818 under flags bit 4) are separate code with the callees inlined: hook_ccs_instance_cull_single. Their
//   float operation counts are below entry 76's plus its callees' (one plane max, not two), so they are not the same
//   operations inlined (U: not ported).
//
// Callers: hook_ccs_instance_cull of the model view loop (ccs_instance_cull_call is its port).
//
// Fields read: cull_instances_view.h's, and: R+0x24 (the mask without group bit 4), R+0x1c f, R+0x1b, f[V+4],
// I+0x86 bits 5 (f_835b21f0), 9, I+0x90 → h+0x12 (game logic, U: the owner of [I+0x90]), b[m38+0x2c] and
// K+0xae0 (f_835c2550), the record's words +0x18..+0x3f (the query tail; ccs_query_records.h).
#pragma once

#include <cstdint>

#include "port/ccs_cascade_mask.h"
#include "port/ccs_query_records.h"
#include "port/ccs_types.h"
#include "port/cull_instances_view.h"

namespace hr::port {

/// [I+0x90] when I+0x86 bit 9 (game logic, U)
struct CcsInstance90 {
    uint16_t h012 = 0;               // the views whose z + r maximum was below f[V+4] (group bit 2)
};

/// The arguments of one entry (x0 model, x1 R, w2 the tested view count, x3 K, w4 the flags & 0xffff, w5 the arena)
struct CcsInstanceCull {
    const CullModel* model = nullptr;    // the fields cull_instances_view reads
    const void* self = nullptr;          // the model, for its vfunc hooks (+0x1e8, +0x1f0)
    CcsViewRecord* r = nullptr;
    int32_t count = 0;
    ReadbackSet* readback = nullptr;     // K (+0x130, +0x138)
    const CcsCascadeCtx* kae0 = nullptr; // K+0xae0
    uint32_t flags = 0;
    int32_t arena = 0;
};

/// The storage of an instance record's words +0x20..+0x3f (beside cull_types.h's InstanceViewRecord): the integration's
CcsQueryExt& ccs_instance_record_ext(Instance& i, uint32_t view);

/// The pointer [I+0x90] (game logic, U)
CcsInstance90* ccs_instance_q90(const Instance& i);

/// HOOK f_835b21f0 0x835b21f0: returns at once unless I+0x86 bit 5 (the LOD nibbles changed); then stores w[I+0x6c]
/// into the instance's slot of the buffers of [I+0x10] (slot (b[I+0x88] >> 2 & 3) · h[I+0x84] + (b[I+0x88] & 3), the
/// stride (w[+0x40] + 0xff) & ~0xff; C for the first store at 0x835b2288, the rest of its 0x835b21fc.. body U)
void hook_ccs_instance_lod_flush(Instance& i);

/// HOOK: entries 79 and 111 (separate code, not ported)
uint32_t hook_ccs_instance_cull_single(uint32_t entry, const CcsInstanceCull& a);

/// One entry e (0..127; 79 and 111 go to the hook)
template <uint32_t E>
bool ccs_instance_cull(const CcsInstanceCull& a, const LodGlobals& lg, const CullGlobals& cg,
                       const CcsQueryGlobals& qg);

/// The table 0x84c2f838
uint32_t ccs_instance_cull_call(uint32_t entry, const CcsInstanceCull& a, const LodGlobals& lg, const CullGlobals& cg,
                                const CcsQueryGlobals& qg);

}  // namespace hr::port
