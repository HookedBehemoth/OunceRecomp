// The pass draw queues on their port: queue_jobs_port.h.
#include "queue_jobs_port.h"

#include <cstdio>
#include <cstring>
#include <deque>
#include <map>
#include <string>
#include <vector>

#include "cull_shapes_port.h"
#include "port/render/draw_queue_build.h"
#include "port/render/pass_jobs.h"
#include "port/render/pass_setup.h"
#include "port/shadow/types.h"

namespace hr::port::render {
// (draw_queue_build.h's hooks. f_80279140, the layer's setup: its writes (L+0x35d8 / +0x35e0, the view set records'
// f_8027bab0, f_802792a0 on L+0x3310) are none of the fields the build reads; f_80074b60 the views' update after it; the
// wait: one thread, the masks are full in the first pass)
void hook_layer_queue_setup(QueueLayer&) {}
void hook_layer_views_update(QueueLayer&, uint32_t) {}
void hook_queue_wait() {}
}  // namespace hr::port::render

namespace hr {
namespace {

namespace pr = port::render;

struct Missing {
    std::string what;
};

template <typename T> T need(const GuestObjects& go, uint64_t a, const char* what) {
    T v{};
    if (!a || !go.read(a, &v, sizeof v, GuestTag::kQueueObj)) throw Missing{what};   // (as draw_queues_build's entry saw them)
    return v;
}

}  // namespace

/// One f_80553cd0 call's inputs (render/pass_setup_types.h), decoded as hr/port/tests/pass_setup/host.cpp does
struct PassInputs {
    port::shadow::ShadowSettings ss;
    std::vector<port::shadow::SunShadowPass> shadows;
    port::shadow::ShadowModule a;
    pr::RenderSettings rs;
    pr::DeferredSettings ds;
    pr::ProbeSettings ps;
    pr::ToneGate tg;
    std::deque<pr::ChannelObject> channels;
    std::deque<pr::TargetFormat> formats;
    std::vector<pr::PassConfigEntry> entries;
    pr::PassConfig cf;
    std::vector<pr::ShadingRecord> records;
    pr::ShadingSet shs;
    pr::ReflectionTarget rt;
    pr::ProbeSet probes;
    std::vector<port::shadow::CascadePassKey> probe_keys;
    std::vector<pr::ProbeEntry> probe_entries;
    std::vector<int32_t> probe_list;
    pr::PassPipeline l;
    port::shadow::ViewElement e;
    pr::PassKeyImage img;
    uint32_t format_table[0x40] = {};
    port::shadow::CascadePassKey residue;
    uint64_t guest_L = 0, guest_E = 0;   // (the call's L and E)
    uint64_t guest_X = 0, guest_probe_keys = 0;   // (the probe set [L+0x30f0] and its keys [X+0x250])
    uint64_t mask_functions[2] = {};     // (record tag 70's [g_84cb5da8], [g_84ca9d48])
};

struct QueuePortFrame {
    pr::QueueManager m;
    std::vector<pr::QueueLayer*> layer_ptrs;
    std::deque<pr::QueueLayer> layers;
    std::deque<pr::LayerConfig> configs;
    std::deque<std::vector<pr::QueueView>> views;
    std::deque<std::vector<pr::ShapeListRecord*>> records;
    std::deque<std::vector<pr::ViewQueue*>> lists;
    std::deque<std::vector<pr::MaterialGroup*>> group_lists;
    std::deque<std::vector<pr::MaterialGroup>> group_entries;
    std::deque<std::vector<pr::JobEntry>> job_entries;
    std::deque<std::vector<pr::JobEntry*>> job_pointers;
    std::map<uint64_t, pr::ViewQueue*> queue_of;   // (a guest queue V+0x1d8+0x100q -> its host copy)
    std::deque<pr::ViewQueue> pre_queues;          // (the queues listed before the entry, and their records and items)
    std::deque<pr::ShapeListRecord> pre_records;
    std::deque<pr::ShapeListItem> pre_items;
    std::map<uint64_t, pr::ShapeListItem*> pre_item_of;
    std::map<const gsys::ShapeListItem*, pr::ShapeListItem*> gsys_to_port_item;
    std::map<const pr::ShapeListItem*, const gsys::ShapeListItem*> port_to_gsys_item;
    std::map<uint64_t, pr::QueueLayer*> layer_of;  // (a guest layer L -> its host copy)
    std::vector<QueuePortJob> jobs;                // (the jobs the cuts listed, in job_next's order)
    std::deque<PassInputs> passes;          // (the view pass setups' inputs and their view elements)
};

namespace {
std::vector<std::unique_ptr<QueuePortFrame>> g_frames;
}

std::vector<const pr::QueueManager*> queue_port_managers() {
    std::vector<const pr::QueueManager*> out;
    for (const auto& f : g_frames) out.push_back(&f->m);
    return out;
}

const gsys::ShapeListItem* queue_port_gsys_item(const pr::ShapeListItem* item) {
    for (const auto& f : g_frames) {
        if (const auto it = f->port_to_gsys_item.find(item); it != f->port_to_gsys_item.end()) return it->second;
    }
    return nullptr;
}

namespace {
/// One manager M's build (its first entry at the present)
bool build_one(const GuestObjects& go, uint64_t M, uint64_t tls) {
    auto F = std::make_unique<QueuePortFrame>();
    size_t mapped = 0, unmapped = 0, nonzero_counters = 0;
    std::map<std::string, size_t> left;
    try {
        pr::QueueManager& m = F->m;
        m.layer_count = need<int32_t>(go, M + 0x30, "the manager M +0x30");
        m.setup_started = need<uint32_t>(go, M + 0x20c, "the manager M +0x20c");
        m.setup_done = need<uint32_t>(go, M + 0x210, "the manager M +0x210");
        m.views_done = need<uint32_t>(go, M + 0x218, "the manager M +0x218");
        const uint64_t LA = need<uint64_t>(go, M + 0x38, "the manager M +0x38");
        if (m.layer_count < 0 || m.layer_count > 32) throw Missing{"a layer count in 0..32"};
        for (int32_t i = 0; i < m.layer_count; i++) {
            const uint64_t L = need<uint64_t>(go, LA + 8ull * i, "the layers [M+0x38]");
            pr::QueueLayer& l = F->layers.emplace_back();
            F->layer_ptrs.push_back(&l);
            F->layer_of[L] = &l;
            auto w32 = [&](uint64_t off) { return need<uint32_t>(go, L + off, "a layer's ranges +0x3200 / +0x3b00"); };
            auto w8 = [&](uint64_t off) { return need<uint8_t>(go, L + off, "a layer's ranges +0x3200 / +0x3b00"); };
            l.unk_3200 = w32(0x3200);
            pr::LayerConfig& c = F->configs.emplace_back();
            const uint64_t C = need<uint64_t>(go, L + 0x3270, "a layer's ranges +0x3200");
            c.flags = need<uint32_t>(go, need<uint64_t>(go, C + 0x1b70, "a layer's config holder [L+0x3270] +0x1b70") + 0x18, "a layer's config [[L+0x3270]+0x1b70]");
            l.config = &c;
            l.view_limit = w32(0x3278);
            l.view_count = w8(0x32a2);
            for (int q = 0; q < pr::ShapeQueue::kCount; q++) l.sort_modes[q] = w8(0x32a6 + q);
            l.list_count = (int32_t)w32(0x32b0), l.list_capacity = (int32_t)w32(0x32b4);
            l.view_claims = (int32_t)w32(0x32e0), l.views_done = (int32_t)w32(0x32e4);
            l.queue_claims = (int32_t)w32(0x32e8), l.queues_done = (int32_t)w32(0x32ec);
            nonzero_counters += l.list_count || l.view_claims || l.views_done || l.queue_claims || l.queues_done;
            l.list = F->lists.emplace_back(std::max<int32_t>(l.list_capacity, 0) + 64).data();
            // (the job list: config from the hand-over, the counters as captured, the arrays hr's)
            pr::JobList& j = l.jobs;
            j.unk_3b15 = w8(0x3b15), j.unk_3b19 = w8(0x3b19);
            j.job_list = need<uint64_t>(go, L + 0x3c08, "a layer's ranges +0x3b00");
            j.entry_limit = w32(0x3c10), j.entry_counter = w32(0x3c20);
            j.pointer_counter = (int32_t)w32(0x3c28), j.pointer_limit = (int32_t)w32(0x3c2c);
            j.records_per_job = w32(0x3c38), j.max_jobs = (int32_t)w32(0x3c3c), j.run_counter = (int32_t)w32(0x3c84);
            nonzero_counters += j.entry_counter || j.pointer_counter || j.run_counter;
            j.entries = F->job_entries.emplace_back(std::max<uint32_t>(j.entry_limit, 1u)).data();
            j.pointers = F->job_pointers.emplace_back(std::max<int32_t>(j.pointer_limit, 1)).data();
            // (the views)
            const uint64_t VA = need<uint64_t>(go, L + 0x3280, "a layer's ranges +0x3200");
            std::vector<pr::QueueView>& vs = F->views.emplace_back(std::max<uint32_t>(l.view_limit, 1u));
            l.views = vs.data();
            for (uint32_t v = 0; v < l.view_limit; v++) {
                const uint64_t V = VA + 0x830ull * v;
                pr::QueueView& x = vs[v];
                x.index = need<uint16_t>(go, V, "a layer's views [L+0x3280] 0x830 each");
                x.flags = need<uint8_t>(go, V + 0x810, "a layer's views [L+0x3280] 0x830 each");
                for (int q = 0; q < pr::ShapeQueue::kCount; q++) {
                    const uint64_t Q = V + 0x1d8 + 0x100ull * q;
                    pr::ViewQueue& y = x.queues[q];
                    F->queue_of[Q] = &y;
                    y.flags = need<uint8_t>(go, Q + 0x8, "a view's queues"), y.item_bit = need<uint8_t>(go, Q + 0x9, "a view's queues");
                    y.sort_mode = need<int32_t>(go, Q + 0xc, "a view's queues");
                    y.required_mask = need<uint32_t>(go, Q + 0x10, "a view's queues"), y.present_mask = need<uint32_t>(go, Q + 0x14, "a view's queues");
                    y.item_bits = need<uint32_t>(go, Q + 0x18, "a view's queues");
                    y.capacity = need<int32_t>(go, Q + 0x28, "a view's queues");
                    const int32_t n = need<int32_t>(go, Q + 0x2c, "a view's queues");
                    std::vector<pr::ShapeListRecord*>& rs = F->records.emplace_back();
                    auto wrap_gsys_rec = [&](const gsys::ShapeListRecord& src) -> pr::ShapeListRecord* {
                        pr::ShapeListRecord& dst = F->pre_records.emplace_back();
                        dst.sort_key = src.sortKey;
                        dst.mask = src.mask;
                        dst.sub_index = src.subIndex;
                        dst.state = src.state;
                        if (src.pItem) {
                            auto [ii, fresh] = F->gsys_to_port_item.emplace(src.pItem, nullptr);
                            if (fresh) {
                                pr::ShapeListItem& it = F->pre_items.emplace_back();
                                it.unk_10 = src.pItem->unk10;
                                it.flags = src.pItem->flags;
                                it.unk_28 = src.pItem->unk28;
                                ii->second = &it;
                                F->port_to_gsys_item[&it] = src.pItem;
                            }
                            dst.item = ii->second;
                        }
                        return &dst;
                    };
                    if (n > 0) {
                        const uint64_t RA = need<uint64_t>(go, Q + 0x20, "a view's queues");
                        rs.reserve(n);
                        for (int32_t k = 0; k < n; k++) {
                            const uint64_t r = need<uint64_t>(go, RA + 8ull * k, "a queue's record pointers [Q+0x20] 8 x count");
                            if (const gsys::ShapeListRecord* h = cull_port_record(r)) rs.push_back(wrap_gsys_rec(*h)), mapped++;
                            else unmapped++;
                        }
                    }
                    y.records = rs.data(), y.record_count = (int32_t)rs.size();
                }
            }
            for (uint32_t v = 0; v < l.view_limit; v++) {   // (the material groups: their queues among the views')
                const uint64_t G = VA + 0x830ull * v + 0x7d8;
                pr::MaterialGroups& g = vs[v].groups;
                auto queue = [&](uint64_t off) -> pr::ViewQueue* {
                    const uint64_t q = need<uint64_t>(go, G + off, "a view's material groups +0x7d8");
                    const auto it = F->queue_of.find(q);
                    if (it == F->queue_of.end()) throw Missing{"a material group queue outside the layer's views"};
                    return it->second;
                };
                g.first = queue(0x8), g.second = queue(0x10);
                g.count = need<int32_t>(go, G + 0x18, "a view's material groups +0x7d8");
                g.capacity = need<int32_t>(go, G + 0x1c, "a view's material groups +0x7d8");
                g.entry_limit = need<uint32_t>(go, G + 0x28, "a view's material groups +0x7d8");
                g.list = F->group_lists.emplace_back(std::max<int32_t>(g.capacity, 1)).data();
                g.entries = F->group_entries.emplace_back(std::max<uint32_t>(g.entry_limit, 1u)).data();
            }
        }
        m.layers = F->layer_ptrs.data();
        // (the queues listed before the entry (L+0x32b0 not 0): other systems' queues, listed by f_80074b60 /
        // dynres_update / dynres_ratio_listener (0x800751c0 / 0x8007c738 / 0x80077348); the build finishes and sorts them
        // too. Host copies: the queue words, its records and their items' +0x10 / +0x1e / +0x28 as at the entry)
        size_t pre_queues = 0, pre_records = 0;
        for (int32_t i = 0; i < m.layer_count; i++) {
            pr::QueueLayer& l = F->layers[i];
            const uint64_t L = need<uint64_t>(go, LA + 8ull * i, "the layers [M+0x38]");
            const uint64_t LL = need<uint64_t>(go, L + 0x32b8, "a layer's ranges +0x3200");
            for (int32_t k = 0; k < std::min(l.list_count, l.list_capacity); k++) {
                const uint64_t q = need<uint64_t>(go, LL + 8ull * k, "a layer's queue list [L+0x32b8] 8 x capacity");
                if (const auto it = F->queue_of.find(q); it != F->queue_of.end()) {
                    l.list[k] = it->second;
                    continue;
                }
                pr::ViewQueue& y = F->pre_queues.emplace_back();
                F->queue_of[q] = &y;
                std::fprintf(stderr, "hr: draw queues port at present %lld: layer %d lists queue %#llx before the build (%d records)\n", go.present, i,
                             (unsigned long long)q, need<int32_t>(go, q + 0x2c, "a queue listed before the entry (0x30)"));
                const char* what = "a queue listed before the entry (0x30)";
                y.flags = need<uint8_t>(go, q + 0x8, what), y.item_bit = need<uint8_t>(go, q + 0x9, what);
                y.sort_mode = need<int32_t>(go, q + 0xc, what);
                y.required_mask = need<uint32_t>(go, q + 0x10, what), y.present_mask = need<uint32_t>(go, q + 0x14, what);
                y.item_bits = need<uint32_t>(go, q + 0x18, what), y.capacity = need<int32_t>(go, q + 0x28, what);
                const int32_t n = need<int32_t>(go, q + 0x2c, what);
                std::vector<pr::ShapeListRecord*>& rs = F->records.emplace_back();
                if (const std::vector<gsys::ShapeListRecord>* cube = cull_port_cube_queue(q)) {
                    // (a cube key list (the probe set's queue): region E1's records on the port, with E2's items)
                    for (const gsys::ShapeListRecord& c : *cube) {
                        pr::ShapeListRecord& dst = F->pre_records.emplace_back();
                        dst.sort_key = c.sortKey, dst.mask = c.mask, dst.sub_index = c.subIndex, dst.state = c.state;
                        if (c.pItem) {
                            auto [ii, fresh] = F->gsys_to_port_item.emplace(c.pItem, nullptr);
                            if (fresh) {
                                pr::ShapeListItem& it = F->pre_items.emplace_back();
                                it.unk_10 = c.pItem->unk10, it.flags = c.pItem->flags, it.unk_28 = c.pItem->unk28;
                                ii->second = &it;
                                F->port_to_gsys_item[&it] = c.pItem;
                            }
                            dst.item = ii->second;
                        }
                        rs.push_back(&dst);
                    }
                    std::fprintf(stderr, "hr: draw queues port at present %lld: queue %#llx: region E1's %zu records on the port (the engine's %d)\n",
                                 go.present, (unsigned long long)q, cube->size(), n);
                    pre_records += cube->size();
                } else if (n > 0) {
                    const uint64_t RA = need<uint64_t>(go, q + 0x20, what);
                    for (int32_t j = 0; j < n; j++) {
                        const uint64_t r = need<uint64_t>(go, RA + 8ull * j, "a listed queue's record pointers (8 x count)");
                        pr::ShapeListRecord& x = F->pre_records.emplace_back();
                        const char* rw = "a listed queue's record (0x18)";
                        x.sort_key = need<uint64_t>(go, r, rw), x.mask = need<uint32_t>(go, r + 8, rw);
                        x.sub_index = need<uint16_t>(go, r + 0xc, rw), x.state = need<uint16_t>(go, r + 0xe, rw);
                        const uint64_t I = need<uint64_t>(go, r + 0x10, rw);
                        auto [ii, fresh] = F->pre_item_of.emplace(I, nullptr);
                        if (fresh) {
                            pr::ShapeListItem& it = F->pre_items.emplace_back();
                            const char* iw = "a listed queue record's item (0x30)";
                            it.unk_10 = need<uint32_t>(go, I + 0x10, iw), it.flags = need<uint16_t>(go, I + 0x1e, iw);
                            it.unk_28 = need<uint32_t>(go, I + 0x28, iw);
                            ii->second = &it;
                        }
                        x.item = ii->second;
                        rs.push_back(&x);
                        pre_records++;
                    }
                }
                y.records = rs.data(), y.record_count = (int32_t)rs.size();
                l.list[k] = &y;
                pre_queues++;
            }
        }
        if (pre_queues)
            std::fprintf(stderr, "hr: draw queues port at present %lld: manager %#llx: %zu queues (%zu records) listed before the build, taken as handed over\n",
                         go.present, (unsigned long long)M, pre_queues, pre_records);
        // (the hand-over's layer words: a list that would outgrow its capacity is the engine's unmodelled case)
        std::string words;
        bool over = false;
        for (int32_t i = 0; i < m.layer_count; i++) {
            const pr::QueueLayer& l = *m.layers[i];
            int32_t listed = l.list_count;
            for (uint32_t v = 0; v < l.view_count; v++)
                for (const pr::ViewQueue& q : l.views[v < l.view_limit ? v : 0].queues) listed += q.record_count >= 1;
            over |= listed > l.list_capacity;
            char b[160];
            std::snprintf(b, sizeof b, " [%d: views %u/%u, list %d cap %d (%d to list), claims %d %d %d %d, masks %#x %#x %#x]", i, l.view_count,
                          l.view_limit, l.list_count, l.list_capacity, listed, l.view_claims, l.views_done, l.queue_claims, l.queues_done,
                          m.setup_started, m.setup_done, m.views_done);
            words += b;
        }
        std::fprintf(stderr, "hr: draw queues port at present %lld: manager %#llx: the hand-over's layers:%s\n", go.present, (unsigned long long)M, words.c_str());
        if (over) throw Missing{"a layer list capacity the queues fit in (the engine would list past it)"};
        pr::draw_queues_build(m, (uint32_t)tls);
    } catch (const Missing& e) {
        std::fprintf(stderr, "hr: draw queues port at present %lld: manager %#llx not run: not handed over: %s\n", go.present, (unsigned long long)M, e.what.c_str());
        return false;
    }
    std::string per;
    for (int32_t i = 0; i < F->m.layer_count; i++) {
        const pr::QueueLayer& l = *F->m.layers[i];
        size_t n = 0;
        for (int32_t k = 0; k < std::min(l.list_count, l.list_capacity); k++) n += l.list[k]->record_count;
        per += " " + std::to_string(i) + ":" + std::to_string(l.view_count) + "v/" + std::to_string(l.list_count) + "q/" + std::to_string(n) + "r";
    }
    std::fprintf(stderr,
                 "hr: draw queues port at present %lld: manager %#llx: draw_queues_build run on %d layers (views / listed queues / records:%s); "
                 "%zu records the port's, %zu of the engine's lists not written by the port (their models not run: left out); "
                 "%zu layers with counters not zero at the hand-over\n",
                 go.present, (unsigned long long)M, F->m.layer_count, per.c_str(), mapped, unmapped, nonzero_counters);
    g_frames.push_back(std::move(F));
    return true;
}
}  // namespace

std::vector<QueuePortJob> queue_port_jobs() {
    std::vector<QueuePortJob> out;
    for (const auto& f : g_frames) out.insert(out.end(), f->jobs.begin(), f->jobs.end());
    return out;
}

namespace {
namespace sh = port::shadow;

template <typename T> T vp(const GuestObjects& go, uint64_t a, const char* what) {
    T v{};
    if (!a || !go.read(a, &v, sizeof v, GuestTag::kViewPassesObj)) throw Missing{what};   // (as f_80553cd0's call saw them)
    return v;
}
void vp_bytes(const GuestObjects& go, uint64_t a, void* out, size_t n, const char* what) {
    if (!a || !go.read(a, out, n, GuestTag::kViewPassesObj)) throw Missing{what};
}

std::map<const sh::ViewElement*, bool> g_emitter_answer;   // (f_83613830 (E, 0x13) as the game answered it)

bool vfx_view_has_emitters(const sh::ViewElement& e, uint32_t) {
    const auto it = g_emitter_answer.find(&e);
    if (it == g_emitter_answer.end()) throw Missing{"f_83613830 (E, 0x13)'s answer (record tag 72)"};
    return it->second;
}
size_t g_listener_events = 0;
void listener_event(const pr::PassPipeline&, sh::ViewElement&, uint32_t) { g_listener_events++; }   // (none modelled)
}  // namespace

namespace {
void load_queue(const GuestObjects& go, pr::ViewQueue& q, uint64_t a) {
    const char* w = "a queue (0x30)";
    q.required_mask = vp<uint32_t>(go, a + 0x10, w), q.present_mask = vp<uint32_t>(go, a + 0x14, w);
    q.registered_mask = vp<uint32_t>(go, a + 0x1c, w), q.record_count = vp<int32_t>(go, a + 0x2c, w);
}

void decode_pass_inputs(const GuestObjects& go, PassInputs& p, pr::QueueLayer& layer, uint64_t L, uint64_t E) {
    // the shadow module (L+0xae0)
    const uint64_t SS = vp<uint64_t>(go, L + 0xae8, "L+0xae0 0xe30");
    const char* sw = "the shadow settings [L+0xae8] 0x1a40";
    p.ss.unk_4e0 = vp<uint8_t>(go, SS + 0x4e0, sw), p.ss.create_depth_shadow = vp<uint8_t>(go, SS + 0xa40, sw);
    p.ss.unk_19f8 = vp<uint8_t>(go, SS + 0x19f8, sw), p.ss.unk_520 = vp<uint8_t>(go, SS + 0x520, sw);
    const uint32_t nsh = vp<uint32_t>(go, L + 0xd58, "L+0xae0 0xe30");
    p.shadows.resize(std::max<uint32_t>(nsh, 1));
    for (uint32_t i = 0; i < nsh; i++) {
        const uint64_t F = vp<uint64_t>(go, L + 0xd60, "L+0xae0 0xe30") + 0x15d0ull * i;
        const char* fw = "a sun shadow [L+0xd60] (0x490)";
        p.shadows[i].cascade_count = vp<int32_t>(go, F + 0x250, fw);
        p.shadows[i].map_width = vp<int32_t>(go, F + 0x408, fw), p.shadows[i].map_height = vp<int32_t>(go, F + 0x428, fw);
        p.shadows[i].unk_488 = vp<uint8_t>(go, F + 0x488, fw);
    }
    const char* aw = "L+0xae0 0xe30";
    p.a.settings = &p.ss;
    p.a.flags = vp<uint16_t>(go, L + 0xd14, aw), p.a.shadow_count = nsh, p.a.shadows = p.shadows.data();
    p.a.view_enable = vp<uint32_t>(go, L + 0xe40, aw), p.a.override_on = vp<uint8_t>(go, L + 0xe50, aw);
    p.a.override_shadow = vp<int8_t>(go, L + 0xe51, aw), p.a.override_view = vp<int8_t>(go, L + 0xe52, aw);
    p.a.unk_e08 = vp<uint32_t>(go, L + 0x18e8, aw), p.a.unk_e14 = vp<int32_t>(go, L + 0x18f4, aw);
    p.a.unk_e2c = vp<uint8_t>(go, L + 0x190c, aw);
    // the settings
    const uint64_t S = vp<uint64_t>(go, L + 0x168, "L+0x140 0x30");
    const char* rw = "the render settings [L+0x168] 0x1590";
    p.rs.unk_5a0 = vp<uint8_t>(go, S + 0x5a0, rw), p.rs.unk_720 = vp<uint8_t>(go, S + 0x720, rw);
    p.rs.unk_760 = vp<uint8_t>(go, S + 0x760, rw), p.rs.unk_780 = vp<uint8_t>(go, S + 0x780, rw);
    p.rs.unk_7c0 = vp<uint8_t>(go, S + 0x7c0, rw), p.rs.unk_7e0 = vp<uint8_t>(go, S + 0x7e0, rw);
    p.rs.unk_800 = vp<uint8_t>(go, S + 0x800, rw), p.rs.unk_1588 = vp<uint8_t>(go, S + 0x1588, rw);
    const uint64_t D = vp<uint64_t>(go, L + 0x1b60, "L+0x1b60 0x18");
    const char* dw = "the deferred settings [L+0x1b60] 0x1190";
    p.ds.unk_580 = vp<uint8_t>(go, D + 0x580, dw), p.ds.unk_5c0 = vp<uint8_t>(go, D + 0x5c0, dw);
    p.ds.unk_6e0 = vp<uint8_t>(go, D + 0x6e0, dw), p.ds.unk_700 = vp<uint8_t>(go, D + 0x700, dw);
    p.ds.unk_740 = vp<uint8_t>(go, D + 0x740, dw), p.ds.unk_9a0 = vp<uint8_t>(go, D + 0x9a0, dw);
    p.ds.unk_9c0 = vp<uint8_t>(go, D + 0x9c0, dw), p.ds.unk_1188 = vp<uint8_t>(go, D + 0x1188, dw);
    const uint64_t PS = vp<uint64_t>(go, L + 0x2f08, "L+0x2ed0 0x40");
    p.ps.unk_540 = vp<uint8_t>(go, PS + 0x540, "the probe settings [L+0x2f08] 0x570");
    p.ps.unk_560 = vp<uint8_t>(go, PS + 0x560, "the probe settings [L+0x2f08] 0x570");
    const uint64_t TG = vp<uint64_t>(go, L + 0x2050, "L+0x2050 8");
    p.tg.on = vp<uint8_t>(go, TG, "the tone gate [L+0x2050] 8"), p.tg.view_mask = vp<uint32_t>(go, TG + 4, "the tone gate [L+0x2050] 8");
    // the pass configuration
    std::map<uint64_t, pr::ChannelObject*> chan;
    auto channel = [&](uint64_t v) -> const pr::ChannelObject* {
        if (!v) return nullptr;
        auto [it, fresh] = chan.emplace(v, nullptr);
        if (fresh) {
            it->second = &p.channels.emplace_back();
            it->second->unk_c0 = vp<uint8_t>(go, v + 0xc0, "a channel object (0xc8)");
        }
        return it->second;
    };
    std::map<uint64_t, pr::TargetFormat*> fmt;
    auto format = [&](uint64_t X) -> const pr::TargetFormat* {
        auto [it, fresh] = fmt.emplace(X, nullptr);
        if (!fresh) return it->second;
        pr::TargetFormat& f = p.formats.emplace_back();
        it->second = &f;
        const char* fw = "a target format [N+0x5338] (0x15c0)";
        f.flags_510 = vp<uint32_t>(go, X + 0x510, fw), f.flags_aa8 = vp<uint32_t>(go, X + 0xaa8, fw);
        f.value_b40 = vp<uint32_t>(go, X + 0xb40, fw), f.slot_c60 = vp<int8_t>(go, X + 0xc60, fw);
        f.value_c68 = vp<uint32_t>(go, X + 0xc68, fw), f.slot_d88 = vp<int8_t>(go, X + 0xd88, fw);
        f.value_d90 = vp<uint32_t>(go, X + 0xd90, fw), f.slot_eb0 = vp<int8_t>(go, X + 0xeb0, fw);
        f.slot_fd8 = vp<int8_t>(go, X + 0xfd8, fw);
        f.value_fe0 = vp<uint32_t>(go, X + 0xfe0, fw), f.slot_1100 = vp<int8_t>(go, X + 0x1100, fw);
        f.unk_15a8 = vp<uint64_t>(go, X + 0x15a8, fw), f.unk_15b0 = vp<uint32_t>(go, X + 0x15b0, fw);
        f.unk_15b4 = vp<uint64_t>(go, X + 0x15b4, fw), f.unk_15bc = vp<uint32_t>(go, X + 0x15bc, fw);
        return &f;
    };
    const uint64_t C = vp<uint64_t>(go, L + 0x1b70, "L+0x1b60 0x18");
    const char* cw = "the pass configuration [L+0x1b70] 0x48";
    p.cf.entry_count = vp<uint32_t>(go, C + 8, cw);
    p.entries.resize(std::max<uint32_t>(p.cf.entry_count, 1));
    const uint64_t N0 = vp<uint64_t>(go, C + 0x10, cw);
    for (uint32_t i = 0; i < p.cf.entry_count; i++) {
        const uint64_t N = N0 + 0x53d8ull * i;
        pr::PassConfigEntry& n = p.entries[i];
        const char* nw = "a pass configuration entry (0x53d8)";
        n.flags = vp<uint32_t>(go, N, nw), n.flags_6 = vp<uint8_t>(go, N + 6, nw), n.unk_1c8 = vp<uint32_t>(go, N + 0x1c8, nw);
        vp_bytes(go, N + 0x20, n.viewport_20, 16, nw), vp_bytes(go, N + 0x30, n.depth_30, 12, nw);
        vp_bytes(go, N + 0x50, n.scissor_50, 16, nw), vp_bytes(go, N + 0x3a10, n.scissor, 16, nw);
        vp_bytes(go, N + 0x3e80, n.viewport, 16, nw), vp_bytes(go, N + 0x3e90, n.depth, 12, nw);
        vp_bytes(go, N + 0x3eb0, n.scissor_b, 16, nw), vp_bytes(go, N + 0x4320, n.viewport_b, 16, nw);
        vp_bytes(go, N + 0x4330, n.depth_b, 12, nw), vp_bytes(go, N + 0x4350, n.scissor_c, 16, nw);
        vp_bytes(go, N + 0x47c0, n.viewport_c, 16, nw), vp_bytes(go, N + 0x47d0, n.depth_c, 12, nw);
        for (int j = 0; j < 9; j++) {
            n.channels_60[j] = channel(vp<uint64_t>(go, N + 0x60 + 8 * j, nw));
            n.channels[j] = channel(vp<uint64_t>(go, N + 0x3a20 + 8 * j, nw));
        }
        n.format = format(vp<uint64_t>(go, N + 0x5338, nw));
    }
    p.cf.entries = p.entries.data();
    p.cf.flags = vp<uint32_t>(go, C + 0x18, cw);
    p.cf.unk_20 = vp<uint32_t>(go, C + 0x20, cw), p.cf.unk_24 = vp<uint32_t>(go, C + 0x24, cw);
    p.cf.unk_30 = vp<uint32_t>(go, C + 0x30, cw), p.cf.unk_3c = vp<uint32_t>(go, C + 0x3c, cw);
    p.cf.unk_44 = vp<uint32_t>(go, C + 0x44, cw);
    // the shading set, the reflection
    const uint64_t SH = vp<uint64_t>(go, L + 0x2ed8, "L+0x2ed0 0x40");
    if (SH) {
        const char* hw = "the shading set [L+0x2ed8] 0x20";
        p.shs.flags_8 = vp<uint8_t>(go, SH + 8, hw), p.shs.record_count = vp<uint32_t>(go, SH + 0x10, hw);
        p.records.resize(std::max<uint32_t>(p.shs.record_count, 1));
        for (uint32_t i = 0; i < p.shs.record_count; i++) {
            const uint64_t R = vp<uint64_t>(go, SH + 0x18, hw) + 0xec8ull * i;
            vp_bytes(go, R + 2, p.records[i].bytes_02, 10, "a shading record (0xec8)");
            p.records[i].unk_294 = vp<uint32_t>(go, R + 0x294, "a shading record (0xec8)");
        }
        p.shs.records = p.records.data();
    }
    const uint64_t RT = vp<uint64_t>(go, L + 0x30f8, "L+0x30f0 0x10");
    if (RT) {
        const char* tw = "the reflection target [L+0x30f8] 0x340";
        p.rt.format_index = vp<int32_t>(go, RT + 0x2e8, tw);
        p.rt.scale_x = vp<uint32_t>(go, RT + 0x330, tw), p.rt.scale_y = vp<uint32_t>(go, RT + 0x334, tw);
    }
    // the probe set
    const uint64_t X = vp<uint64_t>(go, L + 0x30f0, "L+0x30f0 0x10");
    if (X) {
        pr::ProbeSet& x = p.probes;
        load_queue(go, x.queues[0], X + 0x48), load_queue(go, x.queues[1], X + 0x148);
        const char* xw = "the probe set [L+0x30f0] 0xf18";
        x.key_limit = vp<uint32_t>(go, X + 0x248, xw);
        p.probe_keys.resize(std::max<uint32_t>(x.key_limit, 1));
        if (x.key_limit) vp_bytes(go, vp<uint64_t>(go, X + 0x250, xw), p.probe_keys.data(), 0xc0ull * x.key_limit, "the probe keys (0xc0 x key_limit)");
        x.keys = p.probe_keys.data();
        x.pass = reinterpret_cast<const void*>(X + 0x258);   // (its identity only)
        x.entry_count = vp<int32_t>(go, X + 0xee8, xw);
        p.probe_entries.resize(std::max<int32_t>(x.entry_count, 1));
        for (int32_t j = 0; j < x.entry_count; j++) {
            const uint64_t P = vp<uint64_t>(go, X + 0xef0, xw) + 0x1c0ull * j;
            p.probe_entries[j].unk_160 = vp<uint64_t>(go, P + 0x160, "a probe entry (0x1c0)");
            p.probe_entries[j].first = vp<int8_t>(go, P + 0x1b8, "a probe entry (0x1c0)");
            p.probe_entries[j].last = vp<int8_t>(go, P + 0x1b9, "a probe entry (0x1c0)");
        }
        x.entries = p.probe_entries.data();
        x.list_limit = vp<uint32_t>(go, X + 0xf00, xw);
        p.probe_list.resize(std::max<uint32_t>(x.list_limit, 1));
        if (x.list_limit) vp_bytes(go, vp<uint64_t>(go, X + 0xf08, xw), p.probe_list.data(), 4ull * x.list_limit, "the probe list (4 x list_limit)");
        x.list = p.probe_list.data();
        x.list_count = vp<int32_t>(go, X + 0xf10, xw);
    }
    // the pipeline: the layer is the build's (its views' queues and job list)
    pr::PassPipeline& l = p.l;
    l.layer = &layer;
    vp_bytes(go, L + 0x140, l.pass_enable, sh::kPassEntries, "L+0x140 0x30");
    l.settings = &p.rs, l.shadow = &p.a, l.deferred = &p.ds, l.config = &p.cf, l.tone_gate = &p.tg;
    const char* lw = "L+0x27c0 0x240 / +0x2ed0 0x40 / +0x3b00 0x200";
    l.unk_27c0 = vp<uint8_t>(go, L + 0x27c0, lw), l.unk_29f8 = vp<uint32_t>(go, L + 0x29f8, lw);
    l.unk_2ed0 = vp<uint64_t>(go, L + 0x2ed0, lw);
    l.shading = SH ? &p.shs : nullptr;
    l.unk_2ee1 = vp<uint8_t>(go, L + 0x2ee1, lw), l.unk_2ee8 = vp<int32_t>(go, L + 0x2ee8, lw);
    l.unk_2ef9 = vp<uint8_t>(go, L + 0x2ef9, lw);
    l.probe_settings = &p.ps;
    l.probes = X ? &p.probes : nullptr;
    l.reflection = RT ? &p.rt : nullptr;
    l.unk_3b24 = vp<uint32_t>(go, L + 0x3b24, lw), l.listener = vp<uint64_t>(go, L + 0x3b60, lw);
    // the view
    sh::ViewElement& e = p.e;
    e.view_slot = vp<uint8_t>(go, E + 8, "E 0x10");
    e.unk_54d8 = vp<uint32_t>(go, E + 0x54d8, "E+0x54d8 8"), e.unk_54dc = vp<uint16_t>(go, E + 0x54dc, "E+0x54d8 8");
    e.queue_set = vp<int8_t>(go, E + 0x54df, "E+0x54d8 8");
    for (int i = 0; i < sh::kPassEntries; i++) {
        const uint64_t P = E + 0x3828 + 0xd0ull * i;
        e.passes[i].flags = vp<uint8_t>(go, P, "E+0x3828 0xd0 x 0x23");
        vp_bytes(go, P + 8, &e.passes[i].key, 0xc0, "E+0x3828 0xd0 x 0x23");
        e.passes[i].out = vp<uint32_t>(go, P + 0xc8, "E+0x3828 0xd0 x 0x23");
    }
    // the view's queue set: the registered masks as at the call (the build does not write them)
    const uint32_t set = layer.view_limit > (uint32_t)(int32_t)e.queue_set ? (uint32_t)(int32_t)e.queue_set : 0u;
    const uint64_t V = need<uint64_t>(go, L + 0x3280, "a layer's ranges +0x3200") + 0x830ull * set;
    for (int q = 0; q < pr::ShapeQueue::kCount; q++)
        layer.views[set].queues[q].registered_mask = vp<uint32_t>(go, V + 0x1d8 + 0x100ull * q + 0x1c, "the view set's queues (V+0x1d8 0x600)");
}
}  // namespace

size_t pass_setup_port_run(const GuestObjects& go) {
    // (f_80553cd0 per view element in the engine's order, on the build's layers; then job_next on each layer)
    g_emitter_answer.clear();
    g_listener_events = 0;
    std::map<uint64_t, bool> answers;
    for (const GuestObjects::Range* r : go.records(GuestTag::kVfxEmitterQuery)) {
        if (r->bytes.size() < 16) continue;
        uint64_t w[2];
        std::memcpy(w, r->bytes.data(), 16);
        answers.emplace(w[0], w[1] & 1);
    }
    const auto recs = go.records(GuestTag::kViewPasses);
    size_t run = 0, jobs = 0;
    std::map<std::string, size_t> skipped;
    pr::PassSetupHooks hooks;
    hooks.vfx_view_has_emitters = vfx_view_has_emitters;
    hooks.listener_event = listener_event;
    for (const GuestObjects::Range* r : recs) {
        if (r->bytes.size() < 24 + 0xc0 + 0x100) continue;
        uint64_t w[3];
        std::memcpy(w, r->bytes.data(), 24);
        QueuePortFrame* F = nullptr;
        pr::QueueLayer* layer = nullptr;
        for (const auto& f : g_frames)
            if (auto it = f->layer_of.find(w[0]); it != f->layer_of.end()) F = f.get(), layer = it->second;
        if (!layer) { skipped["a pipeline no build handed over"]++; continue; }
        PassInputs& p = F->passes.emplace_back();
        try {
            decode_pass_inputs(go, p, *layer, w[0], w[1]);
        } catch (const Missing& m) {
            skipped["not handed over: " + m.what]++;
            continue;
        }
        p.img.unk_a0 = (uint32_t)w[2];
        p.guest_L = w[0], p.guest_E = w[1];
        if (p.l.probes) {   // (the probe set's queues: the build's (the queues listed before it: region E1's records, sorted))
            go.read(w[0] + 0x30f0, &p.guest_X, 8);
            go.read(p.guest_X + 0x250, &p.guest_probe_keys, 8);
            for (int q = 0; q < 2; q++)
                if (const auto it = F->queue_of.find(p.guest_X + 0x48 + 0x100ull * q); it != F->queue_of.end()) {
                    pr::ViewQueue& d = p.probes.queues[q];
                    if (d.record_count != it->second->record_count)
                        std::fprintf(stderr, "hr: pass setup port at present %lld: probe queue %d: %d records at the setup, %d built on the port\n",
                                     go.present, q, d.record_count, it->second->record_count);
                    d.records = it->second->records, d.record_count = it->second->record_count, d.flags = it->second->flags;
                }
        }
        if (r->bytes.size() >= 24 + 0xc0 + 0x100 + 16) std::memcpy(p.mask_functions, r->bytes.data() + 24 + 0xc0 + 0x100, 16);
        std::memcpy(p.format_table, r->bytes.data() + 24 + 0xc0, sizeof p.format_table);
        p.img.format_table = p.format_table;
        std::memcpy(&p.residue, r->bytes.data() + 24, sizeof p.residue);
        if (const auto a = answers.find(w[1]); a != answers.end()) g_emitter_answer[&p.e] = a->second;
        try {
            pr::view_passes_create(p.l, p.e, p.img, hooks, &p.residue);
        } catch (const Missing& m) {
            skipped["a hook not answered: " + m.what]++;
            continue;
        }
        run++;
    }
    for (const auto& f : g_frames)
        for (size_t li = 0; li < f->layer_ptrs.size(); li++) {
            pr::QueueLayer* l = f->layer_ptrs[li];
            while (const pr::JobEntry* e = pr::job_next(l->jobs)) {
                QueuePortJob& j = f->jobs.emplace_back();
                j.layer = l, j.entry = e, j.layer_index = (int)li;
                for (uint32_t v = 0; v < l->view_limit && j.view < 0; v++)
                    for (int q = 0; q < pr::ShapeQueue::kCount; q++)
                        if (&l->views[v].queues[q] == e->queue) j.view = (int)v, j.queue = q;
                for (const PassInputs& p : f->passes) {
                    if (e->pass == &p.e) {
                        j.guest_pass = p.guest_E;
                        std::memcpy(j.mask_functions, p.mask_functions, 16);
                    }
                    for (int i = 0; i < sh::kPassEntries; i++)
                        if (e->key == &p.e.passes[i].key) j.pass_index = i, j.guest_key = p.guest_E + 0x3828 + 0xd0ull * i + 8;
                    // (the probe set's jobs: P = X+0x258, Q = X+0x48 + 0x100 q, K = [X+0x250] + 0xc0 k (pass_setup.h))
                    if (p.l.probes && e->pass == p.probes.pass) {
                        j.probe = true, j.guest_pass = p.guest_X + 0x258;
                        std::memcpy(j.mask_functions, p.mask_functions, 16);
                        for (int q = 0; q < 2; q++)
                            if (e->queue == &p.probes.queues[q]) j.guest_queue = p.guest_X + 0x48 + 0x100ull * q;
                        for (size_t k = 0; k < p.probe_keys.size(); k++)
                            if (e->key == &p.probe_keys[k]) j.guest_key = p.guest_probe_keys + 0xc0ull * k;
                    }
                }
                jobs++;
            }
        }
    std::string sk;
    for (const auto& [w, n] : skipped) sk += "; " + std::to_string(n) + " " + w;
    std::fprintf(stderr, "hr: pass setup port at present %lld: %zu view pass setups handed over, %zu run%s; %zu listener events (none modelled); %zu jobs\n",
                 go.present, recs.size(), run, sk.c_str(), g_listener_events, jobs);
    return jobs;
}

bool queue_jobs_port_build(const GuestObjects& go) {
    g_frames.clear();
    const auto recs = go.records(GuestTag::kQueueBuild);
    if (recs.empty()) {
        std::fprintf(stderr, "hr: draw queues port at present %lld: draw_queues_build's inputs not handed over (record tag 68)\n", go.present);
        return false;
    }
    bool any = false;
    for (const GuestObjects::Range* r : recs) {
        if (r->bytes.size() < 16) continue;
        uint64_t M, tls;
        std::memcpy(&M, r->bytes.data(), 8), std::memcpy(&tls, r->bytes.data() + 8, 8);
        any |= build_one(go, M, tls);
    }
    return any;
}

}  // namespace hr
