// The foliage gather drawer on libs (gsys::FoliageGatherDrawer, libs/include/gsys/gsys_Foliage.h): draw_shape's
// delegate slots +0x20 (foliage_gather_gate) and +0x58 (mesh_drawer_gather_a) for the render jobs' adapter
// (hr/job_record_port.cpp). The guest objects the drawer reads are copied from the job's guest memory to host
// memory, their pointer fields relocated to the copies (parts the memory does not hold read as zero).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "port/render/env_cube_capture.h"
#include "port/render/job_record_types.h"

namespace hr {

/// foliage_gather_gate (gsys::FoliageGatherDrawer::IsDrawable) of the drawer at self: bit 0
uint32_t foliage_gather_gate(port::render::GuestMemory& m, uint64_t self);

/// mesh_drawer_gather_a (gsys::FoliageGatherDrawer::Draw) of the drawer at self: the context's triangle count
/// written back, the indirect mesh-task draws' argument addresses appended to draws. false: why says what the copy
/// cannot give (an entry whose alignment slot is not the default, an index past the copied range)
bool foliage_gather_draw(port::render::GuestMemory& m, uint64_t self, port::render::DrawContext& ctx, uint8_t cascade,
                         uint32_t view_index, std::vector<uint64_t>& draws, std::string& why);

}  // namespace hr
