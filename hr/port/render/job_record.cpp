// render_job_record 0x80084de0 (its draw path), draw_elements_instanced 0x8008f840 and draw_material_bind 0x8008fc00's
// program choice, in address order; the overview and the verified ranges are in render/job_record.h. Exactness: every
// float operation, its order and each std::fma are the engine's; the compares keep the A64 NaN behaviour noted where
// it matters; the integer widths and signedness are the code's.
#include "port/render/job_record.h"

#include <cmath>

#include "port/a64.h"
#include "port/cull/occluder_sphere.h"
#include "port/draw/run_list.h"
#include "port/draw/run_list_bound.h"
#include "port/draw/submesh_range.h"
#include "port/draw/submesh_range_tris.h"

// The literal form had these functions in separate translation units, so each call between them was an external call.
// Merged into one unit they stay out of line and opaque to the caller (no inlining, no interprocedural register or
// side-effect analysis), which keeps every caller's code as before: g++'s noipa, clang++'s noinline.
#if defined(__clang__)
#define HR_PORT_SEPARATE [[gnu::noinline]]
#else
#define HR_PORT_SEPARATE [[gnu::noipa]]
#endif

namespace hr::port::render {

using cull::CullBox;
using cull::Occluder;
using cull::OccluderDepthCell;
using cull::OccluderLevel;
using cull::OccluderPyramidCell;
using cull::OccluderRect;
using draw::Submesh;
using draw::SubmeshCursor;
using draw::triangles_from_indices;

/// cull_occluder_rect_points 0x800a7f00 (hr/port/render/cull_cpu_shapes.cpp)
void cull_occluder_rect_points(const cull::Occluder& o, cull::OccluderRect& rect, const float (*points)[3], int32_t n);
/// cull_submesh_next_visible 0x800a8120 (hr/port/render/cull_cpu_shapes.cpp)
bool cull_submesh_next_visible(const ShapeCullEntry& entry, SubmeshCursor& c, const cull::CullVolume& v, int32_t lod);

// ==== render_job_record 0x80084de0 ====================================================================================

/// The job mask: which specialisation of the record loop the job runs, and the draw flags every record's path choice
/// ands with the item's path flags. The draw flags come from the pass's flags and the pass word (occluder-only jobs
/// keep only PathFlag::kOccluder; a job in the pass's main view adds kViewList; the gate bit adds kGateA). The mask
/// gathers the pass word's select bits (gated by the pass flags), the queue bit, the key's unk_0c and the key's mask
/// function; the same selects go into the context's flags 16..18. Two state calls (meaning unknown) run in between.
JobMaskResult job_mask_compute(DrawContext& ctx, RenderPass& pass, const PassKey& key, const DrawQueue& queue,
                               const MaskFunctions& functions) {
    const uint64_t word = ctx.pass_word;
    // 0x80085bb4..0x80085bd0, 0x80086c58, 0x80086fe8: the draw flags
    uint32_t draw_flags;
    if (pass.flags >> PassFlag::kNoDrawFlagsBit & 1) {
        draw_flags = 0;
    } else {
        const uint32_t job = (word >> PassWord::kOccluderOnlyBit & 1) ? PathFlag::kOccluderOnlyJob : PathFlag::kFullJob;
        draw_flags = (uint32_t)ctx.view_index == (uint32_t)(int32_t)pass.main_view_index
                         ? (job | PathFlag::kViewList) : job;                     // 0x80085bd0 (ldrb vs ldrsb)
    }
    // 0x80085be8..0x80085c00: the two state calls
    const uint64_t cmd = ctx.job->command_buffer;
    command_set_pass_state_a(cmd, pass.state_a);
    command_set_pass_state_b(cmd, pass.state_b);
    // 0x80085c04..0x80085c1c, 0x80086f68..0x80086f84: the gate bit and the first view
    const uint64_t gate = word & PassWord::kGateA;
    const uint32_t gate_flags = (word >> PassWord::kGateABit & 1) ? PathFlag::kGateA : 0u;
    uint32_t first_view = (uint8_t)pass.first_view;
    if (gate && first_view == RenderPass::kNoFirstView) {
        first_view = key.view_index;
        pass.first_view = (int8_t)(uint8_t)first_view;
    }
    uint64_t first_view_bit = 0;
    if ((int32_t)key.view_index == (int32_t)(int8_t)(uint8_t)first_view)          // 0x80085c1c sxtb
        first_view_bit = (word & PassWord::kFirstView) >> 30;                     // 0x80086f84: bit 31 -> kFirstView
    // 0x80085c38..0x80085c78: the selects and the context's flags 16..18
    const uint32_t select = pass.flags >> PassFlag::kMaskSelectBit & 1;
    const uint32_t sel40 = select & (uint32_t)(word >> PassWord::kMaskSel40Bit & 1);
    const uint32_t sel20 = select & (uint32_t)(word >> PassWord::kMaskSel20Bit & 1);
    const uint32_t sel80 = (uint32_t)(word >> PassWord::kMaskSel80Bit & 1) & ((uint32_t)pass.flags >> PassFlag::kMaskSelect80Bit);
    ctx.flags = (ctx.flags & ~ContextFlag::kMaskSels) | (sel40 ? ContextFlag::kMaskSel40 : 0u) |
                ((sel20 ? ContextFlag::kMaskSel20 : 0u) | (sel80 ? ContextFlag::kMaskSel80 : 0u));
    // 0x80085c7c..0x80085c8c, 0x80087000: the queue bit
    uint64_t queue_bit = 0;
    if (word >> PassWord::kMaskQueueBit & 1) {
        if (pass.queue_flags & PassQueueFlag::kForceMaskQueue) queue_bit = JobMask::kQueue;
        else queue_bit = (uint64_t)(queue.flags & QueueFlag::kMaskQueue) << 4;
    }
    // 0x80085cac, 0x80086f9c, 0x800873cc..0x800873e0: the key's mask function
    uint64_t function_bit;
    if (key.mask_function == functions.gives_zero) function_bit = 0;
    else if (key.mask_function == functions.gives_one) function_bit = 1;
    else function_bit = pass_key_mask_function(&key) & 1;
    const uint64_t unk_0c_bit = key.unk_0c != PassKey::kNoUnk0c ? JobMask::kUnk0c : 0;         // 0x80085cbc / 0x80086fa8
    // 0x80085cd8..0x80085d1c: the result
    JobMaskResult m;
    m.draw_flags = draw_flags | gate_flags;
    uint64_t mask = first_view_bit | ((word >> PassWord::kMask8Shift) & JobMask::kPassBit33);
    mask |= (sel20 & 1) ? JobMask::kSel20 : 0;
    mask |= (sel40 & 1) ? JobMask::kSel40 : 0;
    mask = mask | (((sel80 & 1) ? JobMask::kSel80 : 0) | queue_bit);
    m.mask = (uint32_t)(mask | (unk_0c_bit | function_bit));
    return m;
}

/// The job's records and the dispatch to the record loop its mask selects. The range is the job's chunk of the queue
/// (count kToEnd: to the queue's end). Mask kInlineLoop runs the clone render_job_record inlines (ported); every
/// other mask runs a clone of the same body (the two inline clones 0 and 0x80 and the table g_84c29878), not ported.
/// A count below 1 draws nothing (the clones' entry test, 0x80086640).
void job_records_dispatch(DrawContext& ctx, const PassKey& key, const DrawQueue& queue, const QueueRange& range,
                          const JobMaskResult& mask, const RecordLoopDefaults& defaults) {
    // 0x80085d30..0x80085d50, 0x80086fb4
    const int32_t start = range.start;
    int32_t count = range.count;
    const QueueRecord* const* records = queue.records + (int64_t)start;
    if (count == QueueRange::kToEnd) count = (int32_t)((uint32_t)queue.record_count - (uint32_t)start);
    const uint32_t item_mask = key.item_mask;
    // 0x80086634..0x80086668: the inline clone
    if (mask.mask == JobMask::kInlineLoop) {
        if (count < 1) return;
        record_loop_inline(ctx, records, 0, (int64_t)(uint32_t)count, item_mask, mask.draw_flags, defaults);
        return;
    }
    record_loop_specialised(mask.mask, records, count, &ctx, item_mask, key.unk_0c, mask.draw_flags);   // 0x800865a8 / 0x80085d6c / 0x80086690
}

namespace {

constexpr int kReportSlotShift = 5;   // a query report slot is 32 bytes

/// 0x80087640..0x800876dc: the occlusion query's report. The slot index is the list's base (unk_0c · unk_0f) plus
/// blocks_per_view · view + the shape index; its dirty byte is clamped to index 0 when out of range (unsigned), the
/// report address is not (a 32-bit product zero-extended). The samples-passed counter is reported into the slot.
void query_report_write(const DrawContext& ctx, ViewBlockList* blocks, const DrawModel& model, uint32_t per_view,
                        uint32_t view, uint32_t shape_index) {
    if (blocks == nullptr) return;                                            // 0x80087640
    if (model.unk_48 != 0) return;                                            // 0x80087650
    const uint32_t index = per_view * view + shape_index;                     // 0x80087664 madd
    uint32_t dirty = (uint32_t)blocks->unk_0c * blocks->unk_0f + index;       // 0x80087674
    dirty = dirty < blocks->dirty_count ? dirty : 0;                          // 0x80087680 csel lo
    blocks->dirty[(int64_t)(int32_t)dirty] |= ViewBlockList::kDirty;          // 0x8008768c sxtw
    const uint64_t cmd = ctx.job->command_buffer;                             // 0x80087690
    const uint64_t base = block_buffer_gpu_address(&blocks->buffer);          // 0x800876a0
    const uint32_t block = (uint32_t)blocks->unk_0c * blocks->unk_0f + index; // 0x800876ac
    command_report_counter(cmd, base + ((uint64_t)block << kReportSlotShift));   // 0x800876b0..0x800876d8
}

}  // namespace

/// The kInlineLoop clone's record loop. Per record in the pass: rebind the state group and class when they change,
/// begin the model's block bind, then either let the item draw itself (a non-default drawer) or, below the item's LOD
/// limit, set the geometry mode, bind the material (draw_material_bind) and draw by the path choice, adding the
/// triangles; finally mark and bind the model's per-view block. Hooked here: the state group and class blocks, the
/// material bind (its program choice is draw_material_bind_entry), the command writes. The loop's exit 0x80086694 (the
/// job's end) is the caller's.
HR_PORT_SEPARATE void record_loop_inline(DrawContext& ctx, const QueueRecord* const* records, int64_t first, int64_t end,
                        uint32_t item_mask, uint32_t draw_flags, const RecordLoopDefaults& defaults) {
    int64_t i = first;
    if (i == end) return;                                                     // (the clone's entry test: the caller's)
    while (true) {
        // 0x80087460..0x800874a8: the record's pass, state group and class
        const QueueRecord& record = *records[i];
        if ((record.pass_mask & item_mask) == 0) {
            ++i;
            if (i == end) return;
            continue;
        }
        const uint32_t state = record.state;
        const uint32_t group = state >> RecordState::kGroupBit & 1;
        if ((int32_t)group != (int32_t)ctx.state_group) bind_state_group(ctx, record, group);   // 0x8008748c
        uint32_t state_class = state & RecordState::kClassMask;
        if (ctx.state_class_mask & record.pass_mask) {                        // 0x8008749c
            if (state >> RecordState::kClassAdjustBit & 1)
                state_class |= (ctx.flags >> StateClass::kAdjustShift) & StateClass::kAdjust;   // 0x80088568
            else state_class |= StateClass::kUnadjusted;                      // 0x800884a8
        }
        if (ctx.state_class != (uint8_t)state_class) bind_state_class(ctx, record, state_class);   // 0x800874a8
        // 0x800874ac..0x80087528: the model's block count and the block begin (0x80088300: the count's vfunc)
        const ShapeItem& item = *record.item;
        const uint32_t view = ctx.view_slot;
        const DrawModel& model = *item.model;
        ViewBlockList* blocks = model.view_block_lists[view];
        const uint32_t per_view = model.blocks_per_view_function == defaults.blocks_per_view_function
                                      ? model.blocks_per_view : model_blocks_per_view(&model);
        const uint32_t shape_index = item.shape_index;
        if (blocks != nullptr && model.unk_48 == 0) command_reset_counter(ctx.job->command_buffer);
        ++i;
        // 0x80087540..0x8008758c, 0x800876e8..0x80087704, 0x800882b0..0x800882fc: the draw
        const uint32_t lod = state >> RecordState::kLodShift & RecordState::kLodMask;
        if (item.drawer != defaults.item_drawer) {
            item_draw_self(&item, &ctx, lod, draw_flags);                     // 0x800876f8
        } else if (lod < (uint32_t)(item.lod_limit_bits >> ShapeItem::kLodLimitShift & ShapeItem::kLodLimitMask)) {   // 0x80087564 b.hs: the tail
            const uint8_t mode = item.shape->geometry_mode;
            if (mode != ctx.geometry_mode) {                                  // 0x80087578
                ctx.geometry_mode = mode;
                command_set_geometry_mode(ctx.job->command_buffer, mode);     // 0x800882cc
                if (mode == GeometryMode::kMode1 || (ctx.flags & ContextFlag::kGeometryMode1))   // 0x800882dc ccmp
                    ctx.flags = (ctx.flags & ~ContextFlag::kGeometryMode1) |
                                (mode == GeometryMode::kMode1 ? ContextFlag::kGeometryMode1 : 0u);
            }
            if (draw_material_bind(&ctx, &item, 0) & 1) {                     // 0x8008758c / 0x80087590
                int32_t triangles = 0;
                if (draw_path_choose(ctx, item, lod, draw_flags, &triangles))
                    ctx.triangle_count = ctx.triangle_count + triangles;      // 0x80087628..0x8008763c
            }
        }
        query_report_write(ctx, blocks, model, per_view, view, shape_index);    // 0x80087640 / 0x800876fc
        if (i == end) return;                                                 // 0x800876dc (0x80086694)
    }
}

/// The path choice after a successful material bind. The occlusion gates run first (gate A may refuse the draw, gate
/// B only begins a query); the path flags are re-read after each. Then, from path_flags & draw_flags: the whole mesh,
/// the stored list's count (unreachable: the draw flags never have kStoredList, I), nothing (unreachable likewise), the
/// per-view list when its LOD matches, the occluder path when there is an occluder, else the visible runs. The view
/// is RenderPass::views[ctx.view_index], unclamped (0xff is not tested here, unknown).
HR_PORT_SEPARATE bool draw_path_choose(const DrawContext& ctx, const ShapeItem& item, uint32_t lod, uint32_t draw_flags,
                      int32_t* triangles) {
    // 0x80087594..0x800875a4, 0x80088534..0x80088564: the gates
    uint32_t path = item.path_flags;
    if (draw_flags & PathFlag::kGateA & path) {                               // 0x8008759c tst [sp+0x78]
        if (!(occl_gating_a(item.occlusion_query, ctx.job, ctx.view_slot, 0) & 1)) return false;   // 0x80088548
        path = item.path_flags;
    }
    if (path >> PathFlag::kGateBBit & 1) {                                    // 0x800875a4
        occl_gating_b(&item, &ctx);                                           // 0x8008855c
        path = item.path_flags;
    }
    // 0x800875a8..0x8008773c, 0x800885e8..0x8008860c: the whole mesh, the stored list, the per-view list
    const ShapeResource& shape = *item.shape;
    const uint32_t chosen = path & draw_flags;
    if ((chosen & PathFlag::kNotWholeMesh) == 0) {                            // 0x800875bc
        *triangles = draw_whole_mesh(ctx, item, lod);
        return true;
    }
    if (chosen >> PathFlag::kStoredListBit & 1) {                             // 0x80087708
        occl_gating_c(item.occlusion_query, ctx.job, ctx.view_slot);          // 0x800885fc
        *triangles = shape.lod_draw_lists[lod].triangle_count;                // 0x80088600..0x80087624
        return true;
    }
    if ((chosen & PathFlag::kPerSubmesh) == 0) {                              // 0x80087714
        *triangles = 0;                                                       // 0x800885e8
        return true;
    }
    if ((chosen >> PathFlag::kViewListBit & 1) && item.view_lists != nullptr) {   // 0x8008771c, 0x80087724
        const ViewSubmeshList& list = item.view_lists[ctx.view_slot];
        if ((int32_t)lod == (int32_t)list.lod) {                              // 0x80087734 ldrsb; cmp w24
            *triangles = draw_view_list(ctx, list, shape, lod);
            return true;
        }
    }
    // 0x80087dc4..0x80087e10, 0x80088458: the occluder path or the run loop
    const bool no_occluder = ctx.occluder == nullptr;                         // cset w10, eq
    const PassView& pass_view = ctx.pass->views[ctx.view_index];              // 0x80087de8 (unclamped)
    const ShapeEntry& entry = item.model->shape_entries[item.shape_index];    // 0x80087dfc
    if (!(chosen >> PathFlag::kOccluderBit & 1) || no_occluder)               // 0x80087dd0 -> 0x80088458; 0x80087e10
        *triangles = draw_visible_runs(ctx, *pass_view.cull_volume, entry, lod);
    else
        *triangles = draw_unoccluded_runs(ctx, *pass_view.cull_volume, entry, lod);
    return true;
}

/// The whole-mesh path: the LOD in one call. A single instance with a valid precompiled list (and the context allowing
/// lists) calls the list; otherwise the mesh kind decides: the indexed LOD mesh (instances = the item's count, at
/// least 1, base instance 0) or the mesh tasks. The triangles counted are the LOD list's stored count in every case
/// (0x80087618..0x80087624). The inline list copy 0x80088590..0x80088748 is the command_call_list hook.
HR_PORT_SEPARATE int32_t draw_whole_mesh(const DrawContext& ctx, const ShapeItem& item, uint32_t lod) {
    const ShapeResource& shape = *item.shape;                                 // x22 (0x800875a8)
    const uint64_t cmd = ctx.job->command_buffer;
    // 0x800875c0..0x80087614: the instance count, the precompiled list
    const uint32_t count = item.instance_count;
    const int32_t instances = (int32_t)(count > 1 ? count : 1);               // csinc w4, w8, wzr, hi
    bool listed = false;
    if (!(count > 1)) {                                                       // 0x800875cc b.hi
        const LodDrawList& list = shape.lod_draw_lists[lod];
        if ((list.flags & LodDrawList::kValid) && (ctx.flags >> ContextFlag::kPrecompiledListsBit & 1)) {
            command_call_list(cmd, &list.command_list);                       // 0x800875f4..0x80087614
            listed = true;
        }
    }
    // 0x80088468..0x800884a0, 0x80088a08..0x80088a34, 0x80089458..0x80089480: the mesh (other kinds: no draw)
    if (!listed) {
        const MeshKind kind = shape.mesh_kind;
        if (kind == MeshKind::kIndexed) {
            const LodMesh& mesh = shape.fshp->lod_meshes[lod];
            draw::draw_mesh_submesh_range(mesh, cmd, 0, mesh.submesh_count, instances, 0);   // 0x80088490
        } else if (kind == MeshKind::kMeshTaskGroups) {
            command_draw_mesh_tasks(cmd, 0, (shape.mesh_task_count + 0x1f) >> 5);   // 0x80088a30
        } else if (kind == MeshKind::kMeshTasks) {
            command_draw_mesh_tasks(cmd, 0, shape.mesh_task_count);           // 0x8008947c
        }
    }
    return shape.lod_draw_lists[lod].triangle_count;                          // 0x80087624
}

constexpr int64_t kRunBytes = 6;   // a SubmeshRun in the engine's scratch

/// The per-view list path: the item's submesh runs for its LOD (cull_cpu_shapes built them), one draw per run, each
/// run {first, count, LOD} drawing the submeshes of mesh run.LOD with 1 instance, base instance 1. With a second run
/// list the runs drawn are the intersection, built in the per-core scratch; when the scratch cannot hold the bound,
/// nothing is drawn (0x80088638 b.ls). The walk ends at the first run of count 0.
HR_PORT_SEPARATE int32_t draw_view_list(const DrawContext& ctx, const ViewSubmeshList& list, const ShapeResource& shape, uint32_t lod) {
    const Fshp& fshp = *shape.fshp;                                           // 0x80087748
    const uint64_t cmd = ctx.job->command_buffer;
    const SubmeshRun* runs = list.runs;                                       // 0x80087750
    int32_t triangles = 0;
    // 0x80087740..0x8008780c: the runs alone (draw_mesh_submesh_range's sequence inline)
    if (list.second_runs == nullptr) {
        if (runs->count == 0) return 0;                                         // 0x8008775c -> 0x80088650
        for (const SubmeshRun* run = runs; run->count != 0; ++run) {            // 0x80087804 ldrh [x24], #6
            const LodMesh& mesh = fshp.lod_meshes[run->lod];                         // 0x80087778 umaddl w9, 0x38
            uint32_t offset = 0;
            const int32_t n = draw::submesh_range_index_count(mesh, run->first, run->count, &offset);
            uint64_t address[2] = {0, 0};                                     // 0x80087798
            index_buffer_address(mesh.index_buffer, address);                       // 0x800877ac f_8002a5f0
            address[0] = address[0] + offset;
            draw_elements_instanced(cmd, mesh.primitive, mesh.index_format, address, n, (int32_t)mesh.base_vertex, 1, 1);   // 0x800877e4
            triangles = triangles_from_indices(n) + triangles;                // 0x80087800
        }
        return triangles;
    }
    // 0x80088610..0x800886c4: the intersection with the second list
    const int32_t bound = draw::draw_run_list_bound(fshp.lod_count, fshp.lod_meshes[lod].submesh_count);
    if (!((uint64_t)((int64_t)bound * kRunBytes) <= (uint64_t)ctx.scratch_size)) return 0;   // 0x8008863c b.ls
    SubmeshRun* out = reinterpret_cast<SubmeshRun*>(ctx.scratch);
    draw::draw_run_list_intersect(out, runs, list.second_runs);               // 0x80088674
    if (out->count == 0) return 0;                                              // 0x8008867c
    for (const SubmeshRun* run = out; run->count != 0; ++run)                   // 0x800886b8
        triangles = draw::draw_mesh_submesh_range_tris(fshp.lod_meshes[run->lod], cmd, run->first, run->count, 1, 1) + triangles;
    return triangles;
}

namespace {

int32_t sub_w(int32_t a, int32_t b) { return (int32_t)((uint32_t)a - (uint32_t)b); }
int32_t max0_w(int32_t a) { return a < 0 ? 0 : a; }   // bic w, w, w, asr #31

/// fcmp v, #0; fneg; fcsel lt: −v when v < 0 or unordered
float sel_abs(float v) { return !(v >= 0.0f) ? -v : v; }

/// The pyramid and the depth cells over rect, as cull_occluder_sphere_test B2..B23 (hr/port/cull_occluder.cpp) with
/// the box's nearest depth. Returns 1 when every cell covers the box (occluded), with bits 1..2 the depth cells' flags;
/// 0 when a cell lies behind the box.
uint32_t occluder_box_cells(const Occluder& o, const OccluderRect& rect, float nearest) {
    const uint32_t res = 1u & ~(o.flags >> 1);
    int32_t level = (int8_t)o.top_level;
    // the pyramid, from the coarsest level down
    if (level >= 0) {
        const int32_t x0 = rect.x0, y0 = rect.y0, x1 = rect.x1, y1 = rect.y1;
        for (;;) {
            const uint32_t sh = (uint32_t)(level + 1) & 31;
            int32_t cy = y0 >> sh;
            const int32_t cy1 = y1 >> sh;
            if (cy > cy1) return res;
            const int32_t cx = x0 >> sh, cx1 = x1 >> sh;
            const uint32_t li = (uint32_t)level < o.level_count ? (uint32_t)level : 0;
            if (cx > cx1) return res;
            const OccluderLevel& L = o.levels[li];
            const uint32_t stride = L.row_stride;
            uint32_t start = (uint32_t)cy * stride + (uint32_t)cx + L.first_cell;
            const int32_t width = cx1 - cx + 1;
            bool descend = false;
            for (;;) {
                int32_t k = width;
                uint32_t c = start;
                for (;;) {
                    const uint32_t ci = c < o.pyramid_cell_count ? c : 0;
                    const OccluderPyramidCell& cell = o.pyramid_cells[(int32_t)ci];
                    if (nearest < cell.far_depth) return 0;
                    if (cell.undecided & 3) {
                        descend = true;
                        break;
                    }
                    if (!(cell.near_depth < nearest)) {                          // b.pl: >= or unordered
                        descend = true;
                        break;
                    }
                    c = c + 1;
                    k = k - 1;
                    if (k == 0) break;
                }
                if (descend) break;
                start = start + stride;
                const bool last = cy == cy1;
                cy = cy + 1;
                if (last) return res;
            }
            const bool more = level > 0;
            level = level - 1;
            if (!more) break;
        }
    }
    // the depth cells
    const int32_t x0 = rect.x0, y0 = rect.y0, x1 = rect.x1, y1 = rect.y1;
    if (y0 > y1) return res;
    if (x0 > x1) return res;
    const int64_t stride = o.depth_row_stride;
    const OccluderDepthCell* row = o.depth_cells + stride * (int64_t)y0 + (int64_t)x0;
    const int32_t width = x1 - x0 + 1;
    uint32_t bits = 0;
    int64_t y = y0;
    for (;;) {
        const OccluderDepthCell* c = row;
        int32_t k = width;
        do {
            if (nearest < c->far_depth) return 0;
            bits = c->bits | bits;
            k = k - 1;
            c++;
        } while (k != 0);
        const int32_t end = y1 + 1;
        y = y + 1;
        row += stride;
        if (end == (int32_t)y) break;
    }
    return res | (bits & 3) << 1;
}

}  // namespace

/// The occluder box test of one submesh box (render_job_record 0x80087eb0.. with 0x800890e4.. / 0x8008831c.. for a
/// run's first submesh, 0x80088a80..0x800890d0 for the next ones). The engine inlines the test here, twice, and again in
/// cull_cpu_shapes (hr/port/ccs_submesh_runs.cpp ccs_submesh_occluded): this is render_job_record's own copy, the same
/// operations. The box's view depth and extent give its nearest depth; nearer than the occluder's near limit is
/// visible (b.mi). Else its cell rectangle (the 8 corners through cull_occluder_rect_points in mode 1, the inline
/// perspective rectangle otherwise) is tested against the occluder's pyramid and depth cells; occluded when that gives
/// 1. Kept out of line (as the literal form's call was) so the callers compile as before.
HR_PORT_SEPARATE bool submesh_box_occluded(const BoxOccluder& o, const CullBox& b) {
    // the box's centre and half extent
    const float t10 = 0.5f * (b.min[0] + b.max[0]);
    const float t11 = (b.min[1] + b.max[1]) * 0.5f;
    const float t13 = (b.min[2] + b.max[2]) * 0.5f;
    const float t14 = 0.5f * (b.max[0] - b.min[0]);
    const float t16 = (b.max[1] - b.min[1]) * 0.5f;
    const float t18 = (b.max[2] - b.min[2]) * 0.5f;
    const float (*R)[4] = o.view_rows;                                          // O+0x328, +0x338, +0x348: the view rows
    // the view depth and the depth extent (row 2)
    const float zc = R[2][3] + std::fma(R[2][2], t13, std::fma(R[2][0], t10, R[2][1] * t11));
    const float ext = sel_abs(t18 * R[2][2]) + (sel_abs(R[2][0] * t14) + sel_abs(R[2][1] * t16));
    const float nearest = -zc - ext;
    if (nearest < o.skip_depth) return false;                                    // b.mi: visible
    // the view x and y of the centre (rows 0, 1)
    const float X = R[0][3] + std::fma(R[0][2], t13, std::fma(R[0][0], t10, t11 * R[0][1]));
    const float Y = R[1][3] + std::fma(R[1][2], t13, std::fma(R[1][0], t10, t11 * R[1][1]));
    OccluderRect rect;
    if (o.corner_points == 1) {
        // the 8 corners: index bit 2 = x, bit 1 = y, bit 0 = z (0: −, 1: +)
        const float centre[3] = {X, Y, zc};
        float pts[8][3];
        for (int k = 0; k < 8; k++) {
            const bool px = (k & 4) != 0, py = (k & 2) != 0, pz = (k & 1) != 0;
            for (int r = 0; r < 3; r++) {
                const float yy = t16 * R[r][1];
                const float inner = py ? yy : -yy;                         // fneg of the product
                const float a = std::fma(px ? R[r][0] : -R[r][0], t14, inner);   // fmadd / fmsub
                const float c = std::fma(pz ? R[r][2] : -R[r][2], t18, a);
                pts[k][r] = c + centre[r];
            }
        }
        cull_occluder_rect_points(o, rect, pts, 8);
    } else {
        // the perspective rectangle of the box's row extents
        const float hx = (sel_abs(t14 * R[0][0]) + sel_abs(t16 * R[0][1])) + sel_abs(t18 * R[0][2]);
        const float hy = (sel_abs(t14 * R[1][0]) + sel_abs(t16 * R[1][1])) + sel_abs(t18 * R[1][2]);
        const float floor = o.depth_floor > nearest ? o.depth_floor : nearest;           // fcsel gt
        const float far = ext - zc;
        const float xm = X - hx, ym = Y - hy, xp = X + hx, yp = Y + hy;
        const float e0 = frecpe_f32(far), e1 = frecpe_f32(floor);
        const float xmin = fmin_a64(e0 * xm, e1 * xm);
        const float ymin = fmin_a64(e0 * ym, e1 * ym);
        const float xmax = fmax_a64(e0 * xp, e1 * xp);
        const float ymax = fmax_a64(e0 * yp, e1 * yp);
        const int32_t Xmin = fcvtzs_w(std::fma(xmin, o.projection_scale[0], o.projection_offset[0]));
        const int32_t Ymin = fcvtzs_w(std::fma(ymin, o.projection_scale[1], o.projection_offset[1]));
        const int32_t Xmax = fcvtzs_w(std::fma(xmax, o.projection_scale[0], o.projection_offset[0]));
        const int32_t Ymax = fcvtzs_w(std::fma(ymax, o.projection_scale[1], o.projection_offset[1]));
        const int32_t H = o.grid_ny_minus_1, W = o.grid_nx_minus_1;
        rect.x0 = max0_w(Xmin);
        rect.y0 = max0_w(sub_w(H, Ymax));
        rect.x1 = Xmax < W ? Xmax : W;
        const int32_t y1 = sub_w(H, Ymin);
        rect.y1 = y1 < H ? y1 : H;
    }
    return occluder_box_cells(o, rect, nearest) == 1;                      // cmp w8, #1
}

/// The occluder path: the LOD's submeshes tested one by one, the visible ones drawn as runs. A submesh is visible when
/// its world box is inside the view's cull volume and either has fewer indices than the view's threshold (signed) or is
/// not occluded. A run starts at a visible submesh and extends while the next ones are visible; [i, j) is drawn
/// (1 instance, base instance 1, draw_mesh_submesh_range_tris' sequence inline) and the walk resumes after j (j failed
/// or j = n). The boxes of the LOD start after the lower LODs' (32 bytes each); the prefetches 0x800889fc / 0x80089484
/// have no effect on the result.
HR_PORT_SEPARATE int32_t draw_unoccluded_runs(const DrawContext& ctx, const CullVolume& volume, const ShapeEntry& entry, uint32_t lod) {
    // 0x80087e08..0x80087e44: the mesh and its boxes
    const LodMesh* meshes = entry.fshp->lod_meshes;
    const LodMesh& mesh = meshes[lod];                                        // x25 (0x80087e0c)
    const BoxOccluder& occluder = *ctx.occluder;
    const CullBox* boxes = entry.world_boxes;
    for (uint32_t l = 0; l < lod; l++) boxes += meshes[l].submesh_count;                // 0x80087e28 (lsl #5)
    const int32_t n = mesh.submesh_count;
    if (n == 0) return 0;                                                     // 0x80087e44 -> 0x800885e8
    const int32_t threshold = ctx.occluder_index_threshold;                   // [sp+0x15c] -> [sp+0x3c]
    const uint64_t cmd = ctx.job->command_buffer;
    int32_t triangles = 0;
    int32_t i = 0;
    do {
        // 0x80087e6c..0x800881ac: the run's first submesh
        int32_t e = i + 1;
        bool draw = false;
        if (cull_frustum_aabb(volume, boxes[(int64_t)i])) {                       // 0x80087e88
            if (mesh.submeshes[(int64_t)i].index_count < threshold) draw = true;                 // 0x80087eac b.lt
            else draw = !submesh_box_occluded(occluder, boxes[(int64_t)i]);       // 0x800881ac w8 == 1: skip
        }
        if (draw) {
            // 0x800881b0, 0x80088a38..0x80088b48: the extension while e < n
            while (e < n) {
                const int64_t j = e;
                if (!cull_frustum_aabb(volume, boxes[j])) break;                  // 0x80088a64 -> 0x800890d4
                if (!(threshold > mesh.submeshes[j].index_count)) {                             // 0x80088a7c b.gt: no test
                    if (submesh_box_occluded(occluder, boxes[j])) break;          // 0x800890cc
                }
                e = e + 1;                                                        // 0x80088b3c (0x800893b0: e = n)
            }
            // 0x800881bc..0x80088244: draw [i, e)
            triangles = draw::draw_mesh_submesh_range_tris(mesh, cmd, i, e - i, 1, 1) + triangles;
            e = e + 1;                                                            // 0x8008822c
        }
        i = e;                                                                    // 0x80088248
    } while (i < n);                                                              // 0x80088254
    return triangles;
}

/// The run loop: the LOD's visible submesh runs as cull_submesh_next_visible returns them against the view's cull
/// volume, one draw each (1 instance, base instance 1, draw_mesh_submesh_range_tris' sequence inline). The cursor
/// starts {0, −1, 0, 0, 0} (0x80088374..0x80088388). The engine re-reads the shape entry on each call
/// (0x80088434..0x80088444); the port takes it once, the fields are not written between (I).
HR_PORT_SEPARATE int32_t draw_visible_runs(const DrawContext& ctx, const CullVolume& volume, const ShapeEntry& entry, uint32_t lod) {
    const LodMesh& mesh = entry.fshp->lod_meshes[lod];                                // x25 (0x80087e0c)
    const uint64_t cmd = ctx.job->command_buffer;
    SubmeshCursor c;                                                      // 0x80088374..0x80088388
    c.next = 0, c.unk_04 = -1, c.start = 0, c.count = 0, c.unk_10 = 0;
    int32_t triangles = 0;
    while (cull_submesh_next_visible(entry, c, volume, (int32_t)lod)) {       // 0x8008838c / 0x80088448
        triangles = draw::draw_mesh_submesh_range_tris(mesh, cmd, c.start, c.count, 1, 1) + triangles;   // 0x80088408, 0x80088438
    }
    return triangles;
}

// ==== draw_elements_instanced 0x8008f840 ==============================================================================

/// The indexed instanced draw every draw path ends in (40 instructions; the body is draw_elements_instanced_inline in
/// render/job_record.h).
HR_PORT_SEPARATE void draw_elements_instanced(uint64_t cmd, uint32_t prim, uint32_t fmt, const uint64_t address[2], int32_t count,
                             int32_t base_vertex, int32_t instances, int32_t base_instance) {
    draw_elements_instanced_inline(cmd, prim, fmt, address, count, base_vertex, instances, base_instance);
}

// ==== draw_material_bind 0x8008fc00 ===================================================================================

/// draw_material_bind's program choice: the slot is the pass key's override, else the item's slot for the pass byte;
/// the slot's entry index (sign-extended) picks the item's program entry. No entry (kNoEntry) takes the entry
/// [g_84cb5d10], which is zeroed (its static initializer 0x80e4d170, no other writer), so the same no-draw exit (I);
/// an entry without a program is no draw. Nothing else feeds the choice: the record, the instance and the pass word
/// are not read for it; the bind (0x8008fd50) takes ProgramEntry::program_object.
const ProgramEntry* draw_material_bind_entry(const DrawContext& ctx, const ShapeItem& item) {
    uint32_t slot = ctx.slot_override;                                        // 0x8008fc00
    if (slot == DrawContext::kNoSlot) slot = item.pass_slot[ctx.pass_byte];   // 0x8008fc10..0x8008fc18
    const int64_t e = item.slot_entry[(int64_t)(int8_t)(uint8_t)slot];        // 0x8008fc1c sxtb; ldrsb
    if (e == ShapeItem::kNoEntry) return nullptr;                             // 0x8008fc28 -> 0x80090478 (I)
    const ProgramEntry* entry = reinterpret_cast<const ProgramEntry*>(item.entries + (int64_t)item.entry_stride * e);   // smaddl
    if (entry->program == 0) return nullptr;                                  // 0x8008fc60 -> 0x80093cbc
    return entry;
}

}  // namespace hr::port::render
