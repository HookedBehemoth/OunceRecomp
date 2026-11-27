// Verified against 0x80085bac .. 0x80085d68, 0x80086c58, 0x80086fe8, 0x80086f68 .. 0x80086fb8, 0x800865a8 .. 0x800865b4, 0x800865e8, 0x80087000, 0x800873cc .. 0x800873e0, 0x80086634 .. 0x80086690 by line on 2026-11-27: 0 deviations fixed
//   No deviation.
// render_job_record's job mask: the draw flags w21, the ctx+0x5c pass bits, the job's specialisation index (the mask)
// and the dispatch to the record loop the mask selects.
//
// Ranges: render_job_record 0x80085bac..0x80085d68 with its branches 0x80086c58, 0x80086fe8, 0x80086f68..0x80086fb8,
// 0x800865e8, 0x80087000, 0x800873cc..0x800873e0; the dispatch 0x80085d58 / 0x80085d64 / 0x80086634..0x80086690.
//
// Callers: render_job_record's body (after the ctx setup 0x80085560..0x80085ba8; x20 = ctx+0 = [sp+0x108]).
//
// Fields read (owner game logic, writers U unless noted):
//   P: h[P+0xc] bits 5 (no draw flags), 6, 7; sb[P+0xb]; b[P+0xe] (written: K+8's low byte when K+0x18 bit 30 and it is
//     0xff); b[P+0xa] bit 0; f[P+0x560], f[P+0x564] (the two side calls);
//   K (the view record): w[K+0] the item mask, w[K+8], w[K+0xc], the object at K+0x50 (its function +0x10);
//   ctx+0 = K+0x18 with the setup's bits (x20), b[ctx+0x63] (sp+0x16b), w[ctx+0x5c] (written: bits 16..18);
//   Q: b[Q+8] bit 0, [Q+0x20] the record pointers, w[Q+0x2c] the count; the range x5 {start, count}.
//
// The draw flags (C): w22 = P+0xc bit 5 ? 0 : ((x20 bit 29 ? 0x80 : 0xc1) | (b[ctx+0x63] == sb[P+0xb] ? 2 : 0));
// w23 = x20 bit 30 ? 8 : 0; w21 = w22 | w23 ([sp+0xa4]); the draw path's gate bit is w21 & 8 ([sp+0x78]).
// The mask (C): (w[K+8] == sxtb(b[P+0xe]) ? (x20 bit 31) << 1 : 0) | (x20 bit 33) << 3 | 0x20·(P bit 6 & x20 bit 25) |
// 0x40·(P bit 6 & x20 bit 24) | 0x80·(x20 bit 26 & P bit 7) | (x20 bit 23 ? (P+0xa bit 0 ? 0x10 : (Q+8 bit 0) << 4) : 0)
// | (w[K+0xc] != 0xffff ? 4 : 0) | (the K+0x50 function: [g_84cb5da8] 0, [g_84ca9d48] 1, else its result & 1).
// The dispatch: 0x40 the inline loop (rjr_record_loop); 0 and 0x80 inline clones (0x800865a8, 0x80085d6c), other values
// the table g_84c29878[mask] (records, count, ctx, w[K+0], w[K+0xc], w21): hooked. A count < 1 draws nothing (the
// clones' entry test, 0x80086640).
#pragma once

#include <cstdint>

#include "port/rjr_record_loop.h"
#include "port/rjr_types.h"

namespace hr::port {

/// HOOK [[g_84cadae0]](cmd, f) (0x80085be8): a state value of the job (f[P+0x560])
void hook_rjr_side_a(uint64_t cmd, float f);
/// HOOK [[g_84cae818]](cmd, f) (0x80085c00): a state value of the job (f[P+0x564])
void hook_rjr_side_b(uint64_t cmd, float f);
/// HOOK the K+0x50 object's function +0x10 (0x800873d4) when neither [g_84cb5da8] nor [g_84ca9d48]: (K+0x50)
uint64_t hook_rjr_key_object(const RjrKey* k);
/// HOOK the job loops other than 0x40: the clone 0 (0x800865a8), 0x80 (0x80085d6c), g_84c29878[mask] (records, count,
/// ctx, w[K+0], w[K+0xc], w21)
void hook_rjr_job_clone(uint32_t mask, const RjrRecord* const* recs, int32_t count, RjrCtx* ctx, uint32_t kmask,
                        uint32_t k0c, uint32_t w21);

/// The globals the mask compares function pointers with
struct RjrMaskGlobals {
    uint64_t g_84cb5da8 = 0;   // the K+0x50 function that gives 0
    uint64_t g_84ca9d48 = 0;   // the one that gives 1
};

/// The job's mask and draw flags
struct RjrJobMask {
    uint32_t mask = 0;   // x9 at 0x80085d1c
    uint32_t w21 = 0;    // the draw flags
};

/// 0x80085bac..0x80085d1c: the mask, w21, the ctx+0x5c bits, P+0xe, the two side calls
RjrJobMask rjr_job_mask(RjrCtx& ctx, RjrPass& P, const RjrKey& K, const RjrQueue& Q, const RjrMaskGlobals& g);

/// 0x80085d20..0x80086690: the range and the dispatch
void rjr_job_dispatch(RjrCtx& ctx, const RjrKey& K, const RjrQueue& Q, const RjrRange& range, const RjrJobMask& m,
                      const RjrGlobals& g);

}  // namespace hr::port
