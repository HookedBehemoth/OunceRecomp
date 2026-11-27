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
};

namespace {
std::vector<std::unique_ptr<QueuePortFrame>> g_frames;
}

std::vector<const pr::QueueManager*> queue_port_managers() {
    std::vector<const pr::QueueManager*> out;
    for (const auto& f : g_frames) out.push_back(&f->m);
    return out;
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
                    if (n > 0) {
                        const uint64_t RA = need<uint64_t>(go, Q + 0x20, "a view's queues");
                        rs.reserve(n);
                        for (int32_t k = 0; k < n; k++) {
                            const uint64_t r = need<uint64_t>(go, RA + 8ull * k, "a queue's record pointers [Q+0x20] 8 x count");
                            if (pr::ShapeListRecord* h = cull_port_record(r)) rs.push_back(h), mapped++;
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
                const char* what = "a queue listed before the entry (0x30)";
                y.flags = need<uint8_t>(go, q + 0x8, what), y.item_bit = need<uint8_t>(go, q + 0x9, what);
                y.sort_mode = need<int32_t>(go, q + 0xc, what);
                y.required_mask = need<uint32_t>(go, q + 0x10, what), y.present_mask = need<uint32_t>(go, q + 0x14, what);
                y.item_bits = need<uint32_t>(go, q + 0x18, what), y.capacity = need<int32_t>(go, q + 0x28, what);
                const int32_t n = need<int32_t>(go, q + 0x2c, what);
                std::vector<pr::ShapeListRecord*>& rs = F->records.emplace_back();
                if (n > 0) {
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
