// Verified against 0x80081140 .. 0x80081210, 0x80082be4 .. 0x80082d28, 0x806dc9c4 .. 0x806dcac4, 0x80354af4 .. 0x80354b20, 0x80354f08 .. 0x80354f40, 0x80355270 .. 0x803552a0 by line on 2026-11-27: 1 deviation fixed, 2 listed
//   fixed: view_block_scheduler_pass: the claim (ldadd) and the bound n + 2 (add w9, w8, #2) wrap as 32-bit words
//          (they were signed int overflow, UB in C++).
//   listed: (a) a negative element count w[S+0x130] (ldrsw; the code walks x22 by 0x5548 until it equals
//          x22 + n * 0x5548, i.e. never stops): the port does no iteration. (b) job_scheduler_virtual 0x80083960 has a
//          twin of the loop (0x80083c60..0x80083d00, B59..B70) and of B693 (B258 0x80084b1c..0x80084be0): the same
//          code, except that m15's word comes from [[[g_84ca6db8]]+0xc] (ldr x8, [g_84ca6db8]; ldr x8, [x8]); I that
//          g_84ca6db8 holds &g_84e9fc78 (the pointer slot not read statically). ViewSchedGlobals::frame_84e9fc78_c
//          stands for both.
//   Complete set (checked with `re field` on +0x3bd8..+0x3bf4, `ldr w, [table, #0x28]` in the three ubo writers, and
//   the 8 callers of ubo_block_member_copy): m3 is written only by job_scheduler B693, its twin in
//   job_scheduler_virtual (both read the clocks: the only readers of the times besides dynres_a), and copied only at
//   ubo_view_camera_write 0x806dcac4 and ubo_view_pool_write 0x80354f40 (no other member copy's range covers m3).
//
// The writers of c3 m3 (+0x140..+0x14c, the clock phases) and m15 (the frame word pair, hr's ctx::frame),
// whole, and the m3 copies from view 0 into the other views.
//
// 1. view_block_scheduler_pass: job_scheduler 0x8007fe60, the per-view-element work loop 0x80081140..0x80081210
//    (B308..B321) with its count tail B693 0x80082c60..0x80082d28 (whole; B686 0x80082be4..0x80082c5c is a hook).
//    For each view element E (0x5548 bytes, [S+0x138], count w[S+0x130]) with h[E+0x54dc] bit 0, threads claim
//    indices w21 from the counter [S+0x3c48] + 8 * min-index(b[E+8]) + 4 (ldadd): index < n = w[S+0x170] runs work
//    item [S+0x178][w21]'s vfunc +0x38 (E as x1) unless it is g_84cb5e40; index n is B693, the m3 / m15 write into
//    the c3 block of [E+0x18]; index n + 1 is B686. The loop stops at n + 2. So m3 is written once a frame for every
//    view element with that bit, from the scene's four clocks (hr/port/view_clocks.h):
//      m3 = (t0 / P0, t1 / P1, t2 / P2, t3 / P3)       fdiv each, at 0x80082c74, 0x80082c88, 0x80082c98, 0x80082ca4
//      m15 = (w[[g_84e9fc78]+0xc], 0) as one 64-bit store (0x80082ce4..0x80082d24)
//    at the current copy's CPU address [view+0x3f8] + the member's table offset (member 3: entry +0x28, member 15:
//    entry +0xb8). Between the loads and each store the block's alignment slot is called twice and its results
//    dropped (an inlined address getter that uses the cached +0x3f8).
// 2. view_camera_m3_copy: ubo_view_camera_write 0x806dc520, 0x806dc9c4..0x806dcac4: for a view of index != 0 (with
//    b[view+0x46a] bit 0, the loop 0x806dc5a0..0x806dc5b8), view 0's current-copy m3 into this view's current copy.
//    Only this segment of ubo_view_camera_write is ported here (the rest writes m0, m1, m4, m5..m13, m15, m18, m19,
//    m21..m25: not m3).
// 3. view_pool_m3_copy: ubo_view_pool_write 0x80354ac0, 0x80354f0c..0x80354f40 (bl at 0x80354f40): the same for a
//    view index a1 != 0 through ubo_block_member_copy (hr/port/view_member_copy.h) (the call only; the rest of the
//    function is m0, m1, m4 and the other copies). Both ways out of the a6 bit 0 test at 0x80354f08 reach it (the
//    m0 -> m4 copy 0x80355270..0x8035529c branches back to 0x80354f0c); the function's entry gate (a5 bit 0 or
//    b[view+0x46a] bit 0, 0x80354b24..0x80354b2c) is the caller's.
// ubo_model_scene_view_write 0x80364ee0 does not write m3: its member stores are m14 (+0xac), m16 (+0xc4),
// m19 (+0xe8) and m21 (+0x100) of the table (C, its dec).
//
// Fields read (owner):
//   S+0x130 w, S+0x138 q (the elements), S+0x170 w, S+0x178 q (the work items), S+0x3c40 w, S+0x3c48 q (the claim
//   counters), S+0x3bd8.. the clocks                                                         game logic (the scene)
//   E+8 b, E+0x18 q (the view), h[E+0x54dc] bit 0                                            game logic (the scene)
//   [g_84e9fc78]+0xc w (a frame counter; U whose)                                            system
//   view+0x3e0.. the c3 block (hr/port/view_block_types.h)                                   engine (the view)
//   V+0x10 w, V+0x18 q (ubo_view_camera_write's a0: the view array, 0x480 a view)            engine
//
// Order in the frame (I): ubo_model_scene_view_write flips the copy (+0x42a high nibble), then ubo_view_camera_write;
// job_scheduler's element loop (B308) runs in its own job phase (w23 bits); whether it runs before or after
// ubo_view_camera_write in a frame is U. The values are the same either way as long as the clocks do not advance in
// between (they advance in dynres_a's job 2, inside job_calc_runner at 0x80081264).
#pragma once

#include <cstdint>

#include "port/view_block_types.h"
#include "port/view_clocks.h"

namespace hr::port {

/// A view element (0x5548 bytes, the array at S+0x138)
struct ViewElement {
    uint8_t b8 = 0;                  // +0x8 the claim counter's index
    ViewSceneView* q18 = nullptr;    // +0x18 the model-scene view whose c3 B693 writes
    uint16_t h54dc = 0;              // +0x54dc bit 0: the element runs the loop
};

/// A claim counter: 8 bytes, the count at +4
struct ViewClaimCounter {
    uint32_t w0 = 0;
    int32_t w4 = 0;   // +4 (ldadd w, 1)
};

/// A work item of [S+0x178]: [item]+0x38 its vfunc
struct ViewWorkItem {
    uint64_t vf38 = 0;
};

/// The scene fields job_scheduler's element loop reads (S = job_scheduler's x28)
struct ViewSchedScene {
    int32_t w130 = 0;                      // +0x130 the element count (ldrsw)
    ViewElement* const* q138 = nullptr;    // +0x138 the elements (0x5548 apart: here one pointer each)
    int32_t w170 = 0;                      // +0x170 the work item count
    ViewWorkItem* const* q178 = nullptr;   // +0x178 the work items
    uint32_t w3c40 = 0;                    // +0x3c40 the counter count
    ViewClaimCounter* q3c48 = nullptr;     // +0x3c48 the counters
    const ViewClockScene* clocks = nullptr;   // +0x3b14.. (the same scene object, I: dynres_a's x19)
};

/// g_84cb5e40: the work item vfunc +0x38 that the loop skips (U its address; a value from the game's data)
struct ViewSchedGlobals {
    uint64_t g_84cb5e40 = 0;
    uint32_t frame_84e9fc78_c = 0;   // w[[g_84e9fc78]+0xc]
};

/// HOOK (virtual): work item vfunc +0x38 called as fn(item, E) (job_scheduler 0x800811c8)
void hook_view_work_item(uint64_t fn, ViewWorkItem* item, ViewElement* e);

/// HOOK: job_scheduler B686 0x80082be4..0x80082c5c for the claim index w21 (with E and the scene): when w21 ==
/// count + 1 and [S+0x32f0] is set, f_8007b2d0 for the element's view (m19 per blocks-camera.md); no m3 write
void hook_view_element_tail(ViewSchedScene& s, ViewElement* e, int32_t w21);

/// HOOK nn::os::YieldThread (0x800811d8, 0x800810fc)
void hook_yield_thread();

/// HOOK: a CPU store of n bytes at the address (an address in the c3 copy the port writes)
void hook_view_store(uint64_t addr, const void* data, uint32_t n);

/// job_scheduler B693 0x80082c60..0x80082d28: the m3 / m15 write of element E's view
void view_block_clocks_write(const ViewSchedScene& s, const ViewElement& e, const ViewSchedGlobals& g);

/// job_scheduler 0x80081140..0x80081210: the element loop (one thread's share; each claim as the code makes it)
void view_block_scheduler_pass(ViewSchedScene& s, const ViewSchedGlobals& g);

/// The view array of ubo_view_camera_write / ubo_view_pool_write (their a0): +0x10 the count, +0x18 the views
struct ViewArray {
    int32_t w10 = 0;
    ViewSceneView* q18 = nullptr;   // 0x480 bytes apart in the game; consecutive here
};

/// ubo_view_camera_write 0x806dc9c4..0x806dcac4: view `index`'s m3 = view 0's (index != 0; the caller's gate)
void view_camera_m3_copy(const ViewArray& v, int64_t index);

/// ubo_view_pool_write 0x80354f0c..0x80354f40: ubo_block_member_copy(view 0, view index, 3, 3, 3, 3, -1, 0, -1, -1)
/// when index != 0 (index is a1 after the 0x80354af4 clamp: a1 >= count gives view 0 for the view, a1 stays a1)
void view_pool_m3_copy(const ViewArray& v, uint32_t a1);

}  // namespace hr::port
