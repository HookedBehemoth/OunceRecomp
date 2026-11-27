// Verified against 0x80081140 .. 0x80081210, 0x80082be4 .. 0x80082d28 by line on 2026-11-27: 1 deviation fixed, 2 listed
//   (on the literal form, hr/port/view_block.cpp; this file is its readability pass, object code identical:
//   work/handover/tools/port_neutral.py)
//   fixed: the element loop: the claim (ldadd) and the bound n + 2 (add w9, w8, #2) wrap as 32-bit words (they were
//          signed int overflow, UB in C++).
//   listed: (a) a negative element count w[S+0x130] (ldrsw; the code walks x22 by 0x5548 until it equals
//          x22 + n * 0x5548, i.e. never stops): the port does no iteration. (b) job_scheduler_virtual 0x80083960 has a
//          twin of the loop (0x80083c60..0x80083d00, B59..B70) and of B693 (B258 0x80084b1c..0x80084be0): the same
//          code, except that m15's word comes from [[[g_84ca6db8]]+0xc] (ldr x8, [g_84ca6db8]; ldr x8, [x8]); I that
//          g_84ca6db8 holds &g_84e9fc78 (the pointer slot not read statically). SchedulerGlobals::frame_counter stands
//          for both.
//   Complete set (checked with `re field` on +0x3bd8..+0x3bf4, `ldr w, [table, #0x28]` in the three ubo writers, and
//   the 8 callers of ubo_block_member_copy): m3 is written only by job_scheduler B693 and its twin in
//   job_scheduler_virtual (both read the clocks: the only readers of the times besides dynres_a), and copied only at
//   ubo_view_camera_write 0x806dcac4 and ubo_view_pool_write 0x80354f40 (view/view_camera.h, view/view_pool.h).
//
// Translation unit: 0x8007fe60..0x80084de0, the first file of the render/ neighbourhood 0x8007fe60..0x800acf98 (one
// engine unit split at its big functions: this file, render/job_record, render/cull_cpu_shapes): job_scheduler
// 0x8007fe60 and, 2 functions on, job_scheduler_virtual 0x80083960 (its twin; not ported, see (b)). Likely original
// unit (I): agl::lyr::Renderer's job runner of the model scene (the render-job loop of each layer).
//
// The writers of c3 m3 (+0x140..+0x14c, the clock phases) and m15 (the frame word pair, hr's ctx::frame):
// job_scheduler's per-view-element work loop 0x80081140..0x80081210 (B308..B321) with its count tail B693
// 0x80082c60..0x80082d28 (whole; B686 0x80082be4..0x80082c5c is the integration's). For each view element E (0x5548
// bytes, [S+0x138], count w[S+0x130]) with ViewElementFlag::kRunsLoop, threads claim indices w21 from the counter
// [S+0x3c48] + 8 * min-index(b[E+8]) + 4 (ldadd): an index < n = w[S+0x170] runs work item [S+0x178][w21]'s vfunc
// +0x38 (E as x1) unless it is g_84cb5e40; index n is B693, the m3 / m15 write into the c3 block of [E+0x18]; index
// n + 1 is B686. The loop stops at n + 2. So m3 is written once a frame for every view element with that bit, from the
// scene's four clocks (view/clocks.h):
//   m3 = (t0 / P0, t1 / P1, t2 / P2, t3 / P3)       fdiv each, at 0x80082c74, 0x80082c88, 0x80082c98, 0x80082ca4
//   m15 = (w[[g_84e9fc78]+0xc], 0) as one 64-bit store (0x80082ce4..0x80082d24)
// at the current copy's CPU address [view+0x3f8] + the member's table offset (member 3: entry +0x28, member 15: entry
// +0xb8). Between the loads and each store the block's alignment slot is called twice and its results dropped (an
// inlined address getter that uses the cached +0x3f8).
//
// Fields read (owner): S+0x130 w, S+0x138 q (the elements), S+0x170 w, S+0x178 q (the work items), S+0x3c40 w,
// S+0x3c48 q (the claim counters), S+0x3bd8.. the clocks (game logic: the scene); E+8 b, E+0x18 q (the view),
// h[E+0x54dc] bit 0 (game logic: the scene); [g_84e9fc78]+0xc w (a frame counter; U whose, system); view+0x3e0.. the
// c3 block (view/types.h, engine).
//
// Order in the frame (I): job_scheduler's element loop (B308) runs in its own job phase (w23 bits); whether it runs
// before or after ubo_view_camera_write in a frame is U. The values are the same either way as long as the clocks do
// not advance in between (they advance in dynres_a's job 2, inside job_calc_runner at 0x80081264).
#pragma once

#include <cstdint>

#include "port/view/scene_clocks.h"
#include "port/view/types.h"

namespace hr::port::render {

using view::SceneClocks;
using view::SceneView;
using view::ViewBlock;

/// A view element (0x5548 bytes, the array at S+0x138). Owner: game logic (the scene)
struct ViewElement {
    uint8_t counter_index = 0;      // +0x8: the claim counter's index
    SceneView* view = nullptr;      // +0x18: the model-scene view whose c3 B693 writes
    uint16_t flags = 0;             // +0x54dc: see ViewElementFlag
};

namespace ViewElementFlag {
constexpr uint16_t kRunsLoop = 1u << 0;   // the element runs the work loop
}  // namespace ViewElementFlag

/// A claim counter: 8 bytes, the count at +4
struct ClaimCounter {
    uint32_t unk_0 = 0;
    int32_t next = 0;   // +4 (ldadd w, 1)
};

/// A work item of [S+0x178]: [item]+0x38 its vfunc
struct WorkItem {
    uint64_t run_vfunc = 0;
};

/// The scene fields job_scheduler's element loop reads (S = job_scheduler's x28)
struct SchedulerScene {
    int32_t element_count = 0;             // +0x130 (ldrsw)
    ViewElement* const* elements = nullptr;// +0x138 (0x5548 apart: here one pointer each)
    int32_t work_item_count = 0;           // +0x170
    WorkItem* const* work_items = nullptr; // +0x178
    uint32_t counter_count = 0;            // +0x3c40
    ClaimCounter* counters = nullptr;      // +0x3c48
    const SceneClocks* clocks = nullptr;   // +0x3b14.. (the same scene object, I: dynres_a's x19)
};

/// The globals the loop reads
struct SchedulerGlobals {
    uint64_t skipped_vfunc = 0;   // g_84cb5e40: the work item vfunc +0x38 the loop skips (U its address; game data)
    uint32_t frame_counter = 0;   // w[[g_84e9fc78]+0xc]
};

/// The integration (virtual): work item vfunc +0x38 called as fn(item, E) (job_scheduler 0x800811c8)
void run_work_item(uint64_t fn, WorkItem* item, ViewElement* e);

/// The integration: job_scheduler B686 0x80082be4..0x80082c5c for the claim index w21 (with E and the scene): when
/// w21 == count + 1 and [S+0x32f0] is set, f_8007b2d0 for the element's view (m19 per blocks-camera.md); no m3 write
void element_tail_work(SchedulerScene& s, ViewElement* e, int32_t w21);

/// The integration: nn::os::YieldThread (0x800811d8, 0x800810fc)
void os_yield_thread();

/// The integration: a CPU store of n bytes at the address (an address in the c3 copy the port writes)
void guest_store(uint64_t addr, const void* data, uint32_t n);

/// job_scheduler B693 0x80082c60..0x80082d28: the m3 / m15 write of element E's view
void view_block_clocks_write(const SchedulerScene& s, const ViewElement& e, const SchedulerGlobals& g);

/// job_scheduler 0x80081140..0x80081210: the element loop (one thread's share; each claim as the code makes it)
void view_element_loop(SchedulerScene& s, const SchedulerGlobals& g);

}  // namespace hr::port::render
