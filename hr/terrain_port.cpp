// The terrain on the verified ports (terrain_port.h)
#include "terrain_port.h"

#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <mutex>
#include <unordered_map>
#include <cstdio>
#include <cstring>
#include <algorithm>
#include <memory>

#include "port/terrain/ground_select.h"
#include "port/terrain/ground_select_post.h"
#include "port/terrain/view_mask.h"
#include "view_occluder.h"

namespace hr::port::terrain {
void terrain_port_set(TeraDescriptor* d);
}

namespace hr {

namespace pt = port::terrain;

bool terrain_port_mask(const SceneInputs::TerrainSelection& sel, const std::vector<uint8_t>* occluder,
                       std::vector<uint64_t>& mask, std::string& why) {
    const auto& in = sel.mask_in;
    if (!in.given) return why = "inputs not handed over", false;

    // (the records as the stage's list points at them: the handed bytes, in list order)
    std::vector<pt::TeraRecord> recs(sel.records.size());
    std::vector<pt::TeraRecord*> list(sel.records.size());
    for (size_t i = 0; i < recs.size(); i++) std::memcpy(&recs[i], sel.records[i].bytes, sizeof recs[i]), list[i] = &recs[i];

    pt::TeraMaskCamera cam{};
    std::memcpy(&cam, in.camera, std::min(sizeof cam, sizeof in.camera));

    // (the deformable list: S+0x2d58's ring with the objects at node - offset)
    struct Holder {
        pt::TeraDeformable d{};
        pt::TeraListNode n{};
    };
    std::vector<std::unique_ptr<Holder>> objs;
    pt::TeraDeformableList dl{};
    dl.head.prev = dl.head.next = &dl.head;
    dl.count = (uint32_t)in.deformables.size();
    dl.node_offset = (int32_t)offsetof(Holder, n);
    for (const auto& src : in.deformables) {
        auto h = std::make_unique<Holder>();
        h->d.group = src.group, h->d.height_lo = src.height_lo, h->d.height_hi = src.height_hi, h->d.flags = src.flags;
        h->n.prev = dl.head.prev, h->n.next = &dl.head;
        dl.head.prev->next = &h->n, dl.head.prev = &h->n;
        objs.push_back(std::move(h));
    }

    // (the cascade system G2: read on the cascade pass with camera 5..8)
    pt::TeraCascadeSettings settings{};
    settings.enabled_4e0 = in.cascade_enabled_4e0, settings.enabled_a40 = in.cascade_enabled_a40;
    settings.flags_19f8 = in.cascade_flags_19f8;
    std::vector<std::vector<pt::TeraCascade>> cascades(in.cascade_views.size());
    std::vector<pt::TeraCascadeView> views(in.cascade_views.size());
    for (size_t v = 0; v < views.size(); v++) {
        cascades[v].resize(std::max<size_t>(1, in.cascade_views[v].cascades.size()));
        for (size_t c = 0; c < in.cascade_views[v].cascades.size(); c++) {
            cascades[v][c].plane_count = in.cascade_views[v].cascades[c].plane_count;
            std::memcpy(cascades[v][c].planes, in.cascade_views[v].cascades[c].planes, sizeof cascades[v][c].planes);
        }
        views[v].cascade_count = (uint32_t)in.cascade_views[v].cascades.size();
        views[v].cascades = cascades[v].data();
    }
    if (views.empty()) views.resize(1), cascades.resize(1), cascades[0].resize(1), views[0].cascades = cascades[0].data();
    auto g2 = std::make_unique<pt::TeraCascadeSystem>();
    std::memset(g2.get(), 0, sizeof *g2);
    g2->settings = &settings;
    g2->view_count = (uint32_t)in.cascade_views.size();
    g2->views = views.data();
    g2->view_mask = in.cascade_view_mask;

    ViewOccluder vo;
    pt::TeraMaskOccluder mo{};
    if (in.occluder) {
        if (!occluder || !vo.read(*occluder)) return why = "the call had an occluder; its block is not handed over whole", false;
        mo.grid = &vo.o;   // (SubmeshOccluder is the readable Occluder plus the view rows and the corner flag)
        std::memcpy(mo.to_view, vo.o.view_rows, sizeof mo.to_view);
        mo.box_corners = vo.o.corner_points;
    }

    pt::TeraViewMaskArgs a{};
    a.deformables = &dl;
    a.tera_view = in.tera_view, a.camera_index = in.camera_index;
    a.camera = &cam;
    a.occluder = in.occluder ? &mo : nullptr;
    a.record_count = (int32_t)list.size();
    a.records = list.data();
    a.mask_records = in.mask_records;
    a.far_override = in.far_override;
    a.cascade_pass = in.cascade_pass;
    a.deformable_group = in.deformable_group;
    a.cascades = g2.get();
    // (the mask: the memset's (2 w7 + 7) / 8 bytes and every index the walk can set (< 0x800))
    mask.assign(std::max<size_t>({sel.mask.size(), ((size_t)in.mask_records * 2 + 63) / 64, size_t(0x800 * 2 / 64)}), 0);
    pt::tera_view_mask_build(mask.data(), a);
    if (std::getenv("HR_TERRAIN_PORT_DEBUG")) {   // (temporary: the cascade inputs)
        std::fprintf(stderr, "hr: terrain mask debug: tera view %u camera %u cascade pass %u group %u far %g occluder %d; settings %u %u %#x; view mask %#x, %zu views:",
                     in.tera_view, in.camera_index, in.cascade_pass, in.deformable_group, in.far_override, in.occluder, in.cascade_enabled_4e0,
                     in.cascade_enabled_a40, in.cascade_flags_19f8, in.cascade_view_mask, in.cascade_views.size());
        for (const auto& v : in.cascade_views) {
            std::fprintf(stderr, " [");
            for (const auto& c : v.cascades) std::fprintf(stderr, " %d", c.plane_count);
            std::fprintf(stderr, " ]");
        }
        std::fprintf(stderr, "; %zu deformables\n", in.deformables.size());
    }
    return true;
}

std::string terrain_mask_check(const std::vector<uint64_t>& port, const std::vector<uint64_t>& engine, size_t bytes) {
    for (size_t i = 0; i * 8 < bytes; i++) {
        const size_t n = std::min<size_t>(8, bytes - i * 8);
        const uint64_t keep = n == 8 ? ~0ull : (1ull << (8 * n)) - 1;
        const uint64_t p = (i < port.size() ? port[i] : 0) & keep, e = (i < engine.size() ? engine[i] : 0) & keep;
        if (p != e) {
            char b[120];
            std::snprintf(b, sizeof b, "word %zu differs: port %016llx engine %016llx", i, (unsigned long long)p, (unsigned long long)e);
            return b;
        }
    }
    return "equal (" + std::to_string(bytes) + " bytes)";
}

}  // namespace hr

// ============================================================================================================
// tera_ground_select on the handed-over inputs
// ============================================================================================================

namespace hr::port::terrain {

// (the engine functions the selection calls (ground_select.h / ground_select_post.h), for the stage
// terrain_port_select builds: the default descriptor as handed over, the heaps plain host memory,
// no memory pools to invalidate (TeraResourceData's pools are null); the 3D height samplers are the port's (OoT draws
// mode 2D only: view +0x3a is only written 0))
namespace {
thread_local TeraDescriptor* t_default = nullptr;
TeraHeapManager g_manager{};
}  // namespace
void terrain_port_set(TeraDescriptor* d) { t_default = d; }
// (the Ground stage's vfunc +0x28 is always f_807fae10 -> f_807fae20 = stage + 0x18 (ground_select.h); the handed
// ranges are copied there)
TeraLodRanges* tera_ground_lod_ranges(TeraGroundStage* stage) { return tera_ground_stage_lod_ranges(stage); }
TeraDescriptor* tera_default_descriptor() { return t_default; }
uint32_t nvn_memory_pool_get_flags(NvnMemoryPool*) { return 0; }
void nvn_memory_pool_invalidate_mapped_range(NvnMemoryPool*, int64_t, int64_t) {}
const uint8_t* tera_texture_format_info(uint32_t) {
    static const uint8_t none[21] = {};
    return none;
}
TeraHeapManager* tera_heap_manager() { return &g_manager; }
TeraHeap* tera_heap_override() { return reinterpret_cast<TeraHeap*>(&g_manager); }   // (any non-null heap: host memory)
uint32_t tera_heap_tls_slot() { return 0; }
uint64_t os_get_tls_value(uint32_t) { return 0; }
void* heap_aligned_alloc(uint64_t align, uint64_t size) { return std::aligned_alloc(std::max<uint64_t>(align, 16), (size + 15) & ~15ull); }
void* tera_heap_alloc(TeraHeap*, uint64_t size, uint64_t align) { return heap_aligned_alloc(align, size); }
void tera_heap_free_object(TeraHeap*, void* p) { std::free(p); }
void heap_free_in(void* p, TeraHeap*) { std::free(p); }

}  // namespace hr::port::terrain

namespace hr {

namespace {
std::unordered_map<const void*, uint32_t> g_alignments;
std::mutex g_alignment_lock;
}  // namespace

uint32_t terrain_port_alignment(const void* buffer) {
    std::lock_guard<std::mutex> l(g_alignment_lock);
    const auto it = g_alignments.find(buffer);
    return it == g_alignments.end() ? 0 : it->second;
}

bool terrain_port_select(const SceneInputs::TerrainSelection& sel, SceneInputs::TerrainSelection& out, std::string& check,
                         std::string& why) {
    const auto& in = sel.select_in;
    if (!in.given) return why = "inputs not handed over", false;
    pt::TeraViewParams view{};
    std::memcpy(&view, in.view, std::min(sizeof view, sizeof in.view));
    if (view.mode_3d == 1)
        return why = "view mode 3D: the corner heights need tera_height_sample 0x83ab6580 / tera_height_sample_bounded 0x83ab6450 (unported)", false;

    // (the descriptors: the scene's, the residency lists', the default)
    auto desc_of = [](const SceneInputs::TerrainSelection::SelectInputs::Descriptor& d) {
        pt::TeraDescriptor t{};
        t.id = d.id, t.slot = d.slot, t.texels = d.texels, t.border = d.border;
        return t;
    };
    std::vector<pt::TeraDescriptor> descs;
    for (const auto& d : in.descriptors) descs.push_back(desc_of(d));
    std::vector<pt::TeraDescriptor*> desc_ptrs;
    for (auto& d : descs) desc_ptrs.push_back(&d);
    pt::TeraDescriptor def = desc_of(in.default_descriptor);
    std::vector<pt::TeraDescriptor> la(in.list_a_slots.size()), lb(in.list_b_slots.size());
    std::vector<pt::TeraDescriptor*> la_p, lb_p;
    for (size_t i = 0; i < la.size(); i++) la[i].slot = in.list_a_slots[i], la_p.push_back(&la[i]);
    for (size_t i = 0; i < lb.size(); i++) lb[i].slot = in.list_b_slots[i], lb_p.push_back(&lb[i]);

    // (the node tree: nodes, their packed resource arrays, the stage descriptor slot's height bounds)
    size_t nres = 0;
    for (const auto& n : in.nodes) nres += n.resources.size();
    std::vector<pt::TeraNode> nodes(in.nodes.size());
    std::vector<pt::TeraResource> res(nres);
    std::vector<pt::TeraResource*> res_ptrs(nres);
    std::vector<std::unique_ptr<pt::TeraResourceData>> datas;
    std::unordered_map<uint64_t, pt::TeraNode*> node_at;
    std::unordered_map<const pt::TeraNode*, uint64_t> node_guest;
    for (size_t i = 0; i < in.nodes.size(); i++) node_at[in.nodes[i].guest] = &nodes[i], node_guest[&nodes[i]] = in.nodes[i].guest;
    auto node_of = [&](uint64_t g) -> pt::TeraNode* {
        const auto it = node_at.find(g);
        return it == node_at.end() ? nullptr : it->second;
    };
    char b[200];
    for (size_t i = 0, r = 0; i < in.nodes.size(); i++) {
        const auto& src = in.nodes[i];
        pt::TeraNode& n = nodes[i];
        n.bits = src.bits, n.id = src.id, n.resource_mask = src.resource_mask;
        n.parent = node_of(src.parent);
        if (src.parent && !n.parent) {
            std::snprintf(b, sizeof b, "node 0x%llx's parent 0x%llx is not handed over", (unsigned long long)src.guest, (unsigned long long)src.parent);
            return why = b, false;
        }
        for (int c = 0; c < 4; c++) {
            n.children[c] = node_of(src.children[c]);
            if (src.children[c] && !n.children[c]) {
                std::snprintf(b, sizeof b, "node 0x%llx's child 0x%llx is not handed over", (unsigned long long)src.guest, (unsigned long long)src.children[c]);
                return why = b, false;
            }
        }
        if ((size_t)std::popcount(src.resource_mask) != src.resources.size()) {
            std::snprintf(b, sizeof b, "node 0x%llx: %zu resources for mask %#x", (unsigned long long)src.guest, src.resources.size(), src.resource_mask);
            return why = b, false;
        }
        n.resources = src.resources.empty() ? nullptr : &res_ptrs[r];
        for (const auto& sr : src.resources) {
            pt::TeraResource& t = res[r];
            res_ptrs[r++] = &t;
            t.flags = sr.flags, t.state = sr.state, t.height_lo = sr.height_lo, t.height_hi = sr.height_hi;
            if (!sr.data) continue;
            auto d = std::make_unique<pt::TeraResourceData>();
            std::memset(d.get(), 0, sizeof *d);
            if (sr.bounds) {
                std::memcpy(&d->bounds_unbiased, sr.bounds_head, sizeof sr.bounds_head);
                const uint32_t bias = d->bounds_unbiased == 0 ? d->bounds[0].base_offset : 0u;
                for (size_t k = 0; k < 16; k++)
                    d->bounds[k].texels = k < sr.texels.size() && !sr.texels[k].empty() ? sr.texels[k].data() + bias : nullptr;
            }
            t.data = d.get();
            datas.push_back(std::move(d));
        }
    }
    pt::TeraNode* root = node_of(in.root);
    if (!root) return why = "the root node is not handed over", false;

    // (the residency: the current bitset in both slots, enough words past the ids for node_resident_second)
    std::vector<uint64_t> bits = in.bitset;
    bits.resize(bits.size() + 4, 0);
    auto resid = std::make_unique<pt::TeraResidency>();
    std::memset(resid.get(), 0, sizeof *resid);
    resid->bitsets[0] = resid->bitsets[1] = bits.data();
    resid->list_a_count = (int32_t)la_p.size(), resid->list_a = la_p.data();
    resid->list_b_count = (int32_t)lb_p.size(), resid->list_b = lb_p.data();
    resid->flags = in.residency_flags;

    pt::TeraScene scene{};
    scene.flags = in.scene_flags, scene.max_level = in.max_level, scene.root = root;
    scene.root_x = in.root_x, scene.root_z = in.root_z, scene.root_size = in.root_size, scene.world_scale = in.world_scale;
    scene.offset_x = in.offset_x, scene.offset_z = in.offset_z;
    scene.descriptor_count = (int32_t)desc_ptrs.size(), scene.descriptors = desc_ptrs.data();

    pt::TeraViewContext ctx{};
    ctx.view = &view;
    std::memcpy(ctx.eye, in.eye, sizeof ctx.eye);
    ctx.resolution = in.resolution, ctx.record_base = in.record_base;


    // (the stage: the record pool (its records' +5 as before the call), the list, the seam lists and pool, the
    // buffers, the work state)
    std::vector<uint64_t> stage_words(0x470 / 8, 0);
    pt::TeraGroundStage* st = reinterpret_cast<pt::TeraGroundStage*>(stage_words.data());
    pt::TeraGroundStagePost* post = reinterpret_cast<pt::TeraGroundStagePost*>(stage_words.data());
    // (the LOD ranges: the stage's own block at +0x18, 0x88 bytes)
    static_assert(sizeof(pt::TeraLodRanges) <= 0x88);
    std::memcpy(reinterpret_cast<uint8_t*>(st) + 0x18, in.lod_ranges, sizeof in.lod_ranges);
    std::vector<pt::TeraRecord> pool(in.pool_capacity);
    std::memset(pool.data(), 0, pool.size() * sizeof(pt::TeraRecord));
    for (size_t i = 0; i < pool.size() && i < in.pool_flags.size(); i++) pool[i].flags = in.pool_flags[i];
    std::vector<pt::TeraRecord*> list(std::max(0, in.record_capacity) + 1, nullptr);
    st->pool.capacity = in.pool_capacity, st->pool.records = pool.data();
    st->records = list.data(), st->record_count = in.record_count, st->record_capacity = in.record_capacity;
    st->residency = resid.get();
    st->descriptor_id = in.descriptor_id;
    std::vector<uint8_t> extra_ids = in.extra_ids;
    std::vector<pt::TeraDescriptor*> extras(extra_ids.size() + 1, nullptr);
    st->extra_count = (int32_t)extra_ids.size(), st->extra_ids = extra_ids.data(), st->extra_descriptors = extras.data();
    st->flags = in.stage_flags;
    std::vector<pt::TeraSeam> seams(in.seam_pool_capacity);
    std::vector<pt::TeraSeam*> sz(std::max(0, in.seam_z_capacity) + 1), sx(std::max(0, in.seam_x_capacity) + 1);
    post->seams_z = {in.seam_z_count, in.seam_z_capacity, sz.data()};
    post->seams_x = {in.seam_x_count, in.seam_x_capacity, sx.data()};
    post->seam_pool.capacity = in.seam_pool_capacity, post->seam_pool.seams = seams.data();
    pt::TeraGpuMemoryBlock blocks[2]{};
    pt::TeraGpuMemory mems[2]{};
    for (int k = 0; k < 2; k++) {
        std::memcpy(&post->buffers[k], in.buffers[k], sizeof post->buffers[k]);
        post->buffers[k].vtable = nullptr;
        blocks[k].address = in.buffer_memory_address[k];
        mems[k].block = &blocks[k];
        post->buffers[k].memory = in.buffer_memory_address[k] ? &mems[k] : nullptr;
        std::lock_guard<std::mutex> l(g_alignment_lock);
        g_alignments[&post->buffers[k]] = in.buffer_alignment[k];
    }
    // (the persistent work state (kHeapWork clear): the bucket store with its pages, the two lists, the neighbour grid
    // at +0x48, as the stage's init leaves them (empty buckets, free lists chained))
    struct Work {
        pt::TeraWorkState state{};
        uint8_t pad[0x48 - sizeof(pt::TeraWorkState) > 0x48 ? 0 : 0x48 - sizeof(pt::TeraWorkState)]{};
        pt::TeraNeighbourGrid grid{};
    };
    static_assert(offsetof(Work, grid) == 0x48);
    Work work{};
    pt::TeraBucketStore store{};
    std::vector<pt::TeraBucket> buckets(in.work_bucket_count);
    std::vector<pt::TeraRecord*> pages((size_t)in.work_page_capacity * 128);
    std::vector<pt::TeraWorkItem> items[2];
    std::vector<pt::TeraWorkItem*> item_ptrs[2];
    std::vector<pt::TeraNeighbourLevel> levels;
    if (!(in.stage_flags & (uint8_t)pt::StageFlag::kHeapWork)) {
        for (auto& bk : buckets) std::memset(&bk, 0, sizeof bk), bk.page_index = -1;
        store.page_capacity = in.work_page_capacity, store.pages = pages.data(), store.pool = &store;
        store.bucket_count = in.work_bucket_count, store.buckets = buckets.data();
        work.state.buckets = &store;
        for (int k = 0; k < 2; k++) {
            const int32_t cap = std::max(0, in.work_list_capacity[k]);
            items[k].resize(cap), item_ptrs[k].resize(cap + 1);
            for (int32_t i = 0; i + 1 < cap; i++) items[k][i].node = reinterpret_cast<pt::TeraNode*>(&items[k][i + 1]);
            work.state.lists[k].capacity = cap, work.state.lists[k].items = item_ptrs[k].data();
            work.state.lists[k].free_head = cap ? items[k].data() : nullptr;
        }
        levels.resize(16);
        std::memset(levels.data(), 0, levels.size() * sizeof(pt::TeraNeighbourLevel));
        work.grid.level_count = 16, work.grid.levels = levels.data();
        st->work = &work.state;
    }

    pt::terrain_port_set(&def);
    const uint8_t active = pt::tera_ground_select(st, &scene, &ctx, in.stage_index, in.frame_parity);
    pt::terrain_port_set(nullptr);
    {
        std::lock_guard<std::mutex> l(g_alignment_lock);
        g_alignments.erase(&post->buffers[0]), g_alignments.erase(&post->buffers[1]);
    }
    if (!active) return why = "the stage is not active (+0x468 bit 1 clear)", false;
    if (std::getenv("HR_TERRAIN_PORT_DEBUG")) {   // (temporary: the selection's shape against the engine's)
        std::unordered_map<uint64_t, size_t> eng;
        for (size_t i = 0; i < sel.records.size(); i++) eng[sel.records[i].guest] = i;
        size_t in_eng = 0;
        for (int32_t i = 0; i < st->record_count; i++) in_eng += eng.count(in.pool_guest + (uint64_t)(st->records[i] - pool.data()) * 0x80);
        std::fprintf(stderr, "hr: terrain port debug: in count %d cap %d pool %d nodes %zu flags %#x res %#x scene %#x max level %d; out %d (%zu in the engine's); "
                     "work pages %d buckets %d lists %d / %d; ranges", in.record_count, in.record_capacity, in.pool_capacity, in.nodes.size(), in.stage_flags,
                     in.residency_flags, in.scene_flags, in.max_level, st->record_count, in_eng, in.work_page_capacity, in.work_bucket_count,
                     in.work_list_capacity[0], in.work_list_capacity[1]);
        for (int k = 0; k < 0x88 / 4; k++) { float f; std::memcpy(&f, in.lod_ranges + 4 * k, 4); std::fprintf(stderr, " %g", f); }
        std::fprintf(stderr, "\nhr: terrain port debug: engine records (guest, +0..+0x20 words):");
        for (size_t i = 0; i < sel.records.size() && i < 8; i++) {
            std::fprintf(stderr, "\n  %#llx", (unsigned long long)sel.records[i].guest);
            for (int w = 0; w < 0x20; w += 4) { uint32_t v; std::memcpy(&v, sel.records[i].bytes + w, 4); std::fprintf(stderr, " %08x", v); }
        }
        std::fprintf(stderr, "\nhr: terrain port debug: port records:");
        for (int32_t i = 0; i < st->record_count && i < 8; i++) {
            std::fprintf(stderr, "\n  %#llx", (unsigned long long)(in.pool_guest + (uint64_t)(st->records[i] - pool.data()) * 0x80));
            for (int w = 0; w < 0x20; w += 4) { uint32_t v; std::memcpy(&v, (const uint8_t*)st->records[i] + w, 4); std::fprintf(stderr, " %08x", v); }
        }
        std::fprintf(stderr, "\n");
    }

    // (the output in the hand-over's form: guest addresses for every pointer)
    auto rec_guest = [&](const pt::TeraRecord* r) -> uint64_t {
        return r ? in.pool_guest + (uint64_t)(r - pool.data()) * 0x80 : 0;
    };
    auto put64 = [](uint8_t* p, uint64_t v) { std::memcpy(p, &v, 8); };
    out = sel;
    out.records.assign(st->record_count, {});
    for (int32_t i = 0; i < st->record_count; i++) {
        const pt::TeraRecord* r = st->records[i];
        auto& o = out.records[i];
        o.guest = rec_guest(r);
        std::memcpy(o.bytes, r, 0x80);
        const pt::TeraRecordTexture* tex = reinterpret_cast<const pt::TeraRecordTexture*>(o.bytes + 0x20);
        put64(o.bytes + 0x28, tex->node ? node_guest[tex->node] : 0);
        put64(o.bytes + 0x38, r->node ? node_guest[r->node] : 0);
        for (int k = 0; k < 4; k++) put64(o.bytes + 0x58 + 8 * k, rec_guest(r->neighbours[k]));
    }
    auto seams_out = [&](const pt::TeraSeamList& l, std::vector<SceneInputs::TerrainSelection::Seam>& v) {
        v.assign(l.count, {});
        for (int32_t i = 0; i < l.count; i++) {
            std::memcpy(v[i].bytes, l.items[i], 0x20);
            put64(v[i].bytes + 0x08, rec_guest(l.items[i]->record));
            put64(v[i].bytes + 0x10, rec_guest(l.items[i]->neighbour));
        }
    };
    seams_out(post->seams_z, out.seams_z);
    seams_out(post->seams_x, out.seams_x);
    std::memcpy(out.post, reinterpret_cast<const uint8_t*>(st) + 0x230, sizeof out.post);
    out.nodes.clear();
    for (const auto& n : in.nodes) {
        SceneInputs::TerrainSelection::Node o;
        o.guest = n.guest, o.parent = n.parent, o.bits = n.bits, o.resource_mask = n.resource_mask;
        for (const auto& r : n.resources) o.ready.push_back((r.flags & 4) || (r.data && r.state && (r.state >> 30) == 0));
        out.nodes.push_back(std::move(o));
    }

    // (the check: the engine's records, seams and post block, byte for byte)
    check.clear();
    if (out.records.size() != sel.records.size()) {
        std::snprintf(b, sizeof b, "record count %zu, engine %zu", out.records.size(), sel.records.size());
        check = b;
    }
    for (size_t i = 0; check.empty() && i < out.records.size(); i++) {
        if (out.records[i].guest != sel.records[i].guest) {
            std::snprintf(b, sizeof b, "record %zu at 0x%llx, engine 0x%llx", i, (unsigned long long)out.records[i].guest,
                          (unsigned long long)sel.records[i].guest);
            check = b;
        }
        for (int w = 0; check.empty() && w < 0x80; w += 4)
            if (std::memcmp(out.records[i].bytes + w, sel.records[i].bytes + w, 4)) {
                uint32_t p, e;
                std::memcpy(&p, out.records[i].bytes + w, 4), std::memcpy(&e, sel.records[i].bytes + w, 4);
                std::snprintf(b, sizeof b, "record %zu (index %u) +0x%02x: port %08x engine %08x", i, sel.records[i].bytes[0] | sel.records[i].bytes[1] << 8, w, p, e);
                check = b;
            }
    }
    for (int s = 0; s < 2 && check.empty(); s++) {
        const auto &a = s ? out.seams_x : out.seams_z, &e = s ? sel.seams_x : sel.seams_z;
        if (a.size() != e.size()) {
            std::snprintf(b, sizeof b, "%s seams %zu, engine %zu", s ? "x" : "z", a.size(), e.size());
            check = b;
        }
        for (size_t i = 0; check.empty() && i < a.size(); i++)
            for (int w = 0; check.empty() && w < 0x20; w += 4)
                if (std::memcmp(a[i].bytes + w, e[i].bytes + w, 4)) {
                    std::snprintf(b, sizeof b, "%s seam %zu +0x%02x differs", s ? "x" : "z", i, w);
                    check = b;
                }
    }
    for (size_t w = 0; check.empty() && w + 4 <= sizeof out.post; w += 4)
        if (std::memcmp(out.post + w, sel.post + w, 4)) {
            uint32_t p, e;
            std::memcpy(&p, out.post + w, 4), std::memcpy(&e, sel.post + w, 4);
            std::snprintf(b, sizeof b, "stage +0x%03zx: port %08x engine %08x", 0x230 + w, p, e);
            check = b;
        }
    if (check.empty())
        check = "equal (" + std::to_string(out.records.size()) + " records, " + std::to_string(out.seams_z.size()) + " + " +
                std::to_string(out.seams_x.size()) + " seams, the post block)";
    return true;
}

}  // namespace hr
