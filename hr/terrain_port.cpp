// The terrain on the verified ports (terrain_port.h)
#include "terrain_port.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <unordered_map>

#include "tera/tera_GroundSelect.h"
#include "tera/tera_Height.h"
#include "tera/tera_Node.h"
#include "view_occluder.h"

namespace hr {

bool terrain_port_mask(const SceneInputs::TerrainSelection& sel, const ViewOccluder* occluder,
                       std::vector<uint64_t>& mask, std::string& why) {
    const auto& in = sel.mask_in;
    if (!in.given) return why = "inputs not handed over", false;

    // (the records as the stage's list points at them: the handed bytes, in list order)
    std::vector<::tera::Record> recs(sel.records.size());
    std::vector<::tera::Record*> list(sel.records.size());
    for (size_t i = 0; i < recs.size(); i++) std::memcpy(&recs[i], sel.records[i].bytes, sizeof recs[i]), list[i] = &recs[i];

    ::tera::MaskCamera cam{};
    std::memcpy(&cam, in.camera, std::min(sizeof cam, sizeof in.camera));

    // (the deformable list: S+0x2d58's ring with the objects at node - offset)
    struct Holder {
        ::tera::Deformable d{};
        ::tera::ListNode n{};
    };
    std::vector<std::unique_ptr<Holder>> objs;
    ::tera::DeformableList dl{};
    dl.init((int32_t)offsetof(Holder, n));
    dl.count = (uint32_t)in.deformables.size();
    for (const auto& src : in.deformables) {
        auto h = std::make_unique<Holder>();
        h->d.group = src.group, h->d.height_lo = src.height_lo, h->d.height_hi = src.height_hi, h->d.flags = src.flags;
        h->n.prev = dl.head.prev, h->n.next = &dl.head;
        dl.head.prev->next = &h->n, dl.head.prev = &h->n;
        objs.push_back(std::move(h));
    }

    // (the cascade system G2: read on the cascade pass with camera 5..8)
    ::tera::CascadeSettings settings{};
    settings.enabled_4e0 = in.cascade_enabled_4e0, settings.enabled_a40 = in.cascade_enabled_a40;
    settings.flags_19f8 = in.cascade_flags_19f8;
    std::vector<std::vector<::tera::Cascade>> cascades(in.cascade_views.size());
    std::vector<::tera::CascadeView> views(in.cascade_views.size());
    for (size_t v = 0; v < views.size(); v++) {
        cascades[v].resize(std::max<size_t>(1, in.cascade_views[v].cascades.size()));
        for (size_t c = 0; c < in.cascade_views[v].cascades.size(); c++) {
            cascades[v][c].plane_count = in.cascade_views[v].cascades[c].plane_count;
            std::memcpy(cascades[v][c].planes, in.cascade_views[v].cascades[c].planes, sizeof cascades[v][c].planes);
        }
        views[v].cascades.setBuffer((int32_t)in.cascade_views[v].cascades.size(), cascades[v].data());
    }
    if (views.empty()) views.resize(1), cascades.resize(1), cascades[0].resize(1), views[0].cascades.setBuffer(0, cascades[0].data());
    auto g2 = std::make_unique<::tera::CascadeSystem>();
    std::memset(g2.get(), 0, sizeof *g2);
    g2->settings = &settings;
    g2->views.setBuffer((int32_t)in.cascade_views.size(), views.data());
    g2->view_mask = in.cascade_view_mask;

    if (in.occluder && !occluder) return why = "the call had an occluder; none handed over", false;

    ::tera::ViewMaskArgs a{};
    a.deformables = &dl;
    a.tera_view = in.tera_view, a.camera_index = in.camera_index;
    a.camera = &cam;
    a.occluder = in.occluder ? &occluder->occ : nullptr;
    a.record_count = (int32_t)list.size();
    a.records = list.data();
    a.mask_records = in.mask_records;
    a.far_override = in.far_override;
    a.cascade_pass = in.cascade_pass;
    a.deformable_group = in.deformable_group;
    a.cascades = g2.get();
    // (the mask: the memset's (2 w7 + 7) / 8 bytes and every index the walk can set (< 0x800))
    mask.assign(std::max<size_t>({sel.mask.size(), ((size_t)in.mask_records * 2 + 63) / 64, size_t(0x800 * 2 / 64)}), 0);
    ::tera::ViewMaskBuild(mask.data(), a);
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
    ::tera::ViewParams view{};
    std::memcpy(&view, in.view, std::min(sizeof view, sizeof in.view));
    if (view.mode_3d == 1)
        return why = "view mode 3D: corner height sampling inputs not handed over", false;

    // (the descriptors: the scene's, the residency lists', the default)
    auto desc_of = [](const SceneInputs::TerrainSelection::SelectInputs::Descriptor& d) {
        ::tera::Descriptor t{};
        t.id = d.id, t.slot = d.slot, t.texels = d.texels, t.border = d.border;
        return t;
    };
    std::vector<::tera::Descriptor> descs;
    for (const auto& d : in.descriptors) descs.push_back(desc_of(d));
    std::vector<::tera::Descriptor*> desc_ptrs;
    for (auto& d : descs) desc_ptrs.push_back(&d);
    ::tera::Descriptor def = desc_of(in.default_descriptor);
    std::vector<::tera::Descriptor> la(in.list_a_slots.size()), lb(in.list_b_slots.size());
    std::vector<::tera::Descriptor*> la_p, lb_p;
    for (size_t i = 0; i < la.size(); i++) la[i].slot = in.list_a_slots[i], la_p.push_back(&la[i]);
    for (size_t i = 0; i < lb.size(); i++) lb[i].slot = in.list_b_slots[i], lb_p.push_back(&lb[i]);

    // (the node tree: nodes, their packed resource arrays, the stage descriptor slot's height bounds)
    size_t nres = 0;
    for (const auto& n : in.nodes) nres += n.resources.size();
    std::vector<::tera::Node> nodes(in.nodes.size());
    std::vector<::tera::Resource> res(nres);
    std::vector<::tera::Resource*> res_ptrs(nres);
    std::vector<std::unique_ptr<::tera::ResourceData>> datas;
    std::unordered_map<uint64_t, ::tera::Node*> node_at;
    std::unordered_map<const ::tera::Node*, uint64_t> node_guest;
    for (size_t i = 0; i < in.nodes.size(); i++) node_at[in.nodes[i].guest] = &nodes[i], node_guest[&nodes[i]] = in.nodes[i].guest;
    auto node_of = [&](uint64_t g) -> ::tera::Node* {
        const auto it = node_at.find(g);
        return it == node_at.end() ? nullptr : it->second;
    };
    char b[200];
    for (size_t i = 0, r = 0; i < in.nodes.size(); i++) {
        const auto& src = in.nodes[i];
        ::tera::Node& n = nodes[i];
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
            ::tera::Resource& t = res[r];
            res_ptrs[r++] = &t;
            t.flags = sr.flags, t.state = sr.state, t.height_lo = sr.height_lo, t.height_hi = sr.height_hi;
            if (!sr.data) continue;
            auto d = std::make_unique<::tera::ResourceData>();
            std::memset(d.get(), 0, sizeof *d);
            if (sr.bounds) {
                static_assert(sizeof d->height_image == sizeof sr.bounds_head);
                std::memcpy(&d->height_image, sr.bounds_head, sizeof sr.bounds_head);
                const uint32_t bias = d->height_image.layer_count == 0 ? d->height_image.levels[0].size : 0u;
                for (size_t k = 0; k < 16; k++)
                    d->height_image.levels[k].texels =
                        k < sr.texels.size() && !sr.texels[k].empty() ? sr.texels[k].data() + bias : nullptr;
            }
            t.data = d.get();
            datas.push_back(std::move(d));
        }
    }
    ::tera::Node* root = node_of(in.root);
    if (!root) return why = "the root node is not handed over", false;

    // (the node ids, levels and the max level again by tera::SceneNodeIds on the tree, as the engine's tscb load
    // computes them: a check of the handed-over ones, which stay in use)
    std::string ids_check;
    {
        std::vector<::tera::Node*> table(nodes.size()), sorted(nodes.size());
        auto ids_scene = std::make_unique<::tera::Scene>();
        ids_scene->root = root;
        ids_scene->node_table.setBuffer((int32_t)table.size(), table.data());
        ids_scene->list.setBuffer((int32_t)sorted.size(), sorted.data());
        ::tera::SceneNodeIds(ids_scene.get());
        for (size_t i = 0; i < nodes.size() && ids_check.empty(); i++) {
            const auto& src = in.nodes[i];
            if (nodes[i].id != src.id || (nodes[i].bits & 0xf) != (src.bits & 0xf)) {
                std::snprintf(b, sizeof b, "node 0x%llx: id %u level %u, engine id %u level %u", (unsigned long long)src.guest,
                              nodes[i].id, nodes[i].bits & 0xf, src.id, src.bits & 0xf);
                ids_check = b;
            }
            nodes[i].bits = src.bits, nodes[i].id = src.id;
        }
        if (ids_check.empty() && ids_scene->max_level != in.max_level) {
            std::snprintf(b, sizeof b, "max level %u, engine %u", ids_scene->max_level, in.max_level);
            ids_check = b;
        }
    }

    // (the residency: the current bitset in both slots, enough words past the ids for node_resident_second)
    std::vector<uint64_t> bits = in.bitset;
    bits.resize(bits.size() + 4, 0);
    auto resid = std::make_unique<::tera::Residency>();
    std::memset(resid.get(), 0, sizeof *resid);
    resid->bitsets[0] = resid->bitsets[1] = bits.data();
    resid->list_a.setView((int32_t)la_p.size(), la_p.data());
    resid->list_b.setView((int32_t)lb_p.size(), lb_p.data());
    resid->flags = in.residency_flags;

    ::tera::Scene scene{};
    scene.flags = in.scene_flags, scene.max_level = in.max_level, scene.root = root;
    scene.root_x = in.root_x, scene.root_z = in.root_z, scene.root_size = in.root_size, scene.world_scale = in.world_scale;
    scene.offset_x = in.offset_x, scene.offset_z = in.offset_z;
    scene.descriptors.setBuffer((int32_t)desc_ptrs.size(), desc_ptrs.data());

    ::tera::ViewContext ctx{};
    ctx.view = &view;
    std::memcpy(ctx.eye, in.eye, sizeof ctx.eye);
    ctx.resolution = in.resolution, ctx.record_base = in.record_base;

    // (the stage: unified layout-exact GroundStage)
    ::tera::GroundStage st{};
    std::memcpy(&st.lod_ranges, in.lod_ranges, sizeof in.lod_ranges);
    std::vector<::tera::Record> pool(in.pool_capacity);
    std::memset(pool.data(), 0, pool.size() * sizeof(::tera::Record));
    for (size_t i = 0; i < pool.size() && i < in.pool_flags.size(); i++) pool[i].flags = in.pool_flags[i];
    std::vector<::tera::Record*> list(std::max(0, in.record_capacity) + 1, nullptr);
    st.record_pool.setBuffer((int32_t)in.pool_capacity, pool.data());
    st.records = {in.record_count, in.record_capacity, list.data()};
    st.residency = resid.get();
    st.descriptor_id = in.descriptor_id;
    std::vector<uint8_t> extra_ids = in.extra_ids;
    std::vector<::tera::Descriptor*> extras(extra_ids.size() + 1, nullptr);
    st.extra_ids.setView((int32_t)extra_ids.size(), extra_ids.data());
    st.extra_descriptors.setBuffer((int32_t)extras.size(), extras.data());
    st.flags = in.stage_flags;
    std::vector<::tera::Seam> seams(in.seam_pool_capacity);
    std::vector<::tera::Seam*> sz(std::max(0, in.seam_z_capacity) + 1), sx(std::max(0, in.seam_x_capacity) + 1);
    st.seams_z = {in.seam_z_count, in.seam_z_capacity, sz.data()};
    st.seams_x = {in.seam_x_count, in.seam_x_capacity, sx.data()};
    st.seam_pool.setBuffer((int32_t)in.seam_pool_capacity, seams.data());
    // (each buffer's memory block and its pool with the CPU address the engine's had; agl keeps those fields private,
    // so the address goes to the pool's +0x100 and the pool to the block's +0x10 as bytes)
    agl::detail::MemoryPool pools[2];
    agl::GPUMemBlockBase blocks[2];
    for (int k = 0; k < 2; k++) {
        std::memcpy(&st.buffers[k], in.buffers[k], sizeof st.buffers[k]);
        st.buffers[k].vtable = nullptr;
        const uint64_t cpu = in.buffer_memory_address[k];
        const agl::detail::MemoryPool* pool = &pools[k];
        std::memcpy(reinterpret_cast<uint8_t*>(&pools[k]) + 0x100, &cpu, sizeof cpu);
        std::memcpy(reinterpret_cast<uint8_t*>(&blocks[k]) + 0x10, &pool, sizeof pool);
        st.buffers[k].memory = cpu ? &blocks[k] : nullptr;
        std::lock_guard<std::mutex> l(g_alignment_lock);
        g_alignments[&st.buffers[k]] = in.buffer_alignment[k];
    }

    // (the persistent work state (kHeapWork clear): the bucket store with its pages, the two lists, the neighbour grid
    // at +0x48, as the stage's init leaves them (empty buckets, free lists chained))
    struct Work {
        ::tera::WorkState state{};
        uint8_t pad[0x48 - sizeof(::tera::WorkState) > 0x48 ? 0 : 0x48 - sizeof(::tera::WorkState)]{};
        ::tera::NeighbourGrid grid{};
    };
    static_assert(offsetof(Work, grid) == 0x48);
    Work work{};
    ::tera::BucketStore store{};
    std::vector<::tera::Bucket> buckets(in.work_bucket_count);
    std::vector<::tera::Record*> pages((size_t)in.work_page_capacity * 128);
    std::vector<::tera::WorkItem> items[2];
    std::vector<::tera::WorkItem*> item_ptrs[2];
    std::vector<::tera::NeighbourLevel> levels;
    if (!(in.stage_flags & (uint8_t)::tera::StageFlag::kHeapWork)) {
        for (auto& bk : buckets) std::memset(&bk, 0, sizeof bk), bk.page_index = -1;
        store.pages.setBuffer((int32_t)in.work_page_capacity, pages.data());
        store.pool = &store;
        store.buckets.setBuffer((int32_t)in.work_bucket_count, buckets.data());
        work.state.buckets = &store;
        for (int k = 0; k < 2; k++) {
            const int32_t cap = std::max(0, in.work_list_capacity[k]);
            items[k].resize(cap), item_ptrs[k].resize(cap + 1);
            work.state.lists[k].setBuffer(cap, item_ptrs[k].data(), cap ? items[k].data() : nullptr);
        }
        levels.resize(16);
        std::memset(levels.data(), 0, levels.size() * sizeof(::tera::NeighbourLevel));
        work.grid.levels.setBuffer(16, levels.data());
        st.work = &work.state;
    }

    ::tera::Descriptor::SetDefault(&def);
    const uint8_t active = ::tera::GroundSelect(&st, &scene, &ctx, in.stage_index, in.frame_parity);
    ::tera::Descriptor::SetDefault(nullptr);
    {
        std::lock_guard<std::mutex> l(g_alignment_lock);
        g_alignments.erase(&st.buffers[0]), g_alignments.erase(&st.buffers[1]);
    }
    if (!active) return why = "the stage is not active (+0x468 bit 1 clear)", false;

    // (the output in the hand-over's form: guest addresses for every pointer)
    auto rec_guest = [&](const ::tera::Record* r) -> uint64_t {
        return r ? in.pool_guest + (uint64_t)(r - pool.data()) * 0x80 : 0;
    };
    auto put64 = [](uint8_t* p, uint64_t v) { std::memcpy(p, &v, 8); };
    out = sel;
    out.records.assign(st.records.size(), {});
    for (int32_t i = 0; i < st.records.size(); i++) {
        const ::tera::Record* r = st.records[i];
        auto& o = out.records[i];
        o.guest = rec_guest(r);
        std::memcpy(o.bytes, r, 0x80);
        put64(o.bytes + 0x28, r->texture.node ? node_guest[r->texture.node] : 0);
        put64(o.bytes + 0x38, r->placement.node ? node_guest[r->placement.node] : 0);
        for (int k = 0; k < 4; k++) put64(o.bytes + 0x58 + 8 * k, rec_guest(r->neighbours[k]));
    }
    auto seams_out = [&](const sead::PtrArray<::tera::Seam>& l, std::vector<SceneInputs::TerrainSelection::Seam>& v) {
        v.assign(l.size(), {});
        for (int32_t i = 0; i < l.size(); i++) {
            std::memcpy(v[i].bytes, l[i], 0x20);
            put64(v[i].bytes + 0x08, rec_guest(l[i]->record));
            put64(v[i].bytes + 0x10, rec_guest(l[i]->neighbour));
        }
    };
    seams_out(st.seams_z, out.seams_z);
    seams_out(st.seams_x, out.seams_x);
    std::memcpy(out.post, reinterpret_cast<const uint8_t*>(&st) + 0x230, sizeof out.post);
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
    if (!ids_check.empty()) check = "node ids: " + ids_check + "; " + check;
    return true;
}

}  // namespace hr
