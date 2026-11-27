// The cull run on the verified ports (hr/port/cull, hr/port/render) from the handed-over guest objects (engine block
// 0x22100, hr/guest_objects.h) and cull_grid_occluder's inputs (0x22000 | view), each checked with hr::port_check
// against the engine's own results.
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "guest_objects.h"

namespace hr {

/// (a) The CPU occluder of one view: cull_grid_occluder 0x80822260 (with cull_cpu_objects and cull_occluder_proj_setup)
/// on the handed-over GridDepthBuffer and O's state before the build, then the depth grid staging (job_calc_runner's
/// fill, depth_grid_stage). Checks: o_after (block 0x818's layout: O's first 0x6e0 bytes, its depth cells, pyramid cells and
/// levels) and c3 (the view's gsys_context copy as the engine left it: the staging grid at +0xc10), when given.
/// frustum_from_projection 0x80360a60 is not ported: its frustum is taken from o_after's producer frustum (O+0x10, an
/// engine pure function's output), so a view without o_after is not run. False: not run (why)
bool cull_port_occluder(const GridDepthInputs& in, const std::vector<uint8_t>* o_after, const std::vector<uint8_t>* c3,
                        long long present, std::string& why);

/// (a) for every view handed over: against O after the same call (out: EB_GRID_DEPTH_OUT 0x22f00 | view, matched by O's
/// address), the main view (`main_view`) also against c3; logs one line
void cull_port_occluders(const std::map<uint32_t, GridDepthInputs>& in, const std::map<uint32_t, GridDepthOut>& out,
                         uint32_t main_view, const std::vector<uint8_t>* c3, long long present);

}  // namespace hr
