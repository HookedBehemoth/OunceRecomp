// Verified against 0x8366cb40 .. 0x8366cdb0, 0x8366cdc0 .. 0x8366d050 by line on 2026-11-27: 0 deviations fixed
//   Checked: both f_8356ae30 calls pass a3 = u2 (w25, also the first); the result word fp-8 / sp+8 is zeroed once
//   before the loop and f_8356ae30 always stores it (0x8356ae94), so the port's per-call 0 is the same.
// The occlusion query bookkeeping of a view record: the previous frame's query block read back into the model's query
// objects' view bits, then the blocks rotated and a new one allocated.
//
//   f_8366cb40  0x8366cb40..0x8366cdb4  cull_query_rotate(model, Q, view, count)       (157 instructions)
//   f_8366cdc0  0x8366cdc0..0x8366d054  cull_query_rotate_pair(model, Q, view, count)  (165 instructions)
//
// Q is the record at T+0x50 (T = [model+0x40] + 0x100·view; an InstanceViewRecord, hr/port/cull_types.h) and its
// words T+0x70..+0x8f (CcsQueryExt). The two differ only after the read-back (C, by a word diff of the listings):
// f_8366cb40 leaves Q+0x28 = 0 and allocates n·count slots; f_8366cdc0 sets Q+0x28 = n·count (after a store of -1) and
// allocates (n + n)·count, n = the model's vfunc +0x1e8 (called once more for the second n).
//
// What they do (C):
//   frame = w[[g_84ca6db8]+0xc]; Q+0x30 = Q+0x38 = 0 (q). When the previous block B = Q+0x20 is set and
//   w[B+0x2c] + 2 == frame: for j < vfunc+0x1e8(model) (re-called each turn): o = vfunc+0x1f0(model, j),
//   i7 = vfunc+0x1e8(model) · view, u1 = j + i7, u2 = u1 + w[Q+0x2c]:
//     - u1 >= 0 (signed) and u1 < h[B+0xc]: the slot flag b[[B+0x20] + i] (i = j + b[B+0xf]·h[B+0xc] + i7, 0 when
//       i >= w[B+0x18]) bit 0: f_8356ae30(B, &res, 0, u2); o+0x24 |= 1 << view when res != 0 (else unchanged);
//       then h[B+0xc] is re-read;
//     - u2 >= 0 and u2 < h[B+0xc]: the flag at u1 + w[Q+0x2c] + h[B+0xc]·b[B+0xf] (same clamp) bit 0:
//       f_8356ae30(B, &res, 0, u2); sum += res; o+0x28 |= 1 << view when res != 0.
//   Then, when w[B+0x28] != 0: Q+0x3c = frame, Q+0x30 += sum, f[Q+0x38] = (float)sum / (float)w[B+0x28] (ucvtf of the
//   64-bit sum and the 32-bit word).
//   Always: Q+0x20 = Q+0x18, Q+0x18 = 0, Q+0x2c = Q+0x28, then Q+0x28 and Q+0x18 as above (f_8366d570(g_84ea2cc8,
//   slots) when slots >= 1, else 0).
//
// Callers: the model view loop's template instances with index bit 0 (f_8366cb40) or bits 0 and 1 (f_8366cdc0), both
// for the model-level record (ccs_model_views.cpp); the per-view instance cull's "first view" instances
// (ccs_view_cull_variants.cpp).
//
// Fields read (owner):
//   Q+0x18 q, +0x20 q, +0x28 w, +0x2c w (written: +0x18..+0x3f)                     port (this, the view loop)
//   B+0x0c h (slot count), +0x0f b, +0x18 w, +0x20 q (slot flags), +0x28 w, +0x2c w (the frame it was issued)
//                                                                                   game logic (the query pool, U)
//   o+0x24 w, o+0x28 w (written)                                                    game logic (the model's query objects, U)
//   w[[g_84ca6db8]+0xc] (the frame counter), g_84ea2cc8 (the query pool)            system
#pragma once

#include <cstdint>

#include "port/cull_types.h"

namespace hr::port {

/// A query block (the allocator's record; game logic, U: its writer f_8366d570 and the GPU's reports)
struct CcsQueryBlock {
    uint16_t h0c = 0;           // the slots per row
    uint8_t b0f = 0;            // the row
    uint32_t w18 = 0;           // the flag count (an index at or past it reads flag 0)
    const uint8_t* q20 = nullptr;   // the slot flags (bit 0: issued)
    uint32_t w28 = 0;           // the slot total (the divisor of Q+0x38)
    uint32_t w2c = 0;           // the frame the block was issued in
};

/// T+0x70..+0x8f (Q+0x20..+0x3f)
struct CcsQueryExt {
    uint64_t q20 = 0;           // the previous block (a handle, as Q+0x18)
    uint32_t w2c = 0;           // the previous slot count
    uint64_t q30 = 0;           // the sum of the results
    float f38 = 0;              // the sum / w[B+0x28]
    uint32_t w3c = 0;           // the frame of the read-back
};

/// A query object of the model (vfunc +0x1f0's result)
struct CcsQueryObject {
    uint32_t w24 = 0;           // the view bits (the query passed)
    uint32_t w28 = 0;           // the view bits (the second slot's)
};

/// The system values the bookkeeping reads
struct CcsQueryGlobals {
    uint32_t frame = 0;         // w[[g_84ca6db8]+0xc]
    uint64_t pool = 0;          // g_84ea2cc8 (passed to the allocator)
};

/// HOOK (virtual, [[model]+0x1e8] called with the model): the model's query object count
int32_t hook_ccs_model_query_count(const void* model);

/// HOOK (virtual, [[model]+0x1f0] called with (model, j)): the model's query object j
CcsQueryObject* hook_ccs_model_query_object(const void* model, int32_t j);

/// HOOK: the block a handle (Q+0x18 / Q+0x20) names, or null for 0
const CcsQueryBlock* hook_ccs_query_block(uint64_t handle);

/// HOOK f_8356ae30 0x8356ae30 (42 instructions): the 64-bit result of slot (a3 + a2·h[B+0xc]) of block B (from
/// [B+0x30] + 0x20·slot, the CPU-visible copy of the GPU's report; the cache invalidated first); returns res != 0
bool hook_ccs_query_result(const CcsQueryBlock* b, uint64_t& res, int32_t a2, int32_t a3);

/// HOOK f_8366d570 0x8366d570 (170 instructions, 34 callers): a new block of `slots` query slots from the pool
/// (pool+0x18 the ring cursor, the block's report memory zeroed, its frame word set): the handle
uint64_t hook_ccs_query_alloc(uint64_t pool, int32_t slots);

/// f_8366cb40 (pair false) / f_8366cdc0 (pair true)
void cull_query_rotate(const void* model, InstanceViewRecord& q, CcsQueryExt& x, uint32_t view, int32_t count,
                       bool pair, const CcsQueryGlobals& g);

}  // namespace hr::port
