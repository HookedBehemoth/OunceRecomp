// Verified against 0x814e6dc0 .. 0x814e6eb8 by line on 2026-11-27: 0 deviations fixed (on the literal form,
//   hr/port/rjr_run_intersect.{h,cpp}; this file is its readability pass, object code identical:
//   work/handover/tools/port_neutral.py)
//
// Translation unit: 0x814e6dc0..0x814e6eb8, one function (63 instructions) with no ported neighbour. Likely original
// unit (I): a utility of the submesh run lists (the draw side of cull_cpu_shapes' runs).
//
// draw_run_list_intersect: the intersection of two sorted submesh run lists. render_job_record's view-list path calls
// it (0x80088674) when the item's per-view list has a second run list: only the submeshes in both are drawn. Other
// callers unknown.
//
// The walk (0x814e6dc0..): `lead` is the list whose current run starts lower (a on a tie), `other` the other one. While
// both current runs have a count, with lead_end = lead.first + lead.count:
//   - lead_end <= other.first (disjoint): lead advances; if its new start lies above other.first the two swap;
//   - lead_end < other.first + other.count (lead ends inside other): out {other.first, lead_end − other.first, max
//     LOD}; lead advances and the two swap;
//   - else (other inside lead): out {other.first, other.count, max LOD}; other advances.
// The max LOD is the unsigned larger h04 of the two runs.
#pragma once

#include <cstdint>

#include "port/draw/types.h"

namespace hr::port::draw {

/// draw_run_list_intersect 0x814e6dc0: out = a ∩ b, ended by a {0, 0, 0} run; returns the run count written
int32_t draw_run_list_intersect(SubmeshRun* out, const SubmeshRun* a, const SubmeshRun* b);

}  // namespace hr::port::draw
