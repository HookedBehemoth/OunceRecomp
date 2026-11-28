// render_job_record per render job on its port: job_record_port.h.
#include "job_record_port.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <deque>
#include <memory>
#include <set>
#include <string>
#include <tuple>

#include "cull_shapes_port.h"
#include "queue_jobs_port.h"
#include "scene_inputs.h"
#include "view_occluder.h"
#include "port/cull/bookkeeping.h"
#include "port/render/job_context.h"
#include "port/render/job_record.h"
#include "port/foliage/gather_draw.h"
#include "port/render/draw_shape.h"
#include "port/render/record_loop_gated.h"
#include "port/render/record_loop_helper.h"
#include "port/render/record_loop_plain.h"
#include "port/render/occlusion_gated_draw_types.h"
#include "port/shadow/cascade_pass_key.h"

namespace hr {
namespace pr = port::render;
namespace pf = port::foliage;
namespace pc = port::cull;

namespace {

/// A job left out: not handed over, or reaching a hook the adapter does not provide (counted by reason)
struct JobLeft {
    std::string what;
};

/// A LOD mesh's stand-in index buffer: the draws name the LOD mesh by it
struct LodTag {
    uint32_t lod = 0;
    uint32_t shift = 0;   // log2 of the index size (ShapeLodMesh::index_format & 63)
};
/// An fshp of region E2's with stand-in index buffers
struct StandIn {
    pr::ShapeFshp f;
    std::vector<pr::ShapeLodMesh> meshes;
};
/// A model as the record loop reads it in one view slot
/// draw_occlusion_gated_b 0x800955a0: the instance sets' item drawer [[SI]+0x58] (shape_item_create_b's class)
constexpr uint64_t kInstancedDrawer = 0x800955a0;
/// draw_shape 0x8008f8e0: the item drawer of delegate-drawn shapes
constexpr uint64_t kDrawShape = 0x8008f8e0;
/// the foliage gather class's slots +0x20 / +0x58 (foliage/gather_draw.h)
constexpr uint64_t kFoliageGatherGate = 0x82c03980, kMeshDrawerGather = 0x82c039c0;
/// The item's delegate's member object's vtable slot +0x58 ([SI+0x88]: D; this = [D+0x10] + ([D+0x20] >> 1); [[this]+0x58]
/// as draw_shape resolves it), 0: not read
uint64_t delegate_slot58(pr::GuestMemory& m, uint64_t si) {
    auto q = [&](uint64_t a, uint64_t& v) {
        const uint8_t* p = m.at(a, 8);
        if (p) std::memcpy(&v, p, 8);
        return p != nullptr;
    };
    uint64_t D, obj, adj, vt, f;
    if (!q(si + 0x88, D) || !q(D + 0x10, obj) || !obj || !q(D + 0x20, adj) || !q(obj + (uint64_t)((int64_t)adj >> 1), vt) || !q(vt + 0x58, f)) return 0;
    return f;
}
/// draw_shape's calls at the last run: (pass byte, delegate kind (-1: a gate refused), the function) -> items
std::map<std::tuple<int, int, uint64_t>, size_t> g_ds_tally;
/// mesh_drawer_gather_a's mesh-task draws at the last run, by pass byte
std::map<int, size_t> g_gather_tally;
/// draw_shape's guest memory: its records' segments (record tag 87), then the hand-over's ranges (the item, its resource)
struct DrawShapeMemory final : pr::GuestMemory {
    std::multimap<uint64_t, std::vector<uint8_t>> segs;
    size_t largest = 0;
    const GuestObjects* go = nullptr;
    uint8_t* at(uint64_t a, size_t n) override {
        for (auto it = segs.upper_bound(a); it != segs.begin();) {
            --it;
            if (a - it->first > largest) break;
            if (a + n <= it->first + it->second.size()) return it->second.data() + (a - it->first);
        }
        return const_cast<uint8_t*>(go->find(a, n));   // (read only: draw_shape writes no guest memory)
    }
};
/// The job mask render_job_record's table sends to draw_occlusion_gated (g_84c29878[0xa0])
constexpr uint32_t kGatedMask = pr::JobMask::kSel80 | pr::JobMask::kSel20;
struct ModelHost {
    pr::DrawModel dm;
    std::vector<pr::ShapeCullEntry> entries;
    std::vector<pr::ViewBlockList> blocks;
    std::vector<pr::ViewBlockList*> block_ptrs;
    std::vector<uint32_t> bases;   // per view slot: [[m+0x40] + 0x100 v + 0x78] (tag 4)
    std::deque<std::vector<pc::CullBox>> boxes;   // (the entries' world boxes E2 did not read)
    std::vector<uint8_t> dirty;
};
/// A shape item as the record loop reads it in one view slot (from its guest SI and region E2's host item)
struct ItemHost {
    pr::ShapeItem si;
    pr::ShapeResource res;
    std::vector<pr::LodDrawList> lists;
    std::vector<pr::ViewSubmeshList> views;
    std::deque<std::vector<pr::SubmeshRun>> guest_runs;   // (the engine's runs of the lists E2 did not write)
    std::vector<uint8_t> entries;
    uint32_t inst = 0;
    uint16_t shape = 0;
    uint64_t guest_item = 0, guest_model = 0;
};
/// A view element E as the jobs read it (record tag 71, as at its pass setup's entry)
struct PassHost {
    std::vector<uint8_t> raw;   // E's 0x5d0 bytes (the polygon offsets +0x4c8 the plain clone's class bind reads)
    pr::JobPass P{};
    std::vector<pr::JobPassView> views;
    std::vector<pr::JobPassTableEntry> table;
    std::deque<std::vector<uint64_t>> table_items;
    pr::RenderPass rp;
    std::vector<pr::PassView> pviews;
    std::deque<pc::CullVolume> volumes;
};

struct Frame {
    std::map<uint64_t, uint64_t> mask_function;   // the key K -> [[K+0x50]+0x10] (record tag 75)
    std::map<uint64_t, uint64_t> item_drawer;     // [SI] -> [[SI]+0x58] (record tag 53)
    std::map<uint64_t, uint64_t> blocks_function; // m -> [[m]+0x1e8] (record tag 49)
    bool have_defaults = false;
    pr::RecordLoopDefaults defaults;              // [g_84ca30f8] (tag 58), [g_84cb5dc0] (tag 54)
    ViewOccluder occ;
    bool occ_ok = false;
    uint64_t occ_guest = 0;
    std::map<const pr::ShapeFshp*, std::unique_ptr<StandIn>> stand_ins;
    std::deque<LodTag> tags;
    std::set<const void*> tag_set;
    std::map<std::pair<uint64_t, uint32_t>, std::unique_ptr<ModelHost>> models;
    std::map<std::pair<const pr::ShapeListItem*, uint32_t>, std::unique_ptr<ItemHost>> items;
    std::map<const pr::ShapeItem*, ItemHost*> host_of;
    std::map<uint64_t, std::unique_ptr<PassHost>> passes;
    std::map<uint64_t, std::array<uint64_t, 8>> observers;   // E -> its observer and the defaults (record tag 76)
    std::unique_ptr<DrawShapeMemory> ds_mem;                // draw_shape's inputs (record tag 87; null: none)
    bool have_helper_defaults = false;
    pr::HelperLoopDefaults helper_defaults;       // [g_84ca3468], [g_84cb5d50] (record tag 77)
};
std::unique_ptr<Frame> g_frame;
std::map<int, JobLayer> g_layers;
std::map<std::tuple<uint64_t, uint64_t, int32_t>, JobLayer> g_probe_jobs;   // (guest queue, guest key, range start)

/// The running job: the layer it records into (null: a job of no hr layer, run and not recorded), the item drawn
struct Current {
    bool on = false;
    JobLayer* layer = nullptr;
    const std::map<const pr::ShapeItem*, int>* lods = nullptr;   // the job's records' LOD per item (-1: two LODs)
    JobDraw* draw = nullptr;
    const ItemHost* item = nullptr;
    const LodTag* tag = nullptr;
    // (the plain clone's (job mask 0) other inputs)
    pr::StateBindContext* sb = nullptr;
    const pr::PassBindState* pb = nullptr;
    const pr::ObserverDefaults* od = nullptr;
    bool probe = false;               // (a probe set job)
    const uint8_t* view = nullptr;    // (the job's pass view, 0x480 bytes)
    uint8_t cascade = 0;              // (ctx+0x64: the job context's cascade, JobContext::cascade's low byte)
} g_cur;

/// The plain clone's state bind fields of the context the job's context setup wrote (render/job_context.h JobContext,
/// the same offsets from ctx = sp+0x108)
pr::StateBindContext state_bind_context(const pr::JobContext& jc) {
    pr::StateBindContext s;
    s.unk_3a = jc.unk_3a, s.polygon_offset_mode = jc.polygon_offset_mode, s.group_bits = jc.group_bits, s.unk_60 = jc.unk_60;
    s.cascade = (int8_t)jc.cascade, s.channel_mask = jc.channel_mask;
    s.unk_78[0] = jc.unk_78[0], s.unk_78[1] = jc.unk_78[1], s.unk_88[0] = jc.unk_78[2], s.unk_88[1] = jc.unk_78[3];
    s.unk_98 = jc.unk_98, s.pass_kind = (int32_t)jc.pass_kind;
    std::memcpy(s.blend_color_source, jc.blend_color_source, 16);
    s.unk_b2 = jc.unk_b2, s.render_disabled = jc.render_disabled, s.unk_c8 = jc.unk_c8, s.unk_d0 = jc.unk_d0[0], s.unk_d8 = jc.unk_d0[1];
    s.depth_test = jc.depth_test, s.depth_write = jc.depth_write, s.unk_f2 = jc.unk_f2, s.stencil_test = jc.stencil_test;
    s.blend_targets = jc.blend_targets;
    std::memcpy(s.blend_color, jc.blend_color, 16);
    s.bound_channel_mask = (uint32_t)jc.bound_channel_mask, s.stencil_ref = jc.stencil_ref;
    s.stencil_value_mask = (uint32_t)jc.stencil_value_mask;
    static_assert(sizeof(pr::BlendTarget) == 6);
    std::memcpy(s.blend, jc.blend, sizeof s.blend);
    std::memcpy(&s.offset_factor, &jc.offset_factor, 4), std::memcpy(&s.offset_units, &jc.offset_units, 4);
    std::memcpy(&s.offset_clamp, &jc.offset_clamp, 4);
    s.depth_func = (pr::DepthFunc)jc.depth_func, s.cull_face = (pr::CullFace)jc.cull_face, s.unk_156 = jc.unk_156;
    s.stencil_fail = jc.stencil[0], s.stencil_depth_fail = jc.stencil[1], s.stencil_depth_pass = jc.stencil[2], s.stencil_func = jc.stencil[3];
    s.polygon_mode = (pr::PolygonMode)jc.polygon_mode, s.polygon_mode_last = (pr::PolygonMode)jc.polygon_mode_last;
    s.polygon_offset_enables = jc.polygon_offset_enables, s.depth_clamp = jc.depth_clamp;
    return s;
}

template <typename T> T rd(const uint8_t* b, size_t off) {
    T v;
    std::memcpy(&v, b + off, sizeof v);
    return v;
}

const StandIn& stand_in(const pr::ShapeFshp* f) {
    auto& s = g_frame->stand_ins[f];
    if (s) return *s;
    s = std::make_unique<StandIn>();
    s->meshes.assign(f->lod_meshes, f->lod_meshes + f->lod_count);
    for (uint32_t l = 0; l < f->lod_count; l++) {
        LodTag& t = g_frame->tags.emplace_back();
        t.lod = l, t.shift = s->meshes[l].index_format & 63;
        g_frame->tag_set.insert(&t);
        s->meshes[l].index_buffer = &t;
    }
    s->f.lod_meshes = s->meshes.data(), s->f.lod_count = f->lod_count;
    return *s;
}

/// The model m in view slot vs: its view's block list [[m+0x40] + 0x100 vs + 0x68] (tag 74), its block count, the
/// shape entries (region E2's, the fshps with stand-in index buffers)
ModelHost& model_host(const GuestObjects& go, const PortItemObjects& po, uint32_t vs) {
    auto& h = g_frame->models[{po.guest_model, vs}];
    if (h) return *h;
    auto m = std::make_unique<ModelHost>();
    const uint64_t M = po.guest_model;
    std::array<uint8_t, 0x100> mb{};
    if (!go.read(M, mb.data(), mb.size())) throw JobLeft{"not handed over: the model (tag 2)"};
    const auto bf = g_frame->blocks_function.find(M);
    if (bf == g_frame->blocks_function.end()) throw JobLeft{"not handed over: the model's vtable +0x1e8 (record tag 49)"};
    m->dm.blocks_per_view_function = bf->second;
    m->dm.unk_48 = rd<uint64_t>(mb.data(), 0x48), m->dm.blocks_per_view = rd<uint16_t>(mb.data(), 0xf4);
    m->block_ptrs.assign(vs + 1u, nullptr);
    m->bases.assign(vs + 1u, 0);
    m->dm.unk_c8 = rd<uint32_t>(mb.data(), 0xc8);
    if (const uint64_t MV = rd<uint64_t>(mb.data(), 0x40)) {
        uint64_t X = 0;
        if (!go.read(MV + 0x100ull * vs + 0x68, &X, 8) || !go.read(MV + 0x100ull * vs + 0x78, &m->bases[vs], 4))
            throw JobLeft{"not handed over: the model's LOD blocks [m+0x40] 0x100 per view (tag 4)"};
        if (X) {
            std::array<uint8_t, 0x58> xb{};
            if (!go.read(X, xb.data(), xb.size())) throw JobLeft{"not handed over: a view's block list (tag 74)"};
            pr::ViewBlockList& b = m->blocks.emplace_back();
            b.unk_0c = rd<uint16_t>(xb.data(), 0x0c), b.unk_0f = xb[0x0f], b.dirty_count = rd<uint32_t>(xb.data(), 0x18);
            b.buffer = rd<uint64_t>(xb.data(), 0x50);
            m->dirty.assign(std::max<uint32_t>(b.dirty_count, 1u), 0);   // (the dirty marks: hr's scratch)
            b.dirty = m->dirty.data();
            m->block_ptrs[vs] = &b;
        }
    }
    m->dm.view_block_lists = m->block_ptrs.data();
    m->dm.view_block_bases = m->bases.data();
    m->entries.assign(po.entries, po.entries + po.entry_count);
    for (size_t k = 0; k < m->entries.size(); k++) {
        pr::ShapeCullEntry& e = m->entries[k];
        // (an entry region E2 read no world boxes for (no run list of its this present): the engine's [E+0x40], as at the
        // cull's entry (tag 56), for the job's run loop and occluder path; with every LOD mesh's submeshes)
        if (e.fshp && !e.world_boxes) {
            size_t nb = 0;
            for (uint32_t l = 0; l < e.fshp->lod_count; l++) {
                if (!e.fshp->lod_meshes[l].submeshes) throw JobLeft{"not handed over: an fshp's LOD mesh submeshes (tag 56)"};
                nb += e.fshp->lod_meshes[l].submesh_count;
            }
            uint64_t WB = 0;
            uint64_t EN = 0;
            go.read(M + 0x100, &EN, 8);   // ([m+0x100], the shape entries; past mb's 0x100 bytes)
            std::vector<pc::CullBox>& bx = m->boxes.emplace_back(nb);
            if (!EN || !go.read(EN + 0x70ull * k + 0x40, &WB, 8)) throw JobLeft{"not handed over: a shape entry [m+0x100] + 0x70 e (tag 13)"};
            // ([E+0x40] null: kept null, as the engine has it. Its run loop and occluder path read the boxes unchecked
            // (cull_submesh_next_visible 0x800a81f8, render_job_record 0x80087e28): the engine reaches neither for such an
            // entry, and the port on the same inputs takes the same paths)
            if (WB) {
                if (nb && !go.read(WB, bx.data(), 0x20ull * nb)) throw JobLeft{"not handed over: a shape entry's world boxes [E+0x40] (tag 56)"};
                e.world_boxes = bx.data();
            }
        }
        if (e.fshp) e.fshp = &stand_in(e.fshp).f;
    }
    m->dm.shape_entries = m->entries.data();
    h = std::move(m);
    return *h;
}

/// A queue record's item (region E2's host item) as the record loop reads it in view slot vs
const pr::ShapeItem* item_host(const GuestObjects& go, const pr::ShapeListItem* li, uint32_t vs) {
    auto& h = g_frame->items[{li, vs}];
    if (h) return &h->si;
    PortItemObjects po;
    if (!li || !cull_port_item(li, po)) throw JobLeft{"not adapted: a record's item not region E2's on the port"};
    auto ih = std::make_unique<ItemHost>();
    std::array<uint8_t, 0x90> b{};
    if (!go.read(po.guest_item, b.data(), b.size())) throw JobLeft{"not handed over: a shape item (tag 12)"};
    const auto dr = g_frame->item_drawer.find(rd<uint64_t>(b.data(), 0));
    if (dr == g_frame->item_drawer.end()) throw JobLeft{"not handed over: a shape item's drawer [[SI]+0x58] (record tag 53)"};
    pr::ShapeItem& si = ih->si;
    si.drawer = dr->second;
    si.model = &model_host(go, po, vs).dm;
    si.shape_index = rd<uint16_t>(b.data(), 0x18), si.lod_limit_bits = rd<uint16_t>(b.data(), 0x1e);
    std::memcpy(si.pass_slot, &b[0x2c], sizeof si.pass_slot), std::memcpy(si.slot_entry, &b[0x3b], sizeof si.slot_entry);
    si.path_flags = rd<uint32_t>(b.data(), 0x54), si.instance_count = rd<uint16_t>(b.data(), 0x5c), si.entry_stride = b[0x5f];
    // (the program entries draw_material_bind_entry picks from: 1 + the largest slot entry, tag 73)
    int n_e = 0;
    for (int8_t e : si.slot_entry) n_e = std::max(n_e, e + 1);
    if (n_e > 0 && si.entry_stride) {
        const size_t n = (size_t)si.entry_stride * (size_t)n_e;
        const uint8_t* eb = go.find(rd<uint64_t>(b.data(), 0x60), n, GuestTag::kItemEntries);
        if (!eb) throw JobLeft{"not handed over: a shape item's program entries [SI+0x60] (tag 73)"};
        ih->entries.assign(eb, eb + n);
        si.entries = ih->entries.data();
    }
    // (its resource [SI+0x68] (tag 21) and every LOD's precompiled list (tag 23))
    const uint64_t SL = rd<uint64_t>(b.data(), 0x68);
    std::array<uint8_t, 0x6a8> sb{};
    if (!SL || !go.read(SL, sb.data(), sb.size())) throw JobLeft{"not handed over: a shape item's resource [SI+0x68] (tag 21)"};
    pr::ShapeResource& r = ih->res;
    const uint32_t nl = std::max<uint32_t>(sb[0x69c], 1u);
    const uint64_t LL = rd<uint64_t>(sb.data(), 0x638);
    ih->lists.resize(nl);
    for (uint32_t l = 0; l < nl; l++) {
        const uint8_t* lb = go.find(LL + 0x270ull * l, 0x270, GuestTag::kLodList);
        if (!lb) throw JobLeft{"not handed over: a shape's LOD lists [[SI+0x68]+0x638] 0x270 per LOD (tag 23)"};
        ih->lists[l].command_list = rd<uint64_t>(lb, 0x50), ih->lists[l].flags = lb[0x58], ih->lists[l].triangle_count = rd<int32_t>(lb, 0x268);
    }
    r.lod_draw_lists = ih->lists.data();
    r.geometry_mode = sb[0x69e], r.mesh_kind = (pr::MeshKind)sb[0x69f], r.mesh_task_count = rd<uint32_t>(sb.data(), 0x6a4);
    if (li->slots && li->slots->fshp) r.fshp = &stand_in(li->slots->fshp).f;
    else if (r.mesh_kind == pr::MeshKind::kIndexed) throw JobLeft{"not handed over: a shape item's fshp [[SI+0x68]+8] (region E2's)"};
    si.shape = &r;
    si.binding_query_arg = reinterpret_cast<const void*>(rd<uint64_t>(b.data(), 0x70));
    si.occlusion_query = reinterpret_cast<const void*>(rd<uint64_t>(b.data(), 0x80));
    // (its per-view run lists [SI+0x78] + 0x18 w: the ones region E2 wrote on the port; the second list +8 the guest's)
    if (const uint64_t RU = rd<uint64_t>(b.data(), 0x78); RU && !li->submesh_runs) {
        // (lists region E2 did not write this present (the model had no view record): the engine's as at the cull's entry,
        // which stay until the job reads them: the LOD +0x10 (0xff culled), the runs [L+0] up to the end entry (tag 22))
        ih->views.resize(vs + 1u);
        for (uint32_t w = 0; w <= vs; w++) {
            pr::ViewSubmeshList& v = ih->views[w];
            uint8_t lod = 0;
            uint64_t RA = 0, second = 0;
            if (!go.read(RU + 0x18ull * w + 0x10, &lod, 1, GuestTag::kItemRuns) || !go.read(RU + 0x18ull * w, &RA, 8, GuestTag::kItemRuns) ||
                !go.read(RU + 0x18ull * w + 8, &second, 8, GuestTag::kItemRuns))
                throw JobLeft{"not handed over: a shape item's run list [SI+0x78] (tag 22)"};
            if (second) throw JobLeft{"not adapted: a shape item's second run list [L+8]"};
            v.lod = (int8_t)lod;
            if (lod == pr::ItemSubmeshRuns::kCulledLod || !RA) continue;
            std::vector<pr::SubmeshRun>& rs = ih->guest_runs.emplace_back();
            for (uint32_t k = 0; k <= 4096; k++) {
                pr::SubmeshRun r;
                if (!go.read(RA + 6ull * k, &r, 6, GuestTag::kItemRuns)) throw JobLeft{"not handed over: a shape item's runs [L+0] (tag 22)"};
                rs.push_back(r);
                if (r.count == 0) break;
            }
            v.runs = rs.data();
        }
        si.view_lists = ih->views.data();
    } else if (RU) {
        ih->views.resize(po.view_count);
        for (uint32_t w = 0; w < po.view_count; w++) {
            const pr::ItemSubmeshRuns& x = li->submesh_runs[w];
            pr::ViewSubmeshList& v = ih->views[w];
            uint64_t second = 0;
            if (!go.read(RU + 0x18ull * w + 8, &second, 8)) throw JobLeft{"not handed over: a shape item's run lists [SI+0x78] (tag 22)"};
            v.lod = (int8_t)x.lod;
            v.runs = x.runs;
            if (second) throw JobLeft{"not adapted: a shape item's second run list [L+8]"};
            // (a list the engine would draw that E2 did not write this present: its guest runs are not handed over)
            if (!x.runs && x.lod != pr::ItemSubmeshRuns::kCulledLod && (si.path_flags & pr::PathFlag::kViewList))
                throw JobLeft{"not handed over: a view run list region E2 did not rebuild (the guest's [L+0])"};
        }
        if ((si.path_flags & pr::PathFlag::kViewList) && vs >= po.view_count) throw JobLeft{"not handed over: an item's run list of the job's view slot"};
        si.view_lists = ih->views.data();
    }
    ih->inst = po.inst, ih->shape = li->entry_index, ih->guest_item = po.guest_item, ih->guest_model = po.guest_model;
    g_frame->host_of[&ih->si] = ih.get();
    h = std::move(ih);
    return &h->si;
}

/// The view element E: its 0x5d0 bytes, views and table (record tag 71); the record loop's pass (RenderPass) and views
PassHost& pass_host(const GuestObjects& go, uint64_t E) {
    auto& h = g_frame->passes[E];
    if (h) return *h;
    auto p = std::make_unique<PassHost>();
    const uint8_t* eb = go.find(E, sizeof(pr::JobPass), GuestTag::kViewPassesObj);
    if (!eb) throw JobLeft{"not handed over: the view element E 0x5d0 (tag 71)"};
    std::memcpy(&p->P, eb, sizeof(pr::JobPass));
    {
        const uint8_t* all = go.find(E, 0x5d0, GuestTag::kViewPassesObj);
        if (!all) throw JobLeft{"not handed over: the view element E 0x5d0 (tag 71)"};
        p->raw.assign(all, all + 0x5d0);
    }
    const uint32_t nv = p->P.view_count;
    const uint8_t* vb = nv ? go.find(rd<uint64_t>(eb, 0x18), 0x480ull * nv, GuestTag::kViewPassesObj) : nullptr;
    if (nv && !vb) throw JobLeft{"not handed over: E's views [E+0x18] 0x480 each (tag 71)"};
    p->views.resize(std::max<uint32_t>(nv, 1u));
    if (nv) std::memcpy(p->views.data(), vb, 0x480ull * nv);
    p->P.views = p->views.data();
    const uint32_t nt = p->P.table_count;
    p->P.table = nullptr;
    if (nt) {
        const uint8_t* tb = go.find(rd<uint64_t>(eb, 0x450), 0x18ull * nt, GuestTag::kViewPassesObj);
        if (!tb) throw JobLeft{"not handed over: E's table [E+0x450] (tag 71)"};
        p->table.resize(nt);
        std::memcpy(p->table.data(), tb, 0x18ull * nt);
        for (uint32_t i = 0; i < nt; i++) {
            pr::JobPassTableEntry& e = p->table[i];
            std::vector<uint64_t>& items = p->table_items.emplace_back(std::max<uint32_t>(e.count, 1u), 0);
            const uint64_t IA = rd<uint64_t>(tb + 0x18ull * i, 8);
            if (e.count && !go.read(IA, items.data(), 8ull * e.count, GuestTag::kViewPassesObj)) throw JobLeft{"not handed over: E's table items (tag 71)"};
            e.items = items.data();
        }
        p->P.table = p->table.data();
    }
    pr::RenderPass& rp = p->rp;
    rp.view_slot = p->P.view_slot, rp.unk_09 = p->P.mode_select, rp.queue_flags = p->P.queue_flags, rp.main_view_index = (int8_t)p->P.unk_0b;
    rp.flags = p->P.flags, rp.first_view = (int8_t)eb[0x0e], rp.view_count = nv;
    rp.state_a = rd<float>(eb, 0x560), rp.state_b = rd<float>(eb, 0x564);
    p->pviews.resize(std::max<uint32_t>(nv, 1u));
    for (uint32_t i = 0; i < nv; i++) {
        const uint8_t* v = vb + 0x480ull * i;
        pr::PassView& pv = p->pviews[i];
        const uint64_t O = rd<uint64_t>(v, 0x2d0);
        pv.occluder = O && g_frame->occ_ok && O == g_frame->occ_guest ? &g_frame->occ.o : nullptr;
        pv.occluder_index_threshold = rd<int32_t>(v, 0x2e8), pv.flags = v[0x46a];
        pc::CullVolume& cv = p->volumes.emplace_back();   // (the view's cull volume +0x2f0, 0xe8 bytes)
        std::memcpy(cv.min, v + 0x2f0, 16), std::memcpy(cv.max, v + 0x300, 16);
        for (int k = 0; k < 6; k++) std::memcpy(cv.planes[k].normal, v + 0x310 + 0x20 * k, 16), std::memcpy(&cv.planes[k].d, v + 0x320 + 0x20 * k, 4);
        cv.plane_count = rd<int32_t>(v, 0x3d0), cv.test_box = rd<uint32_t>(v, 0x3d4);
        pv.cull_volume = &cv;
    }
    rp.views = p->pviews.data();
    h = std::move(p);
    return *h;
}

/// The hr layer of a job: view 0's passes (QueueView::index 0) by the pass index's descriptor (render_pass_desc_init
/// 0x80554440's jump table): 5 the ZPrePass (pass_key_zprepass 0x80554a40), 6 "Model(ZPrePass/Blend)" (0x80554cd8);
/// the colour pass's queue 0 passes 0x14 "Model(AfterDepthSilhouette/Opa+AlphaMask)" (0x8055494c), 0x15
/// "Model(Opa+AlphaMask)" (0x805548cc) and queue 1 passes 0x16 "Model(XluDepthFill)" (0x805549e4), 0x17
/// "Model(XluSeal)" (0x80554998), 0x19 "Model(XluWater)" (0x80554718), 0x1a "Model(Xlu)" (0x805546b0); 1..4 the
/// cascades (pass_queue_index: queue 4)
int hr_layer(const QueuePortJob& j) {
    if (j.view < 0 || j.pass_index < 0 || !j.layer || j.layer->views[j.view].index != 0) return INT32_MIN;
    switch (j.pass_index) {
    case 5: case 6: return SceneInputs::kPassCullDepth;
    case 0x14: case 0x15: case 0x16: case 0x17: case 0x19: case 0x1a: return SceneInputs::kPassCullColour;
    case 1: case 2: case 3: case 4: return j.pass_index - 1;
    default: return INT32_MIN;
    }
}

struct Tally {
    size_t jobs = 0, run = 0, records = 0, drawn = 0, self = 0, other_lod = 0;
    std::map<uint32_t, size_t> masks;
    std::map<int, std::map<uint32_t, size_t>> masks_by_pass;
    int pass = -1;
    std::map<std::string, size_t> left;
};

void run_job(const GuestObjects& go, const QueuePortJob& j, JobLayer* layer, Tally& t) {
    // (the hooks are the job's from its context setup on; recording begins with the record loop)
    struct Active {
        Active() { g_cur = {}, g_cur.on = true; }
        ~Active() { g_cur = {}; }
    } active;
    const pr::JobEntry& e = *j.entry;
    if (!j.guest_pass || (j.pass_index < 0 && !j.probe) || !j.guest_key) throw JobLeft{"not adapted: a job of no view element's pass entry"};
    if (!e.queue) throw JobLeft{"not adapted: a job without a queue"};
    PassHost& ph = pass_host(go, j.guest_pass);
    // (the key: the pass entry's as the pass setup on the port left it, engine layout)
    const auto* kb = reinterpret_cast<const uint8_t*>(e.key);
    static_assert(sizeof(pr::JobKey) == 0xb0);
    pr::JobKey K;
    std::memcpy(&K, kb, sizeof K);
    pr::PassKey pk;
    pk.item_mask = K.item_mask, pk.pass_byte = K.pass_byte, pk.view_index = K.view_index, pk.unk_0c = K.unk_0c;
    pk.pass_flags = K.pass_flags, pk.unk_28 = K.unk_28, pk.slot_override = K.slot_override, pk.state_class_mask = K.state_class_mask;
    pk.job_hint_mode = rd<uint32_t>(kb, 0xbc);
    const auto mf = g_frame->mask_function.find(j.guest_key);
    if (mf == g_frame->mask_function.end()) throw JobLeft{"not handed over: the key's mask function [[K+0x50]+0x10] (record tag 75)"};
    pk.mask_function = mf->second;
    // (the context: job_context_setup's, then the draw context's values)
    std::array<pc::ArenaSlot, 3> slots{};
    pr::JobHolder holder;
    pr::JobContext jc{};
    pr::JobContextInputs in;
    in.job = reinterpret_cast<uint64_t>(&holder), in.slots = slots.data(), in.core_tls_slot = 0;
    pr::job_context_setup(jc, ph.P, K, in);
    pr::InstanceDrawContext ctx;
    pr::draw_context_values(ctx, jc);
    ctx.pass = &ph.rp, ctx.job = &holder;
    ctx.instance_mask = jc.unk_0c, ctx.unk_4c = jc.rect_area, ctx.conditional_block = nullptr, ctx.conditional_index = jc.unk_c8;
    if (jc.occluder) {
        if (!g_frame->occ_ok || jc.occluder != g_frame->occ_guest) throw JobLeft{"not handed over: the job's occluder (not view 0's [V+0x818])"};
        ctx.occluder = &g_frame->occ.o;
    }
    std::vector<uint8_t> scratch(std::max<uint32_t>(ctx.scratch_size, 1u));
    ctx.scratch = scratch.data();
    if (ctx.view_index >= ph.pviews.size() || ctx.view_index >= ph.rp.view_count) throw JobLeft{"not adapted: a job's view index past E's views"};
    // (the queue: its records, their items the host shape items of the job's view slot (those the loop reaches))
    const pr::ViewQueue& vq = *e.queue;
    std::vector<pr::QueueRecord> recs((size_t)std::max(vq.record_count, 0));
    std::vector<const pr::QueueRecord*> ptrs(recs.size());
    const int32_t start = e.range.start;
    const int32_t end = e.range.count == pr::QueueRange::kToEnd ? vq.record_count : start + e.range.count;
    std::map<const pr::ShapeItem*, int> lods;
    for (int32_t i = 0; i < vq.record_count; i++) {
        const pr::ShapeListRecord& x = *vq.records[i];
        pr::QueueRecord& q = recs[(size_t)i];
        q.sort_key = x.sort_key, q.pass_mask = x.mask, q.unk_0c = x.sub_index, q.state = x.state;
        if (i >= start && i < end && (x.mask & pk.item_mask)) {
            q.item = item_host(go, x.item, ctx.view_slot);
            const int lod = x.state >> pr::RecordState::kLodShift & pr::RecordState::kLodMask;
            const auto [it, fresh] = lods.emplace(q.item, lod);
            if (!fresh && it->second != lod) it->second = -1;
            t.records++;
        }
        ptrs[(size_t)i] = &q;
    }
    pr::DrawQueue q;
    q.flags = vq.flags, q.records = ptrs.data(), q.record_count = vq.record_count;
    const pr::MaskFunctions mfs{j.mask_functions[0], j.mask_functions[1]};
    const pr::JobMaskResult m = pr::job_mask_compute(ctx, ph.rp, pk, q, mfs);
    t.masks[m.mask]++, t.masks_by_pass[j.pass_index][m.mask]++;
    // (mask 0: the plain clone's state bind context, the pass's polygon offsets and observer)
    pr::StateBindContext sb;
    pr::PassBindState pb;
    pr::ObserverDefaults od;
    if (m.mask == 0) {
        const auto o = g_frame->observers.find(j.guest_pass);
        if (o == g_frame->observers.end()) throw JobLeft{"not handed over: the pass's observer (record tag 76)"};
        const std::array<uint64_t, 8>& w = o->second;
        sb = state_bind_context(jc);
        pb.polygon_offsets = reinterpret_cast<const pr::PolygonOffset*>(ph.raw.data() + 0x4c8);
        pb.observer.notify_function = w[1], pb.observer.enabled_function = w[2];
        pb.observer.target = reinterpret_cast<const void*>(rd<uint64_t>(ph.raw.data(), 0x570));   // (only tested for null)
        pb.observer.member_adjust = rd<int64_t>(ph.raw.data(), 0x580);
        pb.observer.member_function = pb.observer.member_adjust & 1 ? rd<uint64_t>(ph.raw.data(), 0x578) : w[3];
        pb.observer.member_vfunction = w[3];
        od.no_observer = w[4], od.always_enabled = w[5], od.default_notify = w[6], od.no_member = w[7];
        g_cur.sb = &sb, g_cur.pb = &pb, g_cur.od = &od;
    }
    if (m.mask == pr::JobMask::kSel80 && !g_frame->have_helper_defaults)
        throw JobLeft{"not handed over: the 0x80 loop's defaults [g_84ca3468], [g_84cb5d50] (record tag 77)"};
    if (m.mask != pr::JobMask::kInlineLoop && m.mask != 0 && m.mask != pr::JobMask::kSel80 && m.mask != kGatedMask) {
        char w[160];
        std::snprintf(w, sizeof w, "not adapted: job mask %#x's record loop (record_loop_specialised: hr runs the inline clone 0x40 only)", m.mask);
        throw JobLeft{w};
    }
    g_cur.layer = layer, g_cur.lods = &lods;
    g_cur.probe = j.probe, g_cur.view = reinterpret_cast<const uint8_t*>(&ph.views[ctx.view_index]);
    g_cur.cascade = (uint8_t)jc.cascade;
    pr::job_records_dispatch(ctx, pk, q, e.range, m, g_frame->defaults);
}

}  // namespace

void job_record_port_run(const GuestObjects& go, const SceneInputs& scene) {
    g_frame = std::make_unique<Frame>();
    g_layers.clear(), g_probe_jobs.clear();
    Frame& f = *g_frame;
    for (const GuestObjects::Range* r : go.records(GuestTag::kKeyMaskFn))
        if (r->bytes.size() >= 16) f.mask_function[rd<uint64_t>(r->bytes.data(), 0)] = rd<uint64_t>(r->bytes.data(), 8);
    for (const GuestObjects::Range* r : go.records(GuestTag::kItemClass))
        if (r->bytes.size() >= 56) f.item_drawer[rd<uint64_t>(r->bytes.data(), 0)] = rd<uint64_t>(r->bytes.data(), 48);
    for (const GuestObjects::Range* r : go.records(GuestTag::kModelClass))
        if (r->bytes.size() >= 19 * 8) f.blocks_function[rd<uint64_t>(r->bytes.data(), 0)] = rd<uint64_t>(r->bytes.data(), 32);
    bool have_drawer = false, have_blocks = false;
    for (const GuestObjects::Range* r : go.records(GuestTag::kShapeDefaults))
        if (r->bytes.size() >= 56) f.defaults.item_drawer = rd<uint64_t>(r->bytes.data(), 48), have_drawer = true;
    for (const GuestObjects::Range* r : go.records(GuestTag::kBlocksDefaults))
        if (r->bytes.size() >= 32) f.defaults.blocks_per_view_function = rd<uint64_t>(r->bytes.data(), 16), have_blocks = true;
    f.have_defaults = have_drawer && have_blocks;
    for (const GuestObjects::Range* r : go.records(GuestTag::kLoopDefaults))
        if (r->bytes.size() >= 16)
            f.helper_defaults.blocks_per_view_function = rd<uint64_t>(r->bytes.data(), 0),
            f.helper_defaults.item_drawer = rd<uint64_t>(r->bytes.data(), 8), f.have_helper_defaults = true;
    for (const GuestObjects::Range* r : go.records(GuestTag::kPassObserver))
        if (r->bytes.size() >= 64) {
            std::array<uint64_t, 8> w;
            std::memcpy(w.data(), r->bytes.data(), 64);
            f.observers[w[0]] = w;
        }
    {   // (draw_shape's inputs: record tag 87's segments)
        auto dm = std::make_unique<DrawShapeMemory>();
        dm->go = &go;
        for (const GuestObjects::Range* r : go.records(GuestTag::kDrawShape)) {
            const std::vector<uint8_t>& b = r->bytes;
            if (b.size() < 24) continue;
            uint32_t ns;
            std::memcpy(&ns, b.data() + 4, 4);
            size_t o = 24;
            for (uint32_t k = 0; k < ns && o + 16 <= b.size(); k++) {
                uint64_t a;
                uint32_t n;
                std::memcpy(&a, b.data() + o, 8), std::memcpy(&n, b.data() + o + 8, 4);
                if (o + 16 + n > b.size()) break;
                dm->segs.emplace(a, std::vector<uint8_t>(b.begin() + (ptrdiff_t)(o + 16), b.begin() + (ptrdiff_t)(o + 16 + n)));
                dm->largest = std::max<size_t>(dm->largest, n);
                o += 16 + ((size_t(n) + 7) & ~size_t(7));
            }
        }
        if (!dm->segs.empty()) f.ds_mem = std::move(dm);
    }
    f.occ_guest = cull_port_main_occluder();
    f.occ_ok = f.occ_guest && scene.engine_occluder() && f.occ.read(*scene.engine_occluder());
    Tally t;
    g_ds_tally.clear(), g_gather_tally.clear();
    std::map<std::pair<int, int>, std::map<int, size_t>> by_pass;   // (view index, pass entry) -> queue -> jobs
    for (const QueuePortJob& j : queue_port_jobs()) {
        t.jobs++;
        by_pass[{j.view >= 0 && j.layer ? (int)j.layer->views[j.view].index : -1, j.pass_index}][j.queue]++;
        const int hl = hr_layer(j);
        JobLayer* layer = hl != INT32_MIN ? &g_layers[hl] : nullptr;
        if (j.probe) layer = &g_probe_jobs[{j.guest_queue, j.guest_key, j.entry->range.start}];   // (a probe set job: its own draws)
        if (layer) layer->jobs++;
        try {
            if (!f.have_defaults) throw JobLeft{"not handed over: the record loop's defaults [g_84ca30f8] (record tag 58), [g_84cb5dc0] (tag 54)"};
            run_job(go, j, layer, t);
            t.run++;
        } catch (const JobLeft& e) {
            t.left[e.what]++;
            if (layer) layer->failed++;
        }
    }
    std::string w;
    for (auto& [k, L] : g_probe_jobs) {   // (the probe set's jobs, each on its own)
        L.covered = L.jobs && !L.failed;
        size_t n = 0;
        for (const auto& [i, sh] : L.drawn) n += sh.size();
        char b[160];
        std::snprintf(b, sizeof b, "queue %#llx key %#llx start %d: %s, %zu items drawn; ", (unsigned long long)std::get<0>(k),
                      (unsigned long long)std::get<1>(k), std::get<2>(k), L.covered ? "ran" : "left out", n);
        w += b;
    }
    if (!w.empty()) std::fprintf(stderr, "hr: render jobs of the probe set: %s\n", w.c_str());
    w.clear();
    for (auto& [l, L] : g_layers) {
        L.covered = L.jobs && !L.failed;
        size_t n = 0;
        for (const auto& [i, s] : L.drawn) n += s.size();
        for (const auto& [i, s] : L.drawn)
            for (const auto& [k, d] : s) t.self += d.self, t.other_lod += d.other_lod_runs;
        t.drawn += n;
        w += "layer " + std::to_string(l) + ": " + std::to_string(L.jobs) + " jobs, " + std::to_string(L.failed) + " left, " + std::to_string(n) +
             " items drawn" + (L.covered ? " (covered)" : "");
        for (const auto& [fn, c] : L.foliage_draws) {
            char b[64];
            std::snprintf(b, sizeof b, ", foliage drawer %#llx: %u draws", (unsigned long long)fn, c);
            w += b;
        }
        if (!L.foliage_unported.empty()) w += ", " + std::to_string(L.foliage_unported.size()) + " unported foliage checks";
        w += "; ";
    }
    std::string ms;
    for (const auto& [p, mc] : t.masks_by_pass) {
        ms += "pass " + std::to_string(p) + ":";
        for (const auto& [m, c] : mc) {
            char b[48];
            std::snprintf(b, sizeof b, " %zu x %#x", c, m);
            ms += b;
        }
        ms += "; ";
    }
    std::fprintf(stderr, "hr: render jobs (render_job_record) on the port at present %lld: %zu jobs, %zu run, %zu records reached, %zu item draws "
                 "(%zu self-drawn, %zu runs of another LOD); masks: %s\n",
                 go.present, t.jobs, t.run, t.records, t.drawn, t.self, t.other_lod, ms.c_str());
    std::fprintf(stderr, "hr: render jobs by hr layer: %s\n", w.c_str());
    w.clear();
    for (const auto& [vp, qs] : by_pass) {
        w += "view " + std::to_string(vp.first) + " pass " + std::to_string(vp.second) + ":";
        for (const auto& [qi, n] : qs) w += " q" + std::to_string(qi) + " x" + std::to_string(n);
        w += "; ";
    }
    std::fprintf(stderr, "hr: render jobs by view and pass entry: %s\n", w.c_str());
    w.clear();
    for (const auto& [k, c] : t.left) w += std::to_string(c) + " " + k + "; ";
    if (!w.empty()) std::fprintf(stderr, "hr: render jobs left out: %s\n", w.c_str());
    w.clear();
    for (const auto& [k, c] : g_ds_tally) {
        char b[96];
        std::snprintf(b, sizeof b, "pass %d kind %d %#llx x%zu; ", std::get<0>(k), std::get<1>(k), (unsigned long long)std::get<2>(k), c);
        w += b;
    }
    if (!w.empty()) std::fprintf(stderr, "hr: render jobs' draw_shape calls (pass byte, delegate kind, function): %s\n", w.c_str());
    w.clear();
    for (const auto& [p, c] : g_gather_tally) w += " pass " + std::to_string(p) + ": " + std::to_string(c) + ";";
    if (!w.empty()) std::fprintf(stderr, "hr: render jobs' mesh_drawer_gather_a draws (port, recorded; hr's foliage draws its own):%s\n", w.c_str());
}

const JobLayer* job_record_port_probe_job(uint64_t guest_queue, uint64_t guest_key, int32_t range_start) {
    const auto it = g_probe_jobs.find({guest_queue, guest_key, range_start});
    return it == g_probe_jobs.end() ? nullptr : &it->second;
}

const JobLayer* job_record_port_layer(int layer) {
    const auto it = g_layers.find(layer);
    return it == g_layers.end() ? nullptr : &it->second;
}

namespace job_hooks {

bool active() { return g_cur.on; }

[[noreturn]] void unreached(const char* what) { throw JobLeft{std::string("not adapted: ") + what}; }

uint32_t material_bind(const pr::DrawContext& ctx, const pr::ShapeItem& item) {
    if (!g_cur.lods) unreached("draw_material_bind outside the record loop");
    const auto h = g_frame->host_of.find(&item);
    if (h == g_frame->host_of.end()) unreached("draw_material_bind of an item the adapter did not build");
    g_cur.item = h->second, g_cur.draw = nullptr, g_cur.tag = nullptr;
    if (!pr::draw_material_bind_entry(ctx, item)) return 0;
    if (g_cur.layer) {
        JobDraw& d = g_cur.layer->drawn[h->second->inst][h->second->shape];
        const auto l = g_cur.lods->find(&item);
        if (l == g_cur.lods->end() || l->second < 0) unreached("an item of two LODs in one job");
        if (d.lod >= 0 && d.lod != l->second) unreached("an item drawn at two LODs in one layer");
        d.lod = l->second;
        g_cur.draw = &d;
    }
    return 1;
}

void call_list(const uint64_t* list) {
    if (!g_cur.item) unreached("command_call_list outside an item's draw");
    const auto* p = reinterpret_cast<const uint8_t*>(list) - offsetof(pr::LodDrawList, command_list);
    const auto* base = reinterpret_cast<const uint8_t*>(g_cur.item->lists.data());
    if (p < base || p >= base + sizeof(pr::LodDrawList) * g_cur.item->lists.size() || (p - base) % sizeof(pr::LodDrawList))
        unreached("command_call_list of another list than the item's LOD lists");
    if (g_cur.draw) {
        if ((int)((p - base) / sizeof(pr::LodDrawList)) != g_cur.draw->lod) g_cur.draw->other_lod_runs++;
        else g_cur.draw->whole = true;
    }
}

void specialised(uint32_t mask, const pr::QueueRecord* const* records, int32_t count, pr::DrawContext* ctx,
                 uint32_t item_mask, uint32_t draw_flags) {
    if (mask == kGatedMask) {   // draw_occlusion_gated 0x8008d640 (the table's entry 0xa0)
        pr::record_loop_gated(static_cast<pr::InstanceDrawContext&>(*ctx), records, count, item_mask, draw_flags,
                              g_frame->defaults);
        return;
    }
    if (mask == pr::JobMask::kSel80) {
        pr::record_loop_helper(static_cast<pr::InstanceDrawContext&>(*ctx), records, count, item_mask, draw_flags,
                               g_frame->defaults, g_frame->helper_defaults);
        return;
    }
    if (mask != 0 || !g_cur.sb) unreached("record_loop_specialised (a clone other than the inline, plain and 0x80 ones)");
    pr::record_loop_plain(*ctx, *g_cur.sb, *g_cur.pb, *g_cur.od, records, count, item_mask, draw_flags, g_frame->defaults);
}

void self_draw(const pr::ShapeItem& item, pr::DrawContext* ctx, uint32_t lod, uint32_t draw_flags) {
    const auto h = g_frame->host_of.find(&item);
    if (h == g_frame->host_of.end()) unreached("item_draw_self of an item the adapter did not build");
    if (item.drawer == kDrawShape) {
        // (draw_shape 0x8008f8e0 on its port (render/draw_shape.h): the geometry mode, the material bind (the record
        // loop's, recording the item's draw), the delegate's call. On their ports: the foliage gather class's gate
        // foliage_gather_gate and drawer mesh_drawer_gather_a (foliage/gather_draw.h; its mesh-task draws recorded in
        // JobDraw::mesh_tasks, its binds not ported); draw_deformable_model's items are drawn by the cube key
        // (renderer.cpp face_keys_jobs). Other delegates: the call recorded (JobDraw::delegate), hr draws nothing for it)
        struct GatherHooks final : pf::GatherDrawHooks {
            std::vector<uint64_t> draws;
            void set_tiled_cache_action(uint64_t, uint32_t) override {}
            void set_tiled_cache_tile_size(uint64_t, uint32_t, uint32_t) override {}
            void bind_7a60(uint64_t, const pr::DrawShapeRecord&) override {}
            void bind_5d00(uint64_t, const pr::DrawShapeRecord&, uint64_t) override {}
            void bind(uint64_t, uint64_t, const pr::DrawShapeRecord&, uint32_t, uint64_t) override {}
            uint32_t entry_vfunc28(uint64_t fn, uint64_t) override {
                unreached(("mesh_drawer_gather_a: an entry's vfunc +0x28 other than f_ssb_alignment_get " + std::to_string(fn)).c_str());
            }
            void entry_vfunc10(uint64_t, uint64_t, uint64_t) override {}
            void draw_mesh_tasks_indirect(uint64_t, uint64_t a) override { draws.push_back(a); }
        };
        struct Hooks final : pr::DrawShapeHooks {
            const pr::ShapeItem& item;
            pr::GuestMemory& mem;
            pr::DrawContext& ctx;
            uint64_t called = 0;
            int kind = -1;
            GatherHooks gather;
            Hooks(const pr::ShapeItem& i, pr::GuestMemory& m, pr::DrawContext& c) : item(i), mem(m), ctx(c) {}
            void set_geometry_mode(uint64_t, uint8_t) override {}
            uint32_t material_bind(pr::DrawContext& c, uint64_t) override { return job_hooks::material_bind(c, item); }
            uint64_t self = 0;
            void call_slot30(uint64_t fn, uint64_t th, int32_t, const pr::DrawShapeRecord&) override { called = fn, kind = 1, self = th; }
            uint32_t call_gate20(uint64_t fn, uint64_t th) override {
                if (fn == kFoliageGatherGate) return pf::foliage_gather_gate(mem, th);
                called = fn, kind = 5;   // (not ported: recorded, its answer and the +0x58 call unknown)
                return 0;
            }
            void call_slot58(uint64_t fn, uint64_t th, const pr::DrawShapeRecord& r, uint32_t w2) override {
                called = fn, kind = 2;
                if (fn == kMeshDrawerGather)
                    pf::mesh_drawer_gather_a(mem, th, r, ctx, g_cur.cascade, w2, 0, ctx.job ? ctx.job->command_buffer : 0, gather);
            }
            void call_member(uint64_t fn, uint64_t, const pr::DrawShapeRecord&) override { called = fn, kind = 3; }
            void call_invoke(uint64_t fn, uint64_t, const pr::DrawShapeRecord&) override { called = fn, kind = 4; }
        };
        if (!g_frame->ds_mem) unreached("draw_shape's inputs (record tag 87)");
        Hooks dh(item, *g_frame->ds_mem, *ctx);
        pr::draw_shape(*g_frame->ds_mem, h->second->guest_item, *ctx, ctx->job ? ctx->job->command_buffer : 0, lod, draw_flags, dh);
        g_ds_tally[{ctx->pass_byte, dh.kind, dh.called}]++;
        if (g_cur.layer) {   // (the item's class by its delegate's vtable +0x58 (tag 87, translated when ported))
            const uint64_t drawer = delegate_slot58(*g_frame->ds_mem, h->second->guest_item);
            if (drawer == kMeshDrawerGather) g_cur.layer->foliage_draws[drawer] += dh.kind == 2 ? (uint32_t)dh.gather.draws.size() : 0;
            if (dh.kind == 5) g_cur.layer->foliage_unported[dh.called]++;
        }
        if (dh.kind == 2 && dh.called == kMeshDrawerGather) g_gather_tally[ctx->pass_byte] += dh.gather.draws.size();
        if (g_cur.draw) {
            if (dh.kind < 0) g_cur.layer->drawn[h->second->inst].erase(h->second->shape);   // (a gate refused: not drawn)
            else {
                g_cur.draw->delegate = dh.called, g_cur.draw->delegate_kind = dh.kind;
                g_cur.draw->mesh_tasks = dh.gather.draws;
                // (the +0x30 slot's object's [this+0x18]: draw_deformable_model's tera scene (0x80435bec), captured in tag 87)
                if (dh.kind == 1)
                    if (const uint8_t* t = g_frame->ds_mem->at(dh.self + 0x18, 8)) std::memcpy(&g_cur.draw->delegate_scene, t, 8);
            }
        }
        g_cur.draw = nullptr, g_cur.item = nullptr;
        return;
    }
    if (!g_cur.layer) return;
    JobDraw& d = g_cur.layer->drawn[h->second->inst][h->second->shape];
    d.self = true, d.lod = (int)lod, d.drawer = item.drawer;
    // (a probe set job: the item's own drawer [[SI]+0x58], the instanced drawer draw_occlusion_gated_b on the port, in
    // this job's context (the main view's layers take theirs from cull_port_set_draws))
    if (g_cur.probe && item.drawer == kInstancedDrawer) {
        std::string why;
        if (!cull_port_set_draw(h->second->guest_model, h->second->guest_item, static_cast<pr::InstanceDrawContext&>(*ctx), lod, draw_flags,
                                g_cur.view, d.set_drawn, why))
            unreached(("the instanced drawer in a probe set job: " + why).c_str());
    }
}

void mesh_tasks() {
    if (!g_cur.item) unreached("command_draw_mesh_tasks outside an item's draw");
    if (g_cur.draw) g_cur.draw->whole = true;
}

bool index_buffer(const void* buffer) {
    if (!g_cur.on) return false;
    if (!g_frame->tag_set.count(buffer)) unreached("a LOD mesh draw of another index buffer");
    g_cur.tag = static_cast<const LodTag*>(buffer);
    return true;
}

void draw_elements(int32_t count, uint64_t index_address) {
    if (!g_cur.tag || !g_cur.item) unreached("an index draw without a LOD mesh's index buffer");
    if (g_cur.draw) {
        if ((int)g_cur.tag->lod != g_cur.draw->lod) g_cur.draw->other_lod_runs++;
        else g_cur.draw->runs.emplace_back((uint32_t)(index_address >> g_cur.tag->shift), (uint32_t)count);
    }
    g_cur.tag = nullptr;
}

}  // namespace job_hooks

}  // namespace hr

// (render_job_record's hooks other than the draws (hr/cull_shapes_port.cpp has the material bind, the block count, the
// gates and the command writes it shares with the instanced drawers): while a job runs on the port, the state binds
// keep the context's group and class (their command writes are hr's to make), the pass state and the query begin
// write commands only; the clones of the record loop other than the inline one and a key's own mask function are not
// provided. Outside a job (hr/submesh_runs.cpp's run loop) none is reached: a wiring fault)
namespace hr::port::render {
void command_set_pass_state_a(uint64_t, float) {
    if (!hr::job_hooks::active()) std::abort();
}
void command_set_pass_state_b(uint64_t, float) {
    if (!hr::job_hooks::active()) std::abort();
}
uint64_t pass_key_mask_function(const PassKey*) {
    if (!hr::job_hooks::active()) std::abort();
    hr::job_hooks::unreached("pass_key_mask_function (a key's own mask function [[K+0x50]+0x10])");
}
// (job_records_dispatch's other clones: mask 0 the plain one (render/record_loop_plain.h); the others not ported)
void record_loop_specialised(uint32_t mask, const QueueRecord* const* records, int32_t count, DrawContext* ctx,
                             uint32_t item_mask, uint32_t, uint32_t draw_flags) {
    if (!hr::job_hooks::active()) std::abort();
    hr::job_hooks::specialised(mask, records, count, ctx, item_mask, draw_flags);
}
// (the plain clone's NVN state calls: the state is hr's; nothing written while a job runs. Its pass observer's calls are
// the game's: not provided)
uint32_t call_observer_enabled(uint64_t, const PassObserver*) {
    if (!hr::job_hooks::active()) std::abort();
    hr::job_hooks::unreached("call_observer_enabled (the pass observer's own function)");
}
void call_observer_notify(uint64_t, const PassObserver*, const PassObserverEvent*) {
    if (!hr::job_hooks::active()) std::abort();
    hr::job_hooks::unreached("call_observer_notify (the pass observer's own function)");
}
void call_observer_member(uint64_t, const void*, const PassObserverEvent*) {
    if (!hr::job_hooks::active()) std::abort();
    hr::job_hooks::unreached("call_observer_member (the pass observer's own function)");
}
void nvn_blend_state_set_defaults(NvnBlendState*) {
    if (!hr::job_hooks::active()) std::abort();
}
void nvn_blend_state_set_blend_target(NvnBlendState*, int32_t) {
    if (!hr::job_hooks::active()) std::abort();
}
void nvn_blend_state_set_blend_func(NvnBlendState*, uint8_t, uint8_t, uint8_t, uint8_t) {
    if (!hr::job_hooks::active()) std::abort();
}
void nvn_blend_state_set_blend_equation(NvnBlendState*, uint8_t, uint8_t) {
    if (!hr::job_hooks::active()) std::abort();
}
void nvn_color_state_set_defaults(NvnColorState*) {
    if (!hr::job_hooks::active()) std::abort();
}
void nvn_color_state_set_blend_enable(NvnColorState*, int32_t, uint8_t) {
    if (!hr::job_hooks::active()) std::abort();
}
void nvn_color_state_set_logic_op(NvnColorState*, int32_t) {
    if (!hr::job_hooks::active()) std::abort();
}
void nvn_command_buffer_bind_blend_state(uint64_t, const NvnBlendState*) {
    if (!hr::job_hooks::active()) std::abort();
}
void nvn_command_buffer_bind_color_state(uint64_t, const NvnColorState*) {
    if (!hr::job_hooks::active()) std::abort();
}
void nvn_command_buffer_set_blend_color(uint64_t, const float*) {
    if (!hr::job_hooks::active()) std::abort();
}
void nvn_channel_mask_state_set_channel_mask(NvnChannelMaskState*, int32_t, uint8_t, uint8_t, uint8_t, uint8_t) {
    if (!hr::job_hooks::active()) std::abort();
}
void nvn_command_buffer_bind_channel_mask_state(uint64_t, const NvnChannelMaskState*) {
    if (!hr::job_hooks::active()) std::abort();
}
void nvn_depth_stencil_state_set_depth_test_enable(NvnDepthStencilState*, uint8_t) {
    if (!hr::job_hooks::active()) std::abort();
}
void nvn_depth_stencil_state_set_depth_write_enable(NvnDepthStencilState*, uint8_t) {
    if (!hr::job_hooks::active()) std::abort();
}
void nvn_depth_stencil_state_set_depth_func(NvnDepthStencilState*, DepthFunc) {
    if (!hr::job_hooks::active()) std::abort();
}
void nvn_depth_stencil_state_set_stencil_test_enable(NvnDepthStencilState*, uint8_t) {
    if (!hr::job_hooks::active()) std::abort();
}
void nvn_depth_stencil_state_set_stencil_func(NvnDepthStencilState*, int32_t, uint8_t) {
    if (!hr::job_hooks::active()) std::abort();
}
void nvn_depth_stencil_state_set_stencil_op(NvnDepthStencilState*, int32_t, uint8_t, uint8_t, uint8_t) {
    if (!hr::job_hooks::active()) std::abort();
}
void nvn_command_buffer_bind_depth_stencil_state(uint64_t, const NvnDepthStencilState*) {
    if (!hr::job_hooks::active()) std::abort();
}
void nvn_command_buffer_set_stencil_value_mask(uint64_t, int32_t, uint32_t) {
    if (!hr::job_hooks::active()) std::abort();
}
void nvn_command_buffer_set_stencil_mask(uint64_t, int32_t, uint32_t) {
    if (!hr::job_hooks::active()) std::abort();
}
void nvn_command_buffer_set_stencil_ref(uint64_t, int32_t, uint32_t) {
    if (!hr::job_hooks::active()) std::abort();
}
void nvn_polygon_state_set_cull_face(NvnPolygonState*, CullFace) {
    if (!hr::job_hooks::active()) std::abort();
}
void nvn_polygon_state_set_front_face(NvnPolygonState*, int32_t) {
    if (!hr::job_hooks::active()) std::abort();
}
void nvn_polygon_state_set_polygon_mode(NvnPolygonState*, PolygonMode) {
    if (!hr::job_hooks::active()) std::abort();
}
void nvn_polygon_state_set_polygon_offset_enables(NvnPolygonState*, int32_t) {
    if (!hr::job_hooks::active()) std::abort();
}
void nvn_command_buffer_bind_polygon_state(uint64_t, const NvnPolygonState*) {
    if (!hr::job_hooks::active()) std::abort();
}
void nvn_command_buffer_set_polygon_offset_clamp(uint64_t, float, float, float) {
    if (!hr::job_hooks::active()) std::abort();
}
void nvn_command_buffer_set_depth_clamp(uint64_t, uint8_t) {
    if (!hr::job_hooks::active()) std::abort();
}
void command_set_render_enable(uint64_t) {
    if (!hr::job_hooks::active()) std::abort();
}
// (0x80087cb4..0x80087dc0 / 0x80087810..0x80087cb0: the group stored at ctx+0x5b, the class at ctx+0x5a; the state
// they bind is hr's (its other context writes +0x58, +0x5c, +0x60: not ported, no draw decision reads them, I))
void bind_state_group(DrawContext& ctx, const QueueRecord&, uint32_t group) {
    if (!hr::job_hooks::active()) std::abort();
    ctx.state_group = (int8_t)group;
}
void bind_state_class(DrawContext& ctx, const QueueRecord&, uint32_t state_class) {
    if (!hr::job_hooks::active()) std::abort();
    ctx.state_class = (uint8_t)state_class;
}
// (an item's own drawer [[SI]+0x58] (an instance set's, draw_occlusion_gated_b): recorded as drawn by itself at the
// record's LOD; its instances' draws stay the instanced drawer's per hr layer (cull_port_set_draws))
void item_draw_self(const ShapeItem* item, DrawContext* ctx, uint32_t lod, uint32_t draw_flags) {
    if (!hr::job_hooks::active()) std::abort();
    hr::job_hooks::self_draw(*item, ctx, lod, draw_flags);
}
void occl_gating_b(const ShapeItem*, const DrawContext*) {
    if (!hr::job_hooks::active()) std::abort();
}
void occl_gating_c(const void*, const JobHolder*, uint8_t) {
    if (!hr::job_hooks::active()) std::abort();
    hr::job_hooks::unreached("occl_gating_c (the stored list's count)");
}
}  // namespace hr::port::render
