// UNVERIFIED (line verification pending; tested by emulation: hr/port/tests/pass_jobs)
// The render jobs of a pass: the cut of a queue into job entries, and the schedulers' claim of an entry for
// render_job_record. Types: render/draw_queue_types.h (JobList, JobEntry).
//
// queue_jobs_cut is an inlined helper with six copies, all the same instructions on (L, P, Q, K):
//   render_pass_desc_init 0x80555118..0x80555308 (P = the view element, Q = its pass index's queue, K = &the pass
//     entry's key; behind two more gates, L+0x3b15 bit 6 and the pipeline's pass_enable kJobs; called from
//     render/pass_setup.cpp render_pass_desc_init; an older inline copy for the cascade indices is
//     shadow/cascade_pass_key.cpp render_pass_desc_init_cascade),
//   f_80553cd0 0x80554158.. (P = l12 + 600, Q = l12 + 0x48 + 0x100·(i & 1), K = [l12+0x250] + 0xc0·idx; called from
//     render/pass_setup.cpp view_passes_create),
//   f_80492e10 0x80492edc, 0x80493030, 0x80493184, 0x804932d8 (P = x2, Q = [x2+0x600], K = [x0+0x80] + 0, 0xc0,
//     0x180, 0x240).
// The gates: L+0x3c08 != 0, L+0x3b19 bit 1, K's item mask inside Q's required mask. Then n = min(count /
// records_per_job (udiv), max_jobs) (csel lt) jobs; each takes count / n records (sdiv), the last also the
// remainder; per job an entry (index ldadd L+0x3c20, at or past L+0x3c10: entry 0), its hint by K+0xbc, and its
// pointer in L+0x3c30 (index ldadd L+0x3c28, stored below L+0x3c2c).
//
// job_next: job_scheduler 0x800813ec..0x80081548 / 0x80081554..0x80081560 and job_scheduler_virtual
// 0x80083fdc..0x8008410c / 0x80084118.. (the same instructions): an index claimed from L+0x3c84 below L+0x3c28 runs
// entry [L+0x3c18] + 0x28·index (at or past L+0x3c10: entry 0) as render_job_record(x0 = entry.queue, x1 = the
// thread's DrawContext, x2 = [L+0x3c08], x3 = entry.key, x4 = entry.pass, x5 = &entry.range, x6 = sp+0x70).
// Not ported: the schedulers' phase bit 9 (0x80081fd4..0x80082358, 0x8008434c..0x80084750): a sort of the pointer
// list L+0x3c30 by hint, descending. The run loop indexes the entries, not the pointers, and nothing else reads
// L+0x3c30 (`re field 0x3c30`: its writers and these two), so it has no effect on the draws.
//
// Game-state inputs: JobList's config (L+0x3b19, +0x3c08, +0x3c10, +0x3c2c, +0x3c38, +0x3c3c) and arrays; the
// counters (zero from job_list_reset); K's item mask and job_hint_mode; Q's required mask (draw_queue_finish) and
// count; the constant g_83e60fb4 (0.1f).
#pragma once

#include <cstdint>

#include "port/render/draw_queue_types.h"

namespace hr::port::render {

/// PassKey::job_hint_mode (K+0xbc): the job entry's hint from its record count c
namespace JobHintMode {
constexpr uint32_t kHalf = 1;      // c / 2 (signed)
constexpr uint32_t kTenth = 2;     // fcvtzu(c · 0.1f)
constexpr uint32_t kTimes10 = 3;   // c · 10; any other: c
}  // namespace JobHintMode

/// The inlined job cut (see above) for pass P, queue Q, key K
void queue_jobs_cut(JobList& jobs, const void* pass, ViewQueue* queue, const shadow::CascadePassKey* key);

/// One claim of the schedulers' run loop: the entry to run, or nullptr when the claims reach the job count
const JobEntry* job_next(JobList& jobs);

}  // namespace hr::port::render
