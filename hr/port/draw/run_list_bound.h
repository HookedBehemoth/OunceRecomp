// Verified against 0x835b4c50 .. 0x835b4c68 by line on 2026-11-27: 0 deviations fixed (on the literal form,
//   hr/port/rjr_run_intersect.{h,cpp}; this file is its readability pass, object code identical:
//   work/handover/tools/port_neutral.py)
//
// Translation unit: 0x835b4c50..0x835b4c68, one function (7 instructions) with no ported neighbour. Likely original
// unit (I): a utility of the submesh run lists.
//
// draw_run_list_bound: the most runs the intersection of two run lists can produce, which render_job_record's view-list
// path checks against the per-core scratch before it intersects (0x80088610..0x8008863c). With more than one LOD the
// bound is the submesh count, else half of it rounded up; plus one for the terminating run. The halving is signed
// (asr after adding the sign bit). Why one LOD halves the bound is unknown (rule C).
#pragma once

#include <cstdint>

namespace hr::port::draw {

/// draw_run_list_bound 0x835b4c50: (lod_count > 1 ? submesh_count : (submesh_count + 1) / 2) + 1
int32_t draw_run_list_bound(int32_t lod_count, int32_t submesh_count);

}  // namespace hr::port::draw
