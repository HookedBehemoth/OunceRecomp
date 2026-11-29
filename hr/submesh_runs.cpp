// A shape's submesh runs (submesh_runs.h).
#include "submesh_runs.h"
#include "view_occluder.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

#include "bfres.h"
#include "gsys/gsys_DrawList.h"

namespace hr {

/// Every LOD's submesh boxes in world space, LOD after LOD, as UpdateSubmeshWorldBoxes writes them
static bool world_boxes(const Shape& shape, const float world[12], const float offset[3], std::vector<sead::CullBox>& boxes) {
    const size_t nl = shape.meshes.size();
    std::vector<gsys::ShapeLodBoxes> lods(nl);
    size_t nbox = 0, nsrc = 0;
    for (size_t l = 0; l < nl; l++) {
        const Mesh& m = shape.meshes[l];
        lods[l].boxCount = (uint16_t)m.submeshes.size();
        nbox += m.submeshes.size(), nsrc += m.submeshes.size() + 1;
    }
    if (shape.boxes.size() < 6 * nsrc) return false;
    std::vector<gsys::ShapeLocalBox> src(nsrc);
    for (size_t i = 0; i < nsrc; i++) {
        src[i].center = {shape.boxes[6 * i + 0], shape.boxes[6 * i + 1], shape.boxes[6 * i + 2]};
        src[i].halfExtent = {shape.boxes[6 * i + 3], shape.boxes[6 * i + 4], shape.boxes[6 * i + 5]};
    }
    gsys::ShapeWorldBoxesDesc desc;
    desc.pLods = lods.data(), desc.pLocalBoxes = src.data(), desc.rigidMatrix = 0, desc.skinned = shape.skin_count, desc.lodCount = (uint8_t)nl;
    // (the model's matrix buffer: the shape's bone matrix by columns, (0, 0, 0, 1) as its last row)
    float mat[16] = {};
    for (int j = 0; j < 4; j++)
        for (int r = 0; r < 3; r++) mat[4 * j + r] = world[4 * r + j];
    mat[15] = 1;
    boxes.assign(nbox, sead::CullBox{});
    // (as the cull's update_shape_world (hr/port/render/cull_cpu_shapes.cpp 0x8009cad0 / 0x8009d5bc) does it: every LOD's
    // boxes from the matrix buffer, then, with the model's +0x2fc bit 8, the model offset +0x2d0 added to each box's min
    // and max (lane 3 + 0). model_world_matrix_set 0x802ce300 and the full setter 0x80828170 set bit 8 exactly when they
    // split the translation into the offset, and zero the offset otherwise: so the offset is added always. The matrix
    // buffer is the world rows less that offset (the shape block's c4 rows))
    for (size_t l = 0; l < nl; l++) gsys::UpdateSubmeshWorldBoxes(boxes.data(), desc, mat, (int)l);
    {
        size_t at = 0;
        for (size_t l = 0; l < nl; l++)
            for (size_t j = 0; j < shape.meshes[l].submeshes.size(); j++, at++) {
                boxes[at].min.x += offset[0], boxes[at].min.y += offset[1], boxes[at].min.z += offset[2];
                boxes[at].max.x += offset[0], boxes[at].max.y += offset[1], boxes[at].max.z += offset[2];
            }
    }
    return true;
}

bool submesh_world_boxes(const Shape& shape, const float world[12], const float offset[3], std::vector<float>& out) {
    out.clear();
    std::vector<sead::CullBox> boxes;
    if (shape.encoded || shape.meshes.empty() || !world_boxes(shape, world, offset, boxes)) return false;
    out.resize(8 * boxes.size());
    for (size_t i = 0; i < boxes.size(); i++) std::memcpy(&out[8 * i], &boxes[i].min, 16), std::memcpy(&out[8 * i + 4], &boxes[i].max, 16);
    return true;
}

bool ViewOccluder::read(const std::vector<uint8_t>& ob) {
    if (ob.size() < 0x6e0) return false;
    std::memset(&occ, 0, sizeof occ);
    std::memcpy(&occ, ob.data(), 0x6e0);
    const size_t nc = occ.currentProj.nx > 0 && occ.currentProj.ny > 0
                          ? (size_t)occ.currentProj.nx * (size_t)occ.currentProj.ny
                          : 0;
    const size_t np = occ.pyramidCount;
    const size_t nl = occ.levelCapacity;
    if (ob.size() != 0x6e0 + nc * sizeof(gsys::GridCell) + np * sizeof(gsys::GridPyramidCell) + nl * sizeof(gsys::GridPyramidLevel))
        return false;
    const uint8_t* w = ob.data() + 0x6e0;
    cells.resize(nc);
    if (nc) std::memcpy(cells.data(), w, nc * sizeof(gsys::GridCell)), w += nc * sizeof(gsys::GridCell);
    pyramid.resize(np);
    if (np) std::memcpy(pyramid.data(), w, np * sizeof(gsys::GridPyramidCell)), w += np * sizeof(gsys::GridPyramidCell);
    levels.resize(nl);
    if (nl) std::memcpy(levels.data(), w, nl * sizeof(gsys::GridPyramidLevel));
    occ.pCells = cells.data();
    occ.pPyramid = pyramid.data();
    occ.pLevels = levels.data();
    return true;
}

std::shared_ptr<ViewOccluder> parse_view_occluder(const std::vector<uint8_t>& block) {
    auto occ = std::make_shared<ViewOccluder>();
    return occ->read(block) ? occ : nullptr;
}

bool submesh_runs(const Shape& shape, int lod, const float world[12], const float offset[3], uint32_t path_flags, const PassCull& pc,
                  const gsys::GridOccluder* occluder, std::vector<std::pair<uint32_t, uint32_t>>& runs,
                  const std::vector<std::array<uint16_t, 3>>* given_list) {
    runs.clear();
    if (shape.encoded || shape.meshes.empty() || lod < 0 || lod >= (int)shape.meshes.size()) return false;
    // (render_job_record's path choice, draw_path_choose (hr/port/render/job_record.cpp), from chosen = w[SI+0x54] & the
    // job's draw flags (pc.w21). The occlusion gates are not reached: gate A needs draw-flag bit 3, which no job has
    // (kFullJob 0xc1, kOccluderOnlyJob 0x80); gate B only begins a query. Not handed over: w[SI+0x54] as model_unit_init
    // 0x8051cd68..0x8051ce74 sets bit 0 (the shape has LOD meshes and vfunc +0x30(SI, 0) above 1), STOPGAP(path-flags-derived))
    const uint32_t w54 = path_flags != kPathFlagsUnknown ? path_flags : shape.meshes[0].submeshes.size() > 1 ? 1u : 0u;
    const uint32_t f = w54 & pc.w21;
    if ((f & gsys::SubmeshPathFlag::kNotWholeMesh) == 0) return false;   // (the whole mesh)
    // (the stored list's count (bit 4; unreachable, no job's draw flags have it) or neither per-submesh bit: nothing drawn)
    if (f >> gsys::SubmeshPathFlag::kStoredListBit & 1) return true;
    if ((f & gsys::SubmeshPathFlag::kPerSubmesh) == 0) return true;
    // (bit 1 with a view list of the item's LOD draws that list (rjr_list_draw: each run's submeshes, one draw), the
    // list cull_cpu_shapes builds when w[SI+0x54] & 3 == 3 (hr/port/render/cull_cpu_shapes.h): with bit 7 and the view's
    // occluder O the submeshes inside the volume and not occluded, else the same runs as the run loop. Taken as built
    // whenever w & 3 == 3 and O is handed over ([SI+0x78] non-null, the cull reaching the builder, its cull volume
    // the job's: STOPGAP(submesh-runs-list)). Bit 7 without a list: draw_unoccluded_runs, the job's occluder and its
    // threshold w[VR+0x2e8] not handed over: the visible runs, STOPGAP(submesh-runs-occluder))
    // (submesh_boxes_world_update writes no box for a skinned shape: what its boxes hold is U, so it is drawn whole,
    // STOPGAP(submesh-runs-skinned))
    if (shape.skin_count != 0) return false;
    const size_t nl = shape.meshes.size();
    std::vector<sead::CullBox> boxes;
    if (!world_boxes(shape, world, offset, boxes)) return false;
    std::vector<gsys::LodMesh> meshes(nl);
    std::vector<gsys::MeshSubmesh> table;
    std::vector<size_t> table_at(nl);
    for (size_t l = 0; l < nl; l++) {
        table_at[l] = table.size();
        for (const auto& [off, count] : shape.meshes[l].submeshes) table.push_back({off, (int32_t)count});
    }
    for (size_t l = 0; l < nl; l++) {
        const Mesh& m = shape.meshes[l];
        meshes[l].pSubmeshes = table.data() + table_at[l];
        meshes[l].primitive = static_cast<nn::gfx::PrimitiveTopology>(m.primitive);
        meshes[l].indexFormat = static_cast<nn::gfx::IndexFormat>(m.index_format);
        meshes[l].baseVertex = m.first_vertex;
        meshes[l].submeshCount = (uint16_t)m.submeshes.size();
    }
    gsys::ShapeFshpDesc fshp{};
    fshp.pLodMeshes = meshes.data(), fshp.lodCount = (uint8_t)nl;
    gsys::ShapeCullEntry ce;
    ce.pFshp = &fshp, ce.pWorldBoxes = boxes.data();
    const uint32_t index_shift = shape.meshes[lod].index_format & 63;
    auto emit_submesh_run = [&](uint16_t run_lod, uint16_t first, uint16_t count) {
        if (run_lod >= nl) return;
        uint32_t first_offset = 0;
        const int32_t index_count = gsys::CalcSubmeshRangeIndexCount(meshes[run_lod], first, count, &first_offset);
        runs.emplace_back(first_offset >> index_shift, (uint32_t)index_count);
    };
    if ((f & 2) && (w54 & 3) == 3 && given_list) {   // (the list the port's cull built: draw_view_list)
        for (const auto& r : *given_list) emit_submesh_run(r[2], r[0], r[1]);
    } else if ((f & 2) && (w54 & 3) == 3 && occluder) {
        std::vector<gsys::SubmeshRun> list(shape.meshes[lod].submeshes.size() + 1);
        gsys::BuildSubmeshRuns(list.data(), ce, lod, w54, occluder, pc.volume);
        for (const gsys::SubmeshRun* r = list.data(); r->count != 0; r++)   // (draw_view_list: until a run of count 0)
            emit_submesh_run(r->lod, r->first, r->count);
    } else {
        gsys::SubmeshCursor cursor{};
        while (gsys::NextVisibleSubmeshRun(ce, cursor, pc.volume, lod))
            emit_submesh_run((uint16_t)lod, (uint16_t)cursor.start, (uint16_t)cursor.count);
    }
    return true;
}

}  // namespace hr
