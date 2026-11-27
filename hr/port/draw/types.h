// The mesh and run types the draw leaves (hr/port/draw/*) and render_job_record (hr/port/render/job_record.*) share.
// The structs themselves live with their writers (the FSHP's LOD meshes and the shape entry with cull_cpu_shapes'
// submesh cull, the run with its run builder, the cull volume with the frustum box test); this header names them for
// the draw side. Owners: the meshes "file + load" (the shape's bfres FSHP), the runs "port" (cull_cpu_shapes).
//
// The aliases point at the literal-form headers (hr/port/ccs_submesh_runs.h, cull_submesh_next_visible.h,
// cull_frustum_aabb.h) until their readability pass lands; only this header changes then.
#pragma once

#include <cstdint>

#include "port/ccs_submesh_runs.h"
#include "port/cull_frustum_aabb.h"
#include "port/cull_submesh_next_visible.h"

namespace hr::port::draw {

/// A submesh of a LOD mesh: {first index's byte offset (w00), index count (w04)}
using Submesh = port::CcsSubmesh;
/// A LOD mesh: the submesh table (+0), the index buffer (+0x10), primitive (+0x24), index format (+0x28), base vertex
/// (+0x30), submesh count (+0x34)
using LodMesh = port::CcsMesh;
/// The shape's bfres FSHP: the LOD meshes (+0x18), the LOD count (+0x5b)
using Fshp = port::CcsFshp;
/// The model's shape entry: the FSHP (+0), the world boxes (+0x40)
using ShapeEntry = port::CcsShapeEntry;
/// A run of submeshes, 6 bytes: {first (h00), count (h02), LOD (h04)}; a list ends with a run of count 0
using SubmeshRun = port::CcsRun;
/// The occluder, as cull_cpu_shapes' box test reads it
using BoxOccluder = port::CcsOccluder;
using port::CullBox;
using port::CullSubmeshCursor;
using port::CullVolume;

/// The triangle count the job adds for an index count: n / 3 rounded toward zero (smull by 0x55555556, plus the sign
/// bit: render_job_record 0x800877e8, draw_mesh_submesh_range_tris 0x836078d0)
inline int32_t triangles_from_indices(int32_t n) {
    const int64_t p = (int64_t)n * 0x55555556LL;
    return (int32_t)((uint64_t)p >> 32) + (int32_t)((uint64_t)p >> 63);
}

}  // namespace hr::port::draw
