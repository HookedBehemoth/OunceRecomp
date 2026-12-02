// The foliage gather drawer on libs (gsys::FoliageGatherDrawer, libs/include/gsys/gsys_Foliage.h): draw_shape's
// delegate slots +0x20 (foliage_gather_gate) and +0x58 (mesh_drawer_gather_a) for the render jobs' adapter
// (hr/job_record_port.cpp). The guest objects the drawer reads are copied from the job's guest memory to host
// memory, their pointer fields relocated to the copies (parts the memory does not hold read as zero).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "guest_memory.h"

namespace gsys {
class FoliageMeshDrawer;
struct JobDrawContext;
struct ShapeDrawRecord;
}  // namespace gsys

namespace hr {

/// foliage_gather_gate (gsys::FoliageGatherDrawer::IsDrawable) of the drawer at self: bit 0
uint32_t foliage_gather_gate(GuestMemory& m, uint64_t self);

/// mesh_drawer_gather_a (gsys::FoliageGatherDrawer::Draw) of the drawer at self: the context's triangle count
/// written back, the indirect mesh-task draws' argument addresses appended to draws. false: why says what the copy
/// cannot give (an entry whose alignment slot is not the default, an index past the copied range)
bool foliage_gather_draw(GuestMemory& m, uint64_t self, gsys::JobDrawContext& ctx, uint8_t cascade,
                         uint32_t view_index, std::vector<uint64_t>& draws, std::string& why);

/// gsys::FoliageMeshDrawer::DrawShape of the host drawer d, its gate's fields read from the guest drawer at self (item:
/// the guest item)
void foliage_mesh_drawer_shape(GuestMemory& m, gsys::FoliageMeshDrawer& d, uint64_t self, uint64_t item,
                               const gsys::ShapeDrawRecord& record);

}  // namespace hr
