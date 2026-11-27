// Verified against 0x8359f530..0x8359f5a0 by line on 2026-11-27: 0 deviations fixed
//
// shape_lod_draw 0x8359f530 (render/shape_lod_draw.h). No float operation. Exactness: the LOD is sign-extended
// (smaddl 0x38); the draws are tail calls. The engine passes the job + 8 as draw_mesh_submesh_range's holder (its
// +0xd0 the command buffer); the port passes the command buffer, as render/job_record.cpp does.
#include "port/render/shape_lod_draw.h"

#include "port/draw/submesh_range.h"

namespace hr::port::render {

void shape_lod_draw(const ShapeResource& shape, const JobHolder* job, int32_t lod, int32_t instances) {
    const MeshKind kind = shape.mesh_kind;                                // ldrb [x0+0x69f]
    if (kind == MeshKind::kIndexed) {
        // 0x8359f538..0x8359f55c
        const LodMesh& mesh = shape.fshp->lod_meshes[(int64_t)lod];              // [[x0+8]+0x18] + 0x38 · lod (smaddl)
        draw::draw_mesh_submesh_range(mesh, job->command_buffer, 0, mesh.submesh_count, instances, 0);   // b (tail)
        return;
    }
    // 0x8359f560..0x8359f59c
    if (kind == MeshKind::kMeshTaskGroups) {
        command_draw_mesh_tasks(job->command_buffer, 0, (shape.mesh_task_count + 0x1f) >> 5);   // br (tail)
    } else if (kind == MeshKind::kMeshTasks) {
        command_draw_mesh_tasks(job->command_buffer, 0, shape.mesh_task_count);
    }
}

}  // namespace hr::port::render
