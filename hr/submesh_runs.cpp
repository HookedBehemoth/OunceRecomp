// A shape's submesh runs (submesh_runs.h).
#include "submesh_runs.h"
#include "cull_shapes_port.h"
#include "job_record_port.h"
#include "view_occluder.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

#include "bfres.h"
#include "gsys/gsys_DrawList.h"
#include "port/render/cull_cpu_shapes.h"
#include "port/render/job_record.h"

namespace hr {

namespace {
/// The runs the run loop's draws hand to the hooks below (set around draw_visible_runs)
std::vector<std::pair<uint32_t, uint32_t>>* g_runs = nullptr;
uint32_t g_index_shift = 0;
}  // namespace

/// Every LOD's submesh boxes in world space, LOD after LOD, as submesh_boxes_world_update writes [entry+0x40]
static bool world_boxes(const Shape& shape, const float world[12], const float offset[3], std::vector<port::render::WorldBox>& boxes) {
    const size_t nl = shape.meshes.size();
    std::vector<port::render::ShapeLodBoxes> lods(nl);
    size_t nbox = 0, nsrc = 0;
    for (size_t l = 0; l < nl; l++) {
        const Mesh& m = shape.meshes[l];
        lods[l].box_count = (uint16_t)m.submeshes.size();
        nbox += m.submeshes.size(), nsrc += m.submeshes.size() + 1;
    }
    if (shape.boxes.size() < 6 * nsrc) return false;
    std::vector<port::render::ShapeLocalBox> src(nsrc);
    for (size_t i = 0; i < nsrc; i++)
        for (int k = 0; k < 3; k++) src[i].center[k] = shape.boxes[6 * i + k], src[i].half_extent[k] = shape.boxes[6 * i + 3 + k];
    port::render::ShapeWorldResource res;
    res.lods = lods.data(), res.local_boxes = src.data(), res.rigid_matrix = 0, res.skinned = shape.skin_count, res.lod_count = (uint8_t)nl;
    // (the model's matrix buffer: the shape's bone matrix by columns, (0, 0, 0, 1) as its last row)
    float mat[16] = {};
    for (int j = 0; j < 4; j++)
        for (int r = 0; r < 3; r++) mat[4 * j + r] = world[4 * r + j];
    mat[15] = 1;
    port::render::MatrixBuffer mb;
    mb.matrices = mat;
    boxes.assign(nbox, port::render::WorldBox{});
    port::render::ShapeWorldEntry e;
    e.resource = &res, e.world_boxes = boxes.data();
    // (as the cull's update_shape_world (hr/port/render/cull_cpu_shapes.cpp 0x8009cad0 / 0x8009d5bc) does it: every LOD's
    // boxes from the matrix buffer, then, with the model's +0x2fc bit 8, the model offset +0x2d0 added to each box's min
    // and max (lane 3 + 0). model_world_matrix_set 0x802ce300 and the full setter 0x80828170 set bit 8 exactly when they
    // split the translation into the offset, and zero the offset otherwise: so the offset is added always. The matrix
    // buffer is the world rows less that offset (the shape block's c4 rows))
    for (size_t l = 0; l < nl; l++) port::render::submesh_boxes_world_update(e, mb, (int)l);
    {
        size_t at = 0;
        for (size_t l = 0; l < nl; l++)
            for (size_t j = 0; j < shape.meshes[l].submeshes.size(); j++, at++)
                for (int i = 0; i < 3; i++) boxes[at].min[i] = boxes[at].min[i] + offset[i], boxes[at].max[i] = boxes[at].max[i] + offset[i];
    }
    return true;
}

bool submesh_world_boxes(const Shape& shape, const float world[12], const float offset[3], std::vector<float>& out) {
    out.clear();
    std::vector<port::render::WorldBox> boxes;
    if (shape.encoded || shape.meshes.empty() || !world_boxes(shape, world, offset, boxes)) return false;
    out.resize(8 * boxes.size());
    for (size_t i = 0; i < boxes.size(); i++) std::memcpy(&out[8 * i], boxes[i].min, 16), std::memcpy(&out[8 * i + 4], boxes[i].max, 16);
    return true;
}

bool ViewOccluder::read(const std::vector<uint8_t>& ob) {
    if (ob.size() < 0x6e0) return false;
    const uint8_t* b = ob.data();
    auto rd = [&](size_t at, auto& v) { std::memcpy(&v, b + at, sizeof v); };
    o = port::render::SubmeshOccluder{};
    rd(0x0, o.flags), rd(0x5c0, o.depth_row_stride), rd(0x5c8, o.depth_floor), rd(0x5d0, o.grid_nx_minus_1), rd(0x5d2, o.grid_ny_minus_1);
    int32_t rows = 0;   // (the cell rows: the current projection setup's ny, O+0x5c4; +0x5d2 is ny - 1)
    rd(0x5c4, rows);
    rd(0x5d4, o.projection_scale), rd(0x5dc, o.projection_offset), rd(0x6a0, o.skip_depth), rd(0x6b0, o.pyramid_cell_count);
    rd(0x6c0, o.level_count), rd(0x6da, o.top_level), rd(0x6de, o.projection_mode), rd(0x6df, o.corner_points), rd(0x328, o.view_rows);
    o.projection = b + 0x5a0;
    const size_t nc = o.depth_row_stride > 0 ? (size_t)o.depth_row_stride * (size_t)std::max(rows, 0) : 0;
    if (ob.size() != 0x6e0 + nc * 8 + (size_t)o.pyramid_cell_count * 12 + (size_t)o.level_count * 6) return false;
    const uint8_t* w = b + 0x6e0;
    cells.assign(nc, {}), pyramid.assign(o.pyramid_cell_count, {}), levels.assign(o.level_count, {});
    for (size_t k = 0; k < nc; k++, w += 8) std::memcpy(&cells[k].far_depth, w, 4), cells[k].bits = w[7];
    for (size_t k = 0; k < o.pyramid_cell_count; k++, w += 12)
        std::memcpy(&pyramid[k].far_depth, w, 4), std::memcpy(&pyramid[k].near_depth, w + 4, 4), pyramid[k].undecided = w[8];
    for (size_t k = 0; k < o.level_count; k++, w += 6) std::memcpy(&levels[k].row_stride, w, 2), std::memcpy(&levels[k].first_cell, w + 4, 2);
    o.depth_cells = cells.data(), o.pyramid_cells = pyramid.data(), o.levels = levels.data();
    return true;
}

bool submesh_runs(const Shape& shape, int lod, const float world[12], const float offset[3], uint32_t path_flags, const PassCull& pc,
                  const port::render::SubmeshOccluder* occluder, std::vector<std::pair<uint32_t, uint32_t>>& runs,
                  const std::vector<std::array<uint16_t, 3>>* given_list) {
    runs.clear();
    if (shape.encoded || shape.meshes.empty() || lod < 0 || lod >= (int)shape.meshes.size()) return false;
    // (render_job_record's path choice, draw_path_choose (hr/port/render/job_record.cpp), from chosen = w[SI+0x54] & the
    // job's draw flags (pc.w21). The occlusion gates are not reached: gate A needs draw-flag bit 3, which no job has
    // (kFullJob 0xc1, kOccluderOnlyJob 0x80); gate B only begins a query. Not handed over: w[SI+0x54] as model_unit_init
    // 0x8051cd68..0x8051ce74 sets bit 0 (the shape has LOD meshes and vfunc +0x30(SI, 0) above 1), STOPGAP(path-flags-derived))
    const uint32_t w54 = path_flags != kPathFlagsUnknown ? path_flags : shape.meshes[0].submeshes.size() > 1 ? 1u : 0u;
    const uint32_t f = w54 & pc.w21;
    if ((f & port::render::PathFlag::kNotWholeMesh) == 0) return false;   // (the whole mesh)
    // (the stored list's count (bit 4; unreachable, no job's draw flags have it) or neither per-submesh bit: nothing drawn)
    if (f >> port::render::PathFlag::kStoredListBit & 1) return true;
    if ((f & port::render::PathFlag::kPerSubmesh) == 0) return true;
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
    std::vector<port::render::WorldBox> boxes;
    if (!world_boxes(shape, world, offset, boxes)) return false;
    std::vector<port::render::ShapeLodMesh> meshes(nl);
    // (the run loop over the same boxes: CullBox and WorldBox are both (min vec4, max vec4))
    std::vector<port::render::MeshSubmesh> table;
    std::vector<size_t> table_at(nl);
    for (size_t l = 0; l < nl; l++) {
        table_at[l] = table.size();
        for (const auto& [off, count] : shape.meshes[l].submeshes) table.push_back({off, (int32_t)count});
    }
    for (size_t l = 0; l < nl; l++) {
        const Mesh& m = shape.meshes[l];
        meshes[l].submeshes = table.data() + table_at[l];
        meshes[l].primitive = m.primitive, meshes[l].index_format = m.index_format, meshes[l].base_vertex = m.first_vertex;
        meshes[l].submesh_count = (uint16_t)m.submeshes.size();
    }
    port::render::ShapeFshp fshp;
    fshp.lod_meshes = meshes.data(), fshp.lod_count = (uint8_t)nl;
    port::render::ShapeCullEntry ce;
    ce.fshp = &fshp, ce.world_boxes = reinterpret_cast<const port::cull::CullBox*>(boxes.data());
    static_assert(sizeof(port::cull::CullBox) == sizeof(port::render::WorldBox));
    port::render::JobHolder job;
    port::render::DrawContext ctx;
    ctx.job = &job;
    g_runs = &runs, g_index_shift = shape.meshes[lod].index_format & 63;
    auto emit_submesh_run = [&](uint16_t run_lod, uint16_t first, uint16_t count) {
        if (run_lod >= nl) return;
        const Mesh& m = shape.meshes[run_lod];
        std::vector<gsys::MeshSubmesh> subs;
        subs.reserve(m.submeshes.size());
        for (const auto& [off, cnt] : m.submeshes) subs.push_back({off, (int32_t)cnt});
        gsys::LodMesh lm{};
        lm.pSubmeshes = subs.data();
        lm.primitive = static_cast<nn::gfx::PrimitiveTopology>(m.primitive);
        lm.indexFormat = static_cast<nn::gfx::IndexFormat>(m.index_format);
        lm.baseVertex = m.first_vertex;
        lm.submeshCount = (uint16_t)subs.size();
        uint32_t first_offset = 0;
        const int32_t index_count = gsys::CalcSubmeshRangeIndexCount(lm, first, count, &first_offset);
        runs.emplace_back(first_offset >> g_index_shift, (uint32_t)index_count);
    };
    if ((f & 2) && (w54 & 3) == 3 && given_list) {   // (the list the port's cull built: draw_view_list)
        for (const auto& r : *given_list) emit_submesh_run(r[2], r[0], r[1]);
    } else if ((f & 2) && (w54 & 3) == 3 && occluder) {
        std::vector<port::render::SubmeshRange> list(shape.meshes[lod].submeshes.size() + 1);
        port::render::ItemSubmeshRuns lr;
        lr.runs = list.data(), lr.flags = 1u << port::render::SubmeshRunsFlag::kBuildBit;
        port::render::cull_cpu_shapes_submesh_runs(lr, ce, lod, w54, occluder, pc.volume);
        for (const port::render::SubmeshRange* r = list.data(); r->count != 0; r++)   // (draw_view_list: until a run of count 0)
            emit_submesh_run(r->lod, r->first, r->count);
    } else {
        port::render::draw_visible_runs(ctx, pc.volume, ce, (uint32_t)lod);
    }
    g_runs = nullptr;
    return true;
}

}  // namespace hr

// The hooks of the run loop's draw (hr/port/draw/submesh_range_tris.h, render/job_record.h) as submesh_runs calls it:
// the index buffer's address is 0, so the draw's address is the run's first byte offset into the LOD mesh's indices
namespace hr::port::render {
// (the instanced drawer's LOD mesh draws (hr/cull_shapes_port.cpp set_draws_run): recorded by their index buffer)
// (a render job's (hr/job_record_port.cpp): recorded as the item's runs by its LOD mesh's stand-in index buffer)
void index_buffer_address(const void* buffer, uint64_t out[2]) {
    out[0] = 0, out[1] = 0;
    if (!g_runs && !hr::cull_port_drawer_active() && hr::job_hooks::index_buffer(buffer)) return;
    if (!g_runs) hr::cull_port_drawer_index_buffer(buffer);
}
void nvn_command_buffer_draw_elements_instanced(uint64_t, uint32_t, uint32_t, int32_t count, uint64_t index_address, int32_t,
                                                int32_t, int32_t) {
    if (!g_runs && !hr::cull_port_drawer_active() && hr::job_hooks::active()) return hr::job_hooks::draw_elements(count, index_address);
    if (!g_runs && hr::cull_port_drawer_active()) return;
    if (!g_runs) std::abort();
    g_runs->emplace_back((uint32_t)(index_address >> g_index_shift), (uint32_t)count);
}
}  // namespace hr::port::render
