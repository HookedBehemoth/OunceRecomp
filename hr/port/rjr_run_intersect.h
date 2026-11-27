// Verified against 0x814e6dc0 .. 0x814e6eb8, 0x835b4c50 .. 0x835b4c68 by line on 2026-11-27: 0 deviations fixed
//   No deviation.
// The list path's run intersection (render_job_record, when the per-view list has a second run list).
//
// Ranges:
//   f_814e6dc0 0x814e6dc0..0x814e6eb8 (63 instructions): out = the intersection of two run lists a, b (6-byte runs
//     {h00 first, h02 count, h04 LOD}, sorted, each ending with a run of count 0); returns the run count n and writes
//     a terminating {0, 0, 0} at out[n].
//   f_835b4c50 0x835b4c50..0x835b4c68 (7 instructions): the scratch bound's run count, (a > 1 ? b : (b + 1) / 2) + 1
//     (signed: asr after adding the sign bit).
//
// Callers: render_job_record 0x80084de0 (the list path with Lr+8 != 0, 0x80088610..); others not listed (U).
//
// Fields read (owner port: the runs cull_cpu_shapes builds, hr/port/ccs_submesh_runs.cpp, and the per-view list's
// second list, writer U): run+0 h00, run+2 h02, run+4 h04.
//
// The walk (C, 0x814e6dc0..): x9 = the list whose first start is lower (a on a tie), x10 the other. While both runs'
// counts are non-zero, with e9 = x9.h00 + x9.h02:
//   - e9 <= x10.h00 (disjoint): x9 advances; if its new start is above x10.h00 the two swap (0x814e6e84);
//   - e9 < x10.h00 + x10.h02 (x9 ends inside x10): out {x10.h00, e9 - x10.h00, max LOD}; x9 advances and the two swap;
//   - else (x10 inside x9): out {x10.h00, x10.h02, max LOD}; x10 advances.
// The max LOD: x9.h04 > x10.h04 ? x9.h04 : x10.h04 (unsigned).
#pragma once

#include <cstdint>

#include "port/ccs_submesh_runs.h"

namespace hr::port {

/// f_814e6dc0
int32_t rjr_run_intersect(CcsRun* out, const CcsRun* a, const CcsRun* b);

/// f_835b4c50
int32_t rjr_run_bound(int32_t a, int32_t b);

}  // namespace hr::port
