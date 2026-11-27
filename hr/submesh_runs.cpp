// A shape's submesh runs (submesh_runs.h).
#include "submesh_runs.h"
#include "view_occluder.h"

#include <cstdlib>
#include <cstring>

#include "bfres.h"
#include "port/rjr_run_loop.h"
#include "port/rjr_submesh_draw.h"
#include "port/submesh_boxes_world_update.h"
#include "port/render/job_record_types.h"

namespace hr {

namespace {
/// The runs the run loop's draws hand to the hooks below (set around rjr_run_loop)
std::vector<std::pair<uint32_t, uint32_t>>* g_runs = nullptr;
uint32_t g_index_shift = 0;
}  // namespace

/// Every LOD's submesh boxes in world space, LOD after LOD, as submesh_boxes_world_update writes [entry+0x40]
static bool world_boxes(const Shape& shape, const float world[12], const float offset[3], std::vector<port::ccs::WorldBox>& boxes) {
    const size_t nl = shape.meshes.size();
    std::vector<port::ccs::ShapeLod> lods(nl);
    size_t nbox = 0, nsrc = 0;
    for (size_t l = 0; l < nl; l++) {
        const Mesh& m = shape.meshes[l];
        lods[l].h34 = (uint16_t)m.submeshes.size();
        nbox += m.submeshes.size(), nsrc += m.submeshes.size() + 1;
    }
    if (shape.boxes.size() < 6 * nsrc) return false;
    std::vector<port::ccs::ShapeBox> src(nsrc);
    for (size_t i = 0; i < nsrc; i++)
        for (int k = 0; k < 3; k++) src[i].c[k] = shape.boxes[6 * i + k], src[i].e[k] = shape.boxes[6 * i + 3 + k];
    port::ccs::ShapeRes res;
    res.q18 = lods.data(), res.q38 = src.data(), res.h54 = 0, res.b5a = shape.skin_count, res.b5b = (uint8_t)nl;
    // (the model's matrix buffer: the shape's bone matrix by columns, (0, 0, 0, 1) as its last row)
    float mat[16] = {};
    for (int j = 0; j < 4; j++)
        for (int r = 0; r < 3; r++) mat[4 * j + r] = world[4 * r + j];
    mat[15] = 1;
    port::ccs::MatrixBuffer mb;
    mb.q20 = mat;
    boxes.assign(nbox, port::ccs::WorldBox{});
    port::ccs::ShapeEntry e;
    e.q00 = &res, e.q40 = boxes.data();
    // (as the cull's update_shape_world (hr/port/render/cull_cpu_shapes.cpp 0x8009cad0 / 0x8009d5bc) does it: every LOD's
    // boxes from the matrix buffer, then, with the model's +0x2fc bit 8, the model offset +0x2d0 added to each box's min
    // and max (lane 3 + 0). model_world_matrix_set 0x802ce300 and the full setter 0x80828170 set bit 8 exactly when they
    // split the translation into the offset, and zero the offset otherwise: so the offset is added always. The matrix
    // buffer is the world rows less that offset (the shape block's c4 rows))
    for (size_t l = 0; l < nl; l++) port::ccs::submesh_boxes_world_update(e, mb, (int)l);
    {
        size_t at = 0;
        for (size_t l = 0; l < nl; l++)
            for (size_t j = 0; j < shape.meshes[l].submeshes.size(); j++, at++)
                for (int i = 0; i < 3; i++) boxes[at].lo[i] = boxes[at].lo[i] + offset[i], boxes[at].hi[i] = boxes[at].hi[i] + offset[i];
    }
    return true;
}

bool submesh_world_boxes(const Shape& shape, const float world[12], const float offset[3], std::vector<float>& out) {
    out.clear();
    std::vector<port::ccs::WorldBox> boxes;
    if (shape.encoded || shape.meshes.empty() || !world_boxes(shape, world, offset, boxes)) return false;
    out.resize(8 * boxes.size());
    for (size_t i = 0; i < boxes.size(); i++) std::memcpy(&out[8 * i], boxes[i].lo, 16), std::memcpy(&out[8 * i + 4], boxes[i].hi, 16);
    return true;
}

bool ViewOccluder::read(const std::vector<uint8_t>& ob) {
    if (ob.size() < 0x6e0) return false;
    const uint8_t* b = ob.data();
    auto rd = [&](size_t at, auto& v) { std::memcpy(&v, b + at, sizeof v); };
    o = port::CcsOccluder{};
    rd(0x0, o.w000), rd(0x5c0, o.w5c0), rd(0x5c8, o.f5c8), rd(0x5d0, o.h5d0), rd(0x5d2, o.h5d2), rd(0x5d4, o.f5d4), rd(0x5dc, o.f5dc);
    rd(0x6a0, o.f6a0), rd(0x6b0, o.w6b0), rd(0x6c0, o.w6c0), rd(0x6da, o.b6da), rd(0x6de, o.b6de), rd(0x6df, o.b6df), rd(0x328, o.f328);
    o.p5a0 = b + 0x5a0;
    const size_t nc = o.w5c0 > 0 ? (size_t)o.w5c0 * o.h5d2 : 0;
    if (ob.size() != 0x6e0 + nc * 8 + (size_t)o.w6b0 * 12 + (size_t)o.w6c0 * 6) return false;
    const uint8_t* w = b + 0x6e0;
    cells.assign(nc, {}), pyramid.assign(o.w6b0, {}), levels.assign(o.w6c0, {});
    for (size_t k = 0; k < nc; k++, w += 8) std::memcpy(&cells[k].f00, w, 4), cells[k].b07 = w[7];
    for (size_t k = 0; k < o.w6b0; k++, w += 12) std::memcpy(&pyramid[k].f00, w, 4), std::memcpy(&pyramid[k].f04, w + 4, 4), pyramid[k].b08 = w[8];
    for (size_t k = 0; k < o.w6c0; k++, w += 6) std::memcpy(&levels[k].h00, w, 2), std::memcpy(&levels[k].h04, w + 4, 2);
    o.q668 = cells.data(), o.q6b8 = pyramid.data(), o.q6c8 = levels.data();
    return true;
}

bool submesh_runs(const Shape& shape, int lod, const float world[12], const float offset[3], uint32_t path_flags, const PassCull& pc,
                  const port::CcsOccluder* occluder, std::vector<std::pair<uint32_t, uint32_t>>& runs) {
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
    // list cull_cpu_shapes builds when w[SI+0x54] & 3 == 3 (hr/port/ccs_submesh_runs.h): with bit 7 and the view's
    // occluder O the submeshes inside the volume and not occluded, else the same runs as the run loop. Taken as built
    // whenever w & 3 == 3 and O is handed over ([SI+0x78] non-null, the cull reaching the builder, its cull volume
    // the job's: STOPGAP(submesh-runs-list)). Bit 7 without a list: draw_unoccluded_runs, the job's occluder and its
    // threshold w[VR+0x2e8] not handed over: the visible runs, STOPGAP(submesh-runs-occluder))
    // (submesh_boxes_world_update writes no box for a skinned shape: what its boxes hold is U, so it is drawn whole,
    // STOPGAP(submesh-runs-skinned))
    if (shape.skin_count != 0) return false;
    const size_t nl = shape.meshes.size();
    std::vector<port::ccs::WorldBox> boxes;
    if (!world_boxes(shape, world, offset, boxes)) return false;
    std::vector<port::CcsMesh> meshes(nl);
    // (the run loop over the same boxes: CullBox and WorldBox are both (min vec4, max vec4))
    std::vector<port::CcsSubmesh> table;
    std::vector<size_t> table_at(nl);
    for (size_t l = 0; l < nl; l++) {
        table_at[l] = table.size();
        for (const auto& [off, count] : shape.meshes[l].submeshes) table.push_back({off, count});
    }
    for (size_t l = 0; l < nl; l++) {
        const Mesh& m = shape.meshes[l];
        meshes[l].q00 = table.data() + table_at[l];
        meshes[l].w24 = m.primitive, meshes[l].w28 = m.index_format, meshes[l].w30 = m.first_vertex;
        meshes[l].h34 = (uint16_t)m.submeshes.size();
    }
    port::CcsFshp fshp;
    fshp.q18 = meshes.data(), fshp.b5b = (uint8_t)nl;
    port::CcsShapeEntry ce;
    ce.q00 = &fshp, ce.q40 = reinterpret_cast<const port::CullBox*>(boxes.data());
    static_assert(sizeof(port::CullBox) == sizeof(port::ccs::WorldBox));
    port::RjrJob job;
    port::RjrCtx ctx;
    ctx.q28 = &job;
    g_runs = &runs, g_index_shift = shape.meshes[lod].index_format & 63;
    if ((f & 2) && (w54 & 3) == 3 && occluder && !std::getenv("HR_RUNS_LIST_OFF")) {   // (HR_RUNS_LIST_OFF: TMPDIAG(runs-list) A/B)
        std::vector<port::CcsRun> list(shape.meshes[lod].submeshes.size() + 1);
        port::CcsSubmeshList lr;
        lr.q00 = list.data(), lr.b11 = 1;
        port::ccs_submesh_runs(lr, ce, lod, w54, occluder, pc.volume);
        for (const port::CcsRun* r = list.data(); r->h02 != 0; r++)   // (rjr_list_draw: until a run of count 0)
            port::rjr_mesh_draw_tris(meshes[r->h04], job.q0d8, r->h00, r->h02, 1, 1);
    } else {
        port::rjr_run_loop(ctx, pc.volume, ce, (uint32_t)lod);
    }
    g_runs = nullptr;
    return true;
}

}  // namespace hr

// The hooks of the run loop's draw (hr/port/rjr_submesh_draw.h) as submesh_runs calls it: the index buffer's address
// is 0, so the draw's address is the run's first byte offset into the LOD mesh's indices
namespace hr::port {
void hook_ccs_buffer_address(const void*, uint64_t out[2]) { out[0] = 0, out[1] = 0; }
// (the run builder's draw with a null list (ccs_submesh_runs.h): submesh_runs always gives it a list)
void hook_ccs_draw_elements_instanced(uint64_t, uint32_t, uint32_t, const uint64_t*, uint32_t, uint32_t, uint32_t, uint32_t) { std::abort(); }
void hook_rjr_nvn_draw_elements_instanced(uint64_t, uint32_t, uint32_t, int32_t count, uint64_t index_address, int32_t,
                                          int32_t, int32_t) {
    if (!g_runs) std::abort();
    g_runs->emplace_back((uint32_t)(index_address >> g_index_shift), (uint32_t)count);
}
}  // namespace hr::port
