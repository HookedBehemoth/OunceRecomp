// Compares hr/port/render/draw_queue_build.cpp with the engine (emu.py). The region is placed at the emulator's
// address per case; the port's structs are built from it (every pointer the engine follows becomes a struct pointer,
// arrays the port only stores into keep their raw words), the port runs (kind 0 draw_queues_build, kind 1
// record_heap_sort, kind 2 material_groups_build), every field the port can write is stored back at its engine
// offset, and the whole region is compared bitwise with the engine's. The hooks' calls (setup, views update, yield,
// TLS, core number, wait) are compared in order with the engine stubs' log; the wait repeats the stub's mask writes.
// Build: hr/port/tests/run.sh draw_queue_build (tests.tsv). Run: host <cases.bin>
#include <sys/mman.h>

#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <vector>

#include "port/math/a64_arith.h"
#include "port/os_core.h"
#include "port/render/draw_queue_build.h"

using namespace hr::port::render;

namespace {
struct Write { uint64_t addr; uint32_t value; };
struct Log { uint32_t id; uint64_t a, b, c, r; std::vector<Write> writes; };
const std::vector<Log>* g_log;
size_t g_at;
bool g_bad;
QueueManager* g_mgr;
uint64_t g_mgr_addr;
std::map<const QueueLayer*, uint64_t>* g_layer_addr;

const Log* next(uint32_t id, uint64_t a, uint64_t b, uint64_t c) {
    if (g_at >= g_log->size()) { g_bad = true; return nullptr; }
    const Log& e = (*g_log)[g_at++];
    if (e.id != id || e.a != a || e.b != b || e.c != c) g_bad = true;
    return &e;
}
uint64_t layer_addr(const QueueLayer& l) {
    auto it = g_layer_addr->find(&l);
    return it == g_layer_addr->end() ? 0 : it->second;
}
}  // namespace

namespace hr::port {
uint64_t hook_os_get_tls_value(uint32_t slot) { const Log* e = next(4, slot, 0, 0); return e ? e->r : 0; }
int32_t hook_os_get_current_core_number() { const Log* e = next(5, 0, 0, 0); return e ? (int32_t)e->r : 0; }
}  // namespace hr::port
namespace hr::port::render {
void hook_layer_queue_setup(QueueLayer& l) { next(1, layer_addr(l), 0, 0); }
void hook_layer_views_update(QueueLayer& l, uint32_t core) { next(2, layer_addr(l), core, 0); }
void os_yield_thread() { next(3, 0, 0, 0); }
void hook_queue_wait() {
    const Log* e = next(6, 0, 0, 0);
    if (!e) return;
    for (const Write& w : e->writes) {
        if (w.addr == g_mgr_addr + 0x210) g_mgr->setup_done = w.value;
        else if (w.addr == g_mgr_addr + 0x218) g_mgr->views_done = w.value;
        else g_bad = true;
    }
}
}  // namespace hr::port::render


namespace {
constexpr uint64_t kD = 0x10000000, kRS = 0x100000;

template <class T> T rd(uint64_t a) { T v; std::memcpy(&v, reinterpret_cast<const void*>(a), sizeof v); return v; }
template <class T> void wr(uint64_t a, T v) { std::memcpy(reinterpret_cast<void*>(a), &v, sizeof v); }

/// The port's structs of one case, built from the region
struct World {
    std::deque<ShapeListRecord> recs;
    std::map<uint64_t, ShapeListRecord*> rec_at;
    std::map<const void*, uint64_t> addr;   // any built object -> its engine address
    std::deque<ShapeListItem> items;
    std::map<uint64_t, ShapeListItem*> item_at;
    std::deque<ShapeListItemModel> models;
    std::map<uint64_t, ShapeListItemModel*> model_at;
    std::deque<ItemMaterials> params;
    std::deque<std::array<ShapeListMaterial, 8>> mats;
    std::deque<std::array<ShapeListModelView, 4>> mviews;
    std::deque<std::array<float, 4>> spheres;
    std::deque<std::vector<ShapeListRecord*>> rec_arrays;
    std::deque<std::vector<MaterialGroup*>> group_lists;
    std::deque<std::vector<MaterialGroup>> group_entries;
    std::deque<std::vector<ViewQueue*>> queue_lists;
    std::deque<std::unique_ptr<QueueView[]>> view_arrays;
    std::map<uint64_t, ViewQueue*> queue_at;
    std::deque<QueueLayer> layers;
    std::deque<LayerConfig> configs;
    std::map<const QueueLayer*, uint64_t> layer_addr;
    std::vector<QueueLayer*> layer_ptrs;
    QueueManager mgr;
    // the write-back list
    struct QueueRef { ViewQueue* q; uint64_t a; std::vector<ShapeListRecord*>* arr; };
    std::vector<QueueRef> queues;
    struct ViewRef { QueueView* v; uint64_t a; std::vector<MaterialGroup*>* list; std::vector<MaterialGroup>* entries; };
    std::vector<ViewRef> views;
    struct LayerRef { QueueLayer* l; uint64_t a; std::vector<ViewQueue*>* list; };
    std::vector<LayerRef> lrefs;

    ShapeListItemModel* model(uint64_t a) {
        if (auto it = model_at.find(a); it != model_at.end()) return it->second;
        ShapeListItemModel& m = models.emplace_back();
        model_at[a] = &m;
        ItemMaterials& p = params.emplace_back();
        auto& ms = mats.emplace_back();
        const uint64_t pa = rd<uint64_t>(a + 0x38), ma = rd<uint64_t>(pa + 8);
        for (int k = 0; k < 8; k++) ms[k].group_id = rd<uint16_t>(ma + 0x14 * k + 0xc);
        p.materials = ms.data();
        m.params = &p;
        auto& vs = mviews.emplace_back();
        const uint64_t va = rd<uint64_t>(a + 0x40);
        for (int v = 0; v < 4; v++) vs[v].unk_60 = rd<float>(va + 0x100 * v + 0x60);
        m.views = vs.data();
        auto& s = spheres.emplace_back();
        std::memcpy(s.data(), reinterpret_cast<const void*>(rd<uint64_t>(a + 0x60)), 16);
        m.sphere = s.data();
        return &m;
    }
    ShapeListItem* item(uint64_t a) {
        if (auto it = item_at.find(a); it != item_at.end()) return it->second;
        ShapeListItem& i = items.emplace_back();
        item_at[a] = &i;
        i.model = model(rd<uint64_t>(a + 8));
        i.unk_10 = rd<uint32_t>(a + 0x10);
        i.material_index = rd<uint16_t>(a + 0x1a);
        i.flags = rd<uint16_t>(a + 0x1e);
        i.unk_28 = rd<uint32_t>(a + 0x28);
        return &i;
    }
    ShapeListRecord* rec(uint64_t a) {
        if (auto it = rec_at.find(a); it != rec_at.end()) return it->second;
        ShapeListRecord& r = recs.emplace_back();
        rec_at[a] = &r;
        addr[&r] = a;
        r.sort_key = rd<uint64_t>(a);
        r.mask = rd<uint32_t>(a + 8);
        r.sub_index = rd<uint16_t>(a + 0xc);
        r.state = rd<uint16_t>(a + 0xe);
        r.item = item(rd<uint64_t>(a + 0x10));
        return &r;
    }
    std::vector<ShapeListRecord*>* rec_array(uint64_t a, int32_t n) {
        auto& v = rec_arrays.emplace_back();
        for (int32_t i = 0; i < n; i++) v.push_back(rec(rd<uint64_t>(a + 8 * i)));
        return &v;
    }
    // a view at a (its queues registered first: the groups point at them)
    void view(QueueView& v, uint64_t a) {
        v.index = rd<uint16_t>(a);
        for (int q = 0; q < 6; q++) {
            const uint64_t qa = a + 0x1d8 + 0x100 * q;
            ViewQueue& Q = v.queues[q];
            Q.flags = rd<uint8_t>(qa + 8);
            Q.item_bit = rd<uint8_t>(qa + 9);
            Q.sort_mode = rd<int32_t>(qa + 0xc);
            Q.required_mask = rd<uint32_t>(qa + 0x10);
            Q.present_mask = rd<uint32_t>(qa + 0x14);
            Q.item_bits = rd<uint32_t>(qa + 0x18);
            Q.capacity = rd<int32_t>(qa + 0x28);
            Q.record_count = rd<int32_t>(qa + 0x2c);
            auto* arr = rec_array(rd<uint64_t>(qa + 0x20), Q.record_count > 0 ? Q.record_count : 0);
            Q.records = arr->data();
            queue_at[qa] = &Q;
            addr[&Q] = qa;
            queues.push_back({&Q, qa, arr});
        }
        const uint64_t g = a + 0x7d8;
        MaterialGroups& G = v.groups;
        G.first = queue_at.at(rd<uint64_t>(g + 8));
        G.second = queue_at.at(rd<uint64_t>(g + 0x10));
        G.count = rd<int32_t>(g + 0x18);
        G.capacity = rd<int32_t>(g + 0x1c);
        G.entry_limit = rd<uint32_t>(g + 0x28);
        auto& es = group_entries.emplace_back(std::max<uint32_t>(G.entry_limit, 1));
        const uint64_t ea = rd<uint64_t>(g + 0x30);
        for (size_t k = 0; k < es.size(); k++) {
            es[k].depth = rd<float>(ea + 8 * k);
            es[k].min_key = rd<uint16_t>(ea + 8 * k + 4);
            es[k].index = rd<uint16_t>(ea + 8 * k + 6);
            addr[&es[k]] = ea + 8 * k;
        }
        G.entries = es.data();
        auto& ls = group_lists.emplace_back(std::max<int32_t>(G.capacity, 1));
        const uint64_t la = rd<uint64_t>(g + 0x20);
        for (size_t k = 0; k < ls.size(); k++) ls[k] = reinterpret_cast<MaterialGroup*>(rd<uint64_t>(la + 8 * k));
        G.list = ls.data();
        v.flags = rd<uint8_t>(a + 0x810);
        views.push_back({&v, a, &ls, &es});
    }
    uint64_t raw(const void* p) {
        auto it = addr.find(p);
        return it == addr.end() ? reinterpret_cast<uint64_t>(p) : it->second;
    }
    void manager(uint64_t M) {
        const int32_t n = rd<int32_t>(M + 0x30);
        const uint64_t arr = rd<uint64_t>(M + 0x38);
        // the views (and queues) of all layers first: the lists point into any of them
        std::vector<QueueView*> vbase;
        for (int32_t i = 0; i < n; i++) {
            const uint64_t L = rd<uint64_t>(arr + 8 * i);
            const uint32_t nv = std::max<uint32_t>(rd<uint32_t>(L + 0x3278), 1);
            auto& va = view_arrays.emplace_back(new QueueView[nv]);
            const uint64_t vs = rd<uint64_t>(L + 0x3280);
            for (uint32_t v = 0; v < nv; v++) view(va[v], vs + 0x830 * v);
            vbase.push_back(va.get());
        }
        for (int32_t i = 0; i < n; i++) {
            const uint64_t L = rd<uint64_t>(arr + 8 * i);
            QueueLayer& l = layers.emplace_back();
            layer_addr[&l] = L;
            l.unk_3200 = rd<uint32_t>(L + 0x3200);
            LayerConfig& c = configs.emplace_back();
            c.flags = rd<uint32_t>(rd<uint64_t>(rd<uint64_t>(L + 0x3270) + 0x1b70) + 0x18);
            l.config = &c;
            l.view_limit = rd<uint32_t>(L + 0x3278);
            l.views = vbase[i];
            l.view_count = rd<uint8_t>(L + 0x32a2);
            for (int q = 0; q < 6; q++) l.sort_modes[q] = rd<uint8_t>(L + 0x32a6 + q);
            l.list_count = rd<int32_t>(L + 0x32b0);
            l.list_capacity = rd<int32_t>(L + 0x32b4);
            auto& ls = queue_lists.emplace_back(40);
            const uint64_t la = rd<uint64_t>(L + 0x32b8);
            for (int k = 0; k < 40; k++) {
                const uint64_t q = rd<uint64_t>(la + 8 * k);
                auto it = queue_at.find(q);
                ls[k] = it != queue_at.end() ? it->second : reinterpret_cast<ViewQueue*>(q);
            }
            l.list = ls.data();
            l.view_claims = rd<int32_t>(L + 0x32e0);
            l.views_done = rd<int32_t>(L + 0x32e4);
            l.queue_claims = rd<int32_t>(L + 0x32e8);
            l.queues_done = rd<int32_t>(L + 0x32ec);
            layer_ptrs.push_back(&l);
            lrefs.push_back({&l, L, &ls});
        }
        mgr.layer_count = n;
        mgr.layers = layer_ptrs.data();
        mgr.setup_started = rd<uint32_t>(M + 0x20c);
        mgr.setup_done = rd<uint32_t>(M + 0x210);
        mgr.views_done = rd<uint32_t>(M + 0x218);
    }
    void write_back() {
        for (auto& [a, r] : rec_at) {
            wr<uint64_t>(a, r->sort_key);
            wr<uint16_t>(a + 0xc, r->sub_index);
        }
        for (QueueRef& q : queues) {
            wr<uint8_t>(q.a + 8, q.q->flags);
            wr<int32_t>(q.a + 0xc, q.q->sort_mode);
            wr<uint32_t>(q.a + 0x10, q.q->required_mask);
            wr<uint32_t>(q.a + 0x14, q.q->present_mask);
            wr<uint32_t>(q.a + 0x18, q.q->item_bits);
            const uint64_t ra = rd<uint64_t>(q.a + 0x20);
            for (size_t k = 0; k < q.arr->size(); k++) wr<uint64_t>(ra + 8 * k, raw((*q.arr)[k]));
        }
        for (ViewRef& v : views) {
            const uint64_t g = v.a + 0x7d8;
            wr<int32_t>(g + 0x18, v.v->groups.count);
            const uint64_t la = rd<uint64_t>(g + 0x20), ea = rd<uint64_t>(g + 0x30);
            for (size_t k = 0; k < v.list->size(); k++) wr<uint64_t>(la + 8 * k, raw((*v.list)[k]));
            for (size_t k = 0; k < v.entries->size(); k++) {
                wr<float>(ea + 8 * k, (*v.entries)[k].depth);
                wr<uint16_t>(ea + 8 * k + 4, (*v.entries)[k].min_key);
                wr<uint16_t>(ea + 8 * k + 6, (*v.entries)[k].index);
            }
            wr<uint8_t>(v.a + 0x810, v.v->flags);
        }
        for (LayerRef& l : lrefs) {
            wr<uint32_t>(l.a + 0x3200, l.l->unk_3200);
            wr<int32_t>(l.a + 0x32b0, l.l->list_count);
            const uint64_t la = rd<uint64_t>(l.a + 0x32b8);
            for (int k = 0; k < 40; k++) wr<uint64_t>(la + 8 * k, raw((*l.list)[k]));
            wr<int32_t>(l.a + 0x32e0, l.l->view_claims);
            wr<int32_t>(l.a + 0x32e4, l.l->views_done);
            wr<int32_t>(l.a + 0x32e8, l.l->queue_claims);
            wr<int32_t>(l.a + 0x32ec, l.l->queues_done);
        }
    }
};

struct Case { uint32_t kind, slot, x1; uint64_t x0; std::vector<uint8_t> before, after; std::vector<Log> log; };
struct Port {
    void (*build)(QueueManager&, uint32_t);
    void (*sort)(ShapeListRecord**, int32_t);
    void (*groups)(MaterialGroups&, uint16_t);
};

uint32_t check(const std::vector<Case>& cases, const Port& p, bool print) {
    uint32_t bad = 0;
    for (size_t ci = 0; ci < cases.size(); ci++) {
        const Case& c = cases[ci];
        std::memcpy(reinterpret_cast<void*>(kD), c.before.data(), c.before.size());
        g_log = &c.log;
        g_at = 0;
        g_bad = false;
        World w;
        g_layer_addr = &w.layer_addr;
        if (c.kind == 0) {
            w.manager(c.x0);
            g_mgr = &w.mgr;
            g_mgr_addr = c.x0;
            p.build(w.mgr, c.slot);
        } else if (c.kind == 1) {
            const int32_t n = (int32_t)c.x1;
            auto* arr = w.rec_array(c.x0, n > 0 ? n : 0);
            p.sort(arr->data(), n);
            for (size_t k = 0; k < arr->size(); k++) wr<uint64_t>(c.x0 + 8 * k, w.raw((*arr)[k]));
        } else {
            auto& va = w.view_arrays.emplace_back(new QueueView[1]);
            w.view(va[0], c.x0 - 0x7d8);
            p.groups(va[0].groups, (uint16_t)c.x1);
        }
        w.write_back();
        if (c.kind == 0) {
            wr<uint32_t>(c.x0 + 0x20c, w.mgr.setup_started);
            wr<uint32_t>(c.x0 + 0x210, w.mgr.setup_done);
            wr<uint32_t>(c.x0 + 0x218, w.mgr.views_done);
        }
        bool ok = !g_bad && g_at == c.log.size();
        if (!ok && print && bad < 10)
            std::printf("case %zu kind %u: hook log differs (at %zu of %zu)\n", ci, c.kind, g_at, c.log.size());
        const uint8_t* now = reinterpret_cast<const uint8_t*>(kD);
        if (std::memcmp(now, c.after.data(), c.after.size()) != 0) {
            if (print && bad < 10 && ok) {
                uint32_t b = 0;
                while (now[b] == c.after[b]) b++;
                std::printf("case %zu kind %u: region +%#x: port %02x engine %02x", ci, c.kind, b, now[b], c.after[b]);
                const uint64_t x = kD + b;
                for (auto& v : w.views)
                    if (x >= v.a && x < v.a + 0x830) std::printf(" (view +%#llx)", (unsigned long long)(x - v.a));
                for (auto& l : w.lrefs)
                    if (x >= l.a && x < l.a + 0x3c90) std::printf(" (layer +%#llx)", (unsigned long long)(x - l.a));
                if (auto it = w.rec_at.upper_bound(x); it != w.rec_at.begin() && x < (--it)->first + 0x18)
                    std::printf(" (record +%#llx)", (unsigned long long)(x - it->first));
                if (x >= c.x0 && x < c.x0 + 0x220) std::printf(" (manager +%#llx)", (unsigned long long)(x - c.x0));
                std::printf("\n");
            }
            ok = false;
        }
        bad += !ok;
    }
    return bad;
}
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    setvbuf(stdout, nullptr, _IOLBF, 0);
    if (mmap(reinterpret_cast<void*>(kD), kRS, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE,
             -1, 0) != reinterpret_cast<void*>(kD)) {
        std::perror("mmap");
        return 2;
    }
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    auto rdf = [&](void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); };
    uint32_t n, kinds[3] = {};
    rdf(&n, 4);
    std::vector<Case> cases(n);
    for (Case& c : cases) {
        uint32_t len;
        rdf(&c.kind, 4), rdf(&c.slot, 4), rdf(&c.x1, 4), rdf(&c.x0, 8), rdf(&len, 4);
        c.before.resize(len), c.after.resize(len);
        rdf(c.before.data(), len), rdf(c.after.data(), len);
        uint32_t nl;
        rdf(&nl, 4);
        c.log.resize(nl);
        for (Log& e : c.log) {
            uint32_t nw;
            rdf(&e.id, 4), rdf(&e.a, 8), rdf(&e.b, 8), rdf(&e.c, 8), rdf(&e.r, 8), rdf(&nw, 4);
            e.writes.resize(nw);
            for (Write& w : e.writes) rdf(&w.addr, 8), rdf(&w.value, 4);
        }
        kinds[c.kind % 3]++;
    }
    const uint32_t bad = check(cases, {draw_queues_build, record_heap_sort, material_groups_build}, true);
    std::printf("%u cases (%u build, %u sort, %u groups), %u differ\n", n, kinds[0], kinds[1], kinds[2], bad);
    return bad != 0;
}
