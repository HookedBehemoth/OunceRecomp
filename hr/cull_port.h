// The cull run on the verified ports (hr/port/cull, hr/port/render) from the handed-over guest objects (engine block
// 0x22100, hr/guest_objects.h) and cull_grid_occluder's inputs (0x22000 | view), each checked with hr::port_check
// against the engine's own results.
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "guest_objects.h"
#include "gsys/gsys_Occluder.h"

namespace hr {

/// One view's occluder as the port built it
struct BuiltOccluder {
    std::vector<uint8_t> o;         // O in block 0x818's layout (the pointers in its first 0x6e0 bytes are the port's)
    gsys::DepthGridStaging grid;    // the depth grid staged from O (c3's m23)
    bool grid_agrees = false;       // the engine's staging of the same build is given and equal up to rounding
};

/// (a) The CPU occluder of one view: cull_grid_occluder 0x80822260 (with cull_cpu_objects and cull_occluder_proj_setup)
/// on the handed-over DepthBufferEx fields and O's state before the build, then the depth grid staging (job_calc_runner's
/// fill, depth_grid_stage). Checks: o_after (block 0x818's layout: O's first 0x6e0 bytes, its depth cells, pyramid cells and
/// levels) and m23 (the staging grid as depth_grid_camera_write wrote it from the same build, block 0x23300 | view),
/// when given. False: not run (why)
bool cull_port_occluder(const GridDepthInputs& in, const std::vector<uint8_t>* o_after, const std::vector<uint8_t>* m23,
                        long long present, std::string& why, BuiltOccluder& built);


/// (a) for every view handed over: against O after the same call (out: EB_GRID_DEPTH_OUT 0x22f00 | view, matched by O's
/// address) and its staging grid against m23 (SceneInputs::engine_grid_m23, by view); logs one line. Returns what it built,
/// per view
std::map<uint32_t, BuiltOccluder> cull_port_occluders(const std::map<uint32_t, GridDepthInputs>& in, const std::map<uint32_t, GridDepthOut>& out,
                                                             const std::map<uint32_t, std::vector<uint8_t>>& m23, long long present);

}  // namespace hr
