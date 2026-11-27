// Compares hr/port/cull/instances_view.cpp's cull_instances_view_entry<79> / <111> (with visible_list.cpp,
// bookkeeping.cpp, occluder_sphere.cpp, model_sphere.cpp, lod_nibble.cpp, lod/instance_lod.cpp, param/param_node.cpp)
// with the engine's entries 0x812342c0 / 0x83647b20 under unicorn (emu.py). The data region is mapped at the
// emulator's address; the port's structs are read from the case's region at the engine's offsets (the structs in the
// engine layout, VisibleList / VisibleEntry / ArenaSlot, and the raw bytes the port reads through pointers, the LOD
// tables, spheres, flag bytes and mapped memory, are the guest memory itself), the entry runs, its structs are written
// back at those offsets, and the region after the call, x0 and the hook log (each call's arguments, the stubs'
// returns and outputs replayed) are compared bitwise. Build: hr/port/tests/run.sh cull_instances_view_e79 (tests.tsv).
// Run: host <cases.bin>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <utility>
#include <vector>

#include "port/a64.h"
#include "port/math/a64_fused.h"
#include "port/cull/bookkeeping.h"
#include "port/cull/cube_record.h"
#include "port/cull/instances_view.h"
#include "port/cull/lod_nibble.h"
#include "port/cull/occluder_sphere.h"
#include "port/cull/visible_list.h"
#include "port/lod/instance_lod.h"

using namespace hr::port;
using namespace hr::port::cull;

namespace {

constexpr uint64_t kD = 0x10000000, kRegion = 0x40000;
// the layout (emu.py)
constexpr uint64_t MODEL = kD + 0x0, MVT = kD + 0x200, QVT = kD + 0x400, ISET = kD + 0x500, R = kD + 0x900;
constexpr uint64_t BLOCKS = kD + 0xe200, POOL = kD + 0xe000, ARENA = kD + 0x6900, MEMBER = kD + 0xbd00;
constexpr uint64_t DEVICE = kD + 0xf300, LIVE = kD + 0x18000, FRAME = kD + 0x19000, TLSR = kD + 0x1f800;
constexpr uint64_t TLSS = kD + 0x1f900, K = kD + 0x20000;
constexpr uint64_t STUB = 0x30000000;
enum : uint32_t { S_GATE, S_ADJ, S_QCOUNT, S_QOBJ, S_OWNER0, S_OWNER1, S_CAST, S_ALIGN, S_FLAGS, S_INVAL, S_FLUSH,
                  S_FIN, S_DEV, S_DEF, S_STOR, S_INIT, S_TLS, S_CORE, S_RECT1, S_RECT2 };
const char* const kName[] = {"gate", "adjust", "qcount", "qobj", "owner0", "owner1", "cast", "align", "flags",
                             "inval", "flush", "fin", "dev", "def", "stor", "init", "tls", "core", "rect1", "rect2"};
constexpr uint64_t kDefaultAlign = 0x8002a580, kFieldAlign = 0x80365940, kGateOne = 0x800a8770;
constexpr uint64_t kQcountDefault = 0x80517330, kQobjDefault = 0x80517340;
constexpr uint64_t kSceneVf0 = 0x831f48b0, kSceneVf1 = 0x831f4d80, kParamType = 0x84e5d9b0;

template <class T>
T get(uint64_t a) {
    T v;
    std::memcpy(&v, (const void*)(uintptr_t)a, sizeof v);
    return v;
}
template <class T>
void put(uint64_t a, T v) {
    std::memcpy((void*)(uintptr_t)a, &v, sizeof v);
}
template <class T>
T* ptr(uint64_t a) {
    return (T*)(uintptr_t)a;
}
uint64_t bits(const void* p, size_t n = 8) {
    uint64_t v = 0;
    std::memcpy(&v, p, n);
    return v;
}

// ---- the hook log ----
struct Log {
    uint32_t id;
    uint64_t a[12];
    uint64_t r;
    uint64_t out[2];
};
std::vector<Log> g_elog, g_plog;
size_t g_at;
bool g_bad;

const Log& call(uint32_t id, std::initializer_list<uint64_t> args) {
    static Log none{};
    Log e{};
    e.id = id;
    size_t i = 0;
    for (uint64_t v : args) e.a[i++] = v;
    g_plog.push_back(e);
    if (g_at >= g_elog.size()) {
        g_bad = true;
        return none;
    }
    const Log& x = g_elog[g_at++];
    if (x.id != id || std::memcmp(x.a, e.a, sizeof e.a) != 0) g_bad = true;
    g_plog.back().r = x.r;
    return x;
}

// ---- the guest objects behind the host structs ----
template <class T>
struct Cache {
    std::map<uint64_t, std::unique_ptr<T>> by_addr;
    std::map<const T*, uint64_t> back;
    template <class F>
    T* get(uint64_t a, F load) {
        if (!a) return nullptr;
        auto it = by_addr.find(a);
        if (it != by_addr.end()) return it->second.get();
        T* p = new T();
        by_addr[a].reset(p);
        back[p] = a;
        load(*p, a);
        return p;
    }
    uint64_t addr(const T* p) const {
        if (!p) return 0;
        auto it = back.find(p);
        return it == back.end() ? ~0ull : it->second;
    }
    void clear() { by_addr.clear(), back.clear(); }
};

struct InstanceExtra {
    std::unique_ptr<InstanceViewRecord[]> recs{new InstanceViewRecord[8]};
    QueryRecordTail tails[8];
    uint64_t recs_addr = 0;
};

Cache<ViewCamera> g_cams;
Cache<Instance> g_inst;
std::map<const Instance*, InstanceExtra> g_inst_extra;
Cache<InstanceResource> g_res;
Cache<lod::ResourceSlot> g_slots;
Cache<lod::ResourceOwner> g_owners;
Cache<lod::ResourceHandle> g_handles;
std::map<const lod::ResourceHandle*, std::vector<lod::ResourceDependency>> g_deps;
Cache<lod::ResourceLoadState> g_states;
Cache<lod::ModelUnit> g_units;
Cache<lod::ModelUnitParams> g_uparams;
Cache<lod::ModelLodParams> g_lodparams;
Cache<param::ParamNode> g_nodes;
Cache<param::ParamNodeLink> g_links;
Cache<QueryObject> g_qobjs;
Cache<ReadbackQueue> g_queues;
std::map<const ReadbackQueue*, std::vector<ReadbackEntry>> g_qentries;
Cache<LodBuffer> g_lodbufs;
std::map<const LodBuffer*, LodBufferVtable> g_lbvt;
Cache<GpuMemoryPool> g_mps;
std::map<const GpuMemoryPool*, GpuMemoryBase> g_mpbase;
QueryBlock g_blocks[8];
const Instance* const kNoSubject = reinterpret_cast<const Instance*>(1);

const GpuMemoryPool* load_mp(uint64_t a) {
    return g_mps.get(a, [](GpuMemoryPool& m, uint64_t a) {
        m.cpu_map = ptr<uint8_t>(get<uint64_t>(a + 0x100));
        m.unk_10c = get<uint32_t>(a + 0x10c);
        const uint64_t b = get<uint64_t>(a + 0x110);
        if (b) {
            GpuMemoryBase& base = g_mpbase[&m];
            base.address = get<uint64_t>(b + 0x18);
            m.base = &base;
        }
    });
}

const ViewCamera* load_cam(uint64_t a) {
    return g_cams.get(a, [](ViewCamera& c, uint64_t a) {
        std::memcpy(c.record.side_planes, ptr<void>(a + 0x08), 64);
        std::memcpy(c.record.view_rows, ptr<void>(a + 0xa8), 48);
        c.record.near_distance = get<float>(a + 0x1c8);
        c.record.inv_tan_half_fovy = get<float>(a + 0x1e0);
    });
}

const lod::ResourceLoadState* load_state(uint64_t a) {
    return g_states.get(a, [](lod::ResourceLoadState& s, uint64_t a) {
        s.unk_04 = get<uint8_t>(a + 0x04);
        s.unk_0e = get<uint8_t>(a + 0x0e);
        s.state = lod::ResourceState{get<uint32_t>(a + 0x10)};
        s.unk_30 = get<uint64_t>(a + 0x30);
        s.stage = get<uint8_t>(a + 0xdb);
        s.unk_163 = get<uint8_t>(a + 0x163);
    });
}

const lod::ModelUnit* load_unit(uint64_t a) {
    return g_units.get(a, [](lod::ModelUnit& u, uint64_t a) {
        u.params = g_uparams.get(get<uint64_t>(a + 0x78), [](lod::ModelUnitParams& p, uint64_t a) {
            p.lod = g_lodparams.get(get<uint64_t>(a + 0x18), [](lod::ModelLodParams& q, uint64_t a) {
                q.raised_start_lod = get<int32_t>(a + 0x38);
                q.raise_start = get<uint8_t>(a + 0x3c);
                q.start_coefficient = get<float>(a + 0x40);
                q.max_level_scale = get<float>(a + 0x44);
                std::memcpy(q.max_deviation, ptr<void>(a + 0x48), 60);
                q.forced_lod = get<uint8_t>(a + 0x84);
                q.kind = get<uint8_t>(a + 0x87);
                q.flags = get<uint32_t>(a + 0x88);
            });
        });
    });
}

const InstanceResource* load_res(uint64_t a) {
    return g_res.get(a, [](InstanceResource& r, uint64_t a) {
        r.slot = g_slots.get(get<uint64_t>(a + 0x68), [](lod::ResourceSlot& s, uint64_t a) {
            s.owner = g_owners.get(get<uint64_t>(a), [](lod::ResourceOwner& o, uint64_t a) {
                o.loaded = ptr<uint8_t>(get<uint64_t>(a + 0xa0));
            });
            s.handle = g_handles.get(get<uint64_t>(a + 8), [](lod::ResourceHandle& h, uint64_t a) {
                h.unit = load_unit(get<uint64_t>(a));
                h.flags = get<uint8_t>(a + 0x08);
                h.state = load_state(get<uint64_t>(a + 0x10));
                h.unk_18 = get<uint32_t>(a + 0x18);
                h.unk_20 = get<uint64_t>(a + 0x20);
                h.dependency_count = get<int32_t>(a + 0x30);
                std::vector<lod::ResourceDependency>& deps = g_deps[&h];
                const uint64_t d = get<uint64_t>(a + 0x38);
                for (int32_t i = 0; i < h.dependency_count; i++) {
                    lod::ResourceDependency e;
                    const uint64_t x = d + 0x28 * (uint64_t)i;
                    e.flags = get<uint8_t>(x);
                    e.state = load_state(get<uint64_t>(x + 0x08));
                    e.unk_10 = get<uint32_t>(x + 0x10);
                    e.unk_18 = get<uint64_t>(x + 0x18);
                    deps.push_back(e);
                }
                h.dependencies = deps.data();
            });
            s.status = get<uint32_t>(a + 0x3c);
        });
    });
}

param::ParamNode* load_node(uint64_t a) {
    return g_nodes.get(a, [](param::ParamNode& n, uint64_t a) {
        n.has_parent = get<uint64_t>(a + 0x10);
        n.parent_link = g_links.get(get<uint64_t>(a + 0x18), [](param::ParamNodeLink& l, uint64_t a) {
            l.object = ptr<void>(get<uint64_t>(a));
            l.generation = get<uint32_t>(a + 0xc);
        });
        n.link_generation = get<uint32_t>(a + 0x20);
        n.fovy_scale = get<float>(a + 0x40);
        n.max_level_dist_scale = get<float>(a + 0x50);
        n.static_offset = get<float>(a + 0x54);
        n.own_static_offset = get<uint8_t>(a + 0x5a);
        n.own_fovy_scale = get<uint8_t>(a + 0x5b);
        n.own_max_level_dist_scale = get<uint8_t>(a + 0x5d);
    });
}

Instance* load_inst(uint64_t a) {
    return g_inst.get(a, [](Instance& I, uint64_t a) {
        InstanceExtra& x = g_inst_extra[&I];
        x.recs_addr = get<uint64_t>(a + 0x08);
        for (int v = 0; v < 8; v++) {
            const uint64_t r = x.recs_addr + 0x40 * v;
            InstanceViewRecord& e = x.recs[v];
            const uint64_t src = get<uint64_t>(r);
            e.lod_source = src == r + 0x14 ? &e.lod : ptr<const uint8_t>(src);
            e.visibility_mask = get<uint32_t>(r + 0x08);
            e.screen_size = get<float>(r + 0x0c);
            e.view_depth = get<float>(r + 0x10);
            e.lod = get<uint8_t>(r + 0x14);
            e.occluder_bits = get<uint8_t>(r + 0x15);
            e.flags = get<uint8_t>(r + 0x16);
            e.query_block = get<uint64_t>(r + 0x18);
            e.query_slot_count = get<uint32_t>(r + 0x28);
            QueryRecordTail& t = x.tails[v];
            t.previous_block = get<uint64_t>(r + 0x20);
            t.previous_slot_count = get<uint32_t>(r + 0x2c);
            t.result_sum = get<uint64_t>(r + 0x30);
            t.result_ratio = get<float>(r + 0x38);
            t.readback_frame = get<uint32_t>(r + 0x3c);
        }
        I.view_records = x.recs.get();
        I.unk_10 = get<uint64_t>(a + 0x10);
        I.resource = load_res(get<uint64_t>(a + 0x18));
        I.world_sphere = ptr<const float>(get<uint64_t>(a + 0x28));
        I.lod_nibbles = get<uint32_t>(a + 0x6c);
        I.view_mask = get<uint32_t>(a + 0x70);
        I.unk_78 = get<uint64_t>(a + 0x78);
        I.unk_80 = get<uint32_t>(a + 0x80);
        I.unk_84 = get<uint16_t>(a + 0x84);
        I.flags = get<uint16_t>(a + 0x86);
        I.unk_88 = get<uint16_t>(a + 0x88);
        I.unk_90 = get<uint64_t>(a + 0x90);
    });
}

uint64_t rec_addr(const InstanceViewRecord* r) {
    for (auto& [I, x] : g_inst_extra)
        if (r >= x.recs.get() && r < x.recs.get() + 8) return x.recs_addr + 0x40 * (uint64_t)(r - x.recs.get());
    return ~0ull;
}

QueryObject* load_qobj(uint64_t a) {
    return g_qobjs.get(a, [](QueryObject& o, uint64_t a) {
        o.passed_views = get<uint32_t>(a + 0x24);
        o.passed_views_second = get<uint32_t>(a + 0x28);
    });
}

uint32_t block_index(uint64_t h) {
    const uint64_t i = (h - BLOCKS) / 0x80;
    if (h < BLOCKS || i >= 8 || (h - BLOCKS) % 0x80) {
        std::fprintf(stderr, "block handle %llx outside the pool's blocks\n", (unsigned long long)h);
        std::exit(2);
    }
    return (uint32_t)i;
}

// ---- the bookkeeping hooks ----
struct Hooks final : BookkeepingHooks {
    int32_t call_alignment(uint64_t fn, const LodBuffer& b) override {
        if (fn == kFieldAlign) return (int32_t)b.field_alignment;
        if (fn == kDefaultAlign) return 0x100;
        return (int32_t)call(S_ALIGN, {g_lodbufs.addr(&b)}).r;
    }
    uint32_t memory_pool_flags(const GpuMemoryPool& p) override { return (uint32_t)call(S_FLAGS, {g_mps.addr(&p)}).r; }
    void memory_pool_flush(const GpuMemoryPool& p, uint64_t o, uint64_t s) override {
        call(S_FLUSH, {g_mps.addr(&p), o, s});
    }
    void memory_pool_invalidate(const GpuMemoryPool& p, uint64_t o, uint64_t s) override {
        call(S_INVAL, {g_mps.addr(&p), o, s});
    }
    void buffer_finalize(QueryBlock& b) override { call(S_FIN, {BLOCKS + 0x80 * (uint64_t)(&b - g_blocks) + 0x50}); }
    void builder_set_device(uint64_t d) override { call(S_DEV, {d}); }
    void builder_set_defaults() override { call(S_DEF, {}); }
    void builder_set_storage(const GpuMemoryPool* m, uint64_t o, uint32_t s) override {
        call(S_STOR, {g_mps.addr(m), o, s});
    }
    void buffer_initialize(QueryBlock& b) override { call(S_INIT, {BLOCKS + 0x80 * (uint64_t)(&b - g_blocks) + 0x50}); }
    uint64_t tls_value(uint32_t slot) override { return call(S_TLS, {slot}).r; }
    int32_t core_number() override { return (int32_t)call(S_CORE, {}).r; }
};

}  // namespace

// ---- the port's hooks ----
namespace hr::port::cull {
uint32_t query_object_gate(const void* q) {
    if (get<uint64_t>(get<uint64_t>((uint64_t)(uintptr_t)q) + 0x10) == kGateOne) return 1;
    return (uint32_t)call(S_GATE, {(uint64_t)(uintptr_t)q}).r;
}
void query_object_adjust(const void* q, InstanceQuery& a) {
    const Log& e = call(S_ADJ, {(uint64_t)(uintptr_t)q, (uint64_t)a.kind | (uint64_t)a.view_index << 32,
                                a.model ? MODEL : 0, g_inst.addr(a.instance), a.unk_18,
                                g_cams.addr(reinterpret_cast<const ViewCamera*>(a.camera)), a.unk_38, a.unk_40,
                                bits(a.sphere), bits(a.sphere + 2)});
    std::memcpy(a.sphere, e.out, 16);
}
void cull_arena_commit(const VisibleList&, int32_t) { std::abort(); }
int32_t model_query_count(const void* m) {
    const uint64_t a = (uint64_t)(uintptr_t)m;
    if (get<uint64_t>(get<uint64_t>(a) + 0x1e8) == kQcountDefault) return get<uint16_t>(a + 0xf4);
    return (int32_t)call(S_QCOUNT, {a}).r;
}
QueryObject* model_query_object(const void* m, int32_t j) {
    const uint64_t a = (uint64_t)(uintptr_t)m;
    if (get<uint64_t>(get<uint64_t>(a) + 0x1f0) == kQobjDefault)
        return load_qobj(get<uint64_t>(get<uint64_t>(a + 0x158) + 8 * (int64_t)j));
    return load_qobj(call(S_QOBJ, {a, (uint32_t)j}).r);
}
const QueryBlock* query_block_from_handle(uint64_t h) { return h ? &g_blocks[block_index(h)] : nullptr; }
uint64_t query_block_handle(const QueryBlock& b) { return BLOCKS + 0x80 * (uint64_t)(&b - g_blocks); }
QueryRecordTail& instance_record_tail(Instance& i, uint32_t view) { return g_inst_extra[&i].tails[view]; }
NearViewBits* instance_depth_bits(const Instance&) { std::abort(); }
const LodBuffer& instance_lod_buffer(const Instance& i) {
    return *g_lodbufs.get(i.unk_10, [](LodBuffer& b, uint64_t a) {
        LodBufferVtable& vt = g_lbvt[&b];
        vt.alignment = get<uint64_t>(get<uint64_t>(a) + 0x28);
        b.vtable = &vt;
        b.cpu_map = ptr<uint8_t>(get<uint64_t>(a + 0x18));
        b.pool_offset = get<uint64_t>(a + 0x20);
        b.pool = load_mp(get<uint64_t>(a + 0x30));
        b.element_size = get<uint32_t>(a + 0x40);
        b.unk_48 = get<uint16_t>(a + 0x48);
        b.unk_4a = get<uint8_t>(a + 0x4a);
        b.field_alignment = get<uint32_t>(a + 0x88);
    });
}
void cull_occluder_rect_mode1(const void* projection, OccluderRect& rect, const float v[3]) {
    const Log& e = call(S_RECT1, {(uint64_t)(uintptr_t)projection, bits(v), bits(v + 2, 4)});
    std::memcpy(&rect, e.out, 16);
}
void cull_occluder_rect_mode2(const void* projection, OccluderRect& rect, const float v[3], const float rxyz[3]) {
    const Log& e = call(S_RECT2, {(uint64_t)(uintptr_t)projection, bits(v), bits(v + 2, 4), bits(rxyz),
                                  bits(rxyz + 2, 4)});
    std::memcpy(&rect, e.out, 16);
}
}  // namespace hr::port::cull

namespace hr::port::lod {
uint64_t os_get_tls_value(uint32_t slot) { return call(S_TLS, {slot}).r; }
int32_t call_owner_lod_function(uint64_t fn, const SceneLodSettings* owner, InstanceViewRecord* rec,
                                const LodQuery* q) {
    const uint32_t id = fn == STUB + 0x10 * S_OWNER0 ? S_OWNER0 : S_OWNER1;
    return (int32_t)call(id, {owner ? kD + 0x1a000 : 0, rec_addr(rec), (uint64_t)(uintptr_t)q->lod_table,
                              g_cams.addr(reinterpret_cast<const ViewCamera*>(q->camera)), bits(q->sphere),
                              bits(q->sphere + 2), q->owner ? kD + 0x1a000 : 0,
                              (uint64_t)q->view_index | (uint64_t)q->occluder_bits << 32,
                              (uint64_t)(uint32_t)q->min_lod | (uint64_t)(uint32_t)q->lod_count << 32,
                              bits(&q->view_depth_limit, 4),
                              g_inst.addr(static_cast<const Instance*>(q->subject)), q->subject_is_instance})
        .r;
}
}  // namespace hr::port::lod

namespace hr::port::param {
const ParamNode* cast_param_object(const void* object, const ParamTypeId& type) {
    return load_node(call(S_CAST, {(uint64_t)(uintptr_t)object, (uint64_t)(uintptr_t)type.id}).r);
}
}  // namespace hr::port::param

namespace {

void load_block(QueryBlock& b, uint64_t a, QueryPool& pool) {
    b.report_bytes = get<uint32_t>(a + 0x08);
    b.slots_per_row = get<uint16_t>(a + 0x0c);
    b.unk_0e = get<uint8_t>(a + 0x0e);
    b.row = get<uint8_t>(a + 0x0f);
    b.state = get<uint8_t>(a + 0x11);
    b.flag_count = get<uint32_t>(a + 0x18);
    b.slot_flags = ptr<uint8_t>(get<uint64_t>(a + 0x20));
    b.slot_total = get<uint32_t>(a + 0x28);
    b.issue_frame = get<uint32_t>(a + 0x2c);
    b.report_offset = get<uint64_t>(a + 0x30);
    b.pool_word = get<uint32_t>(a + 0x38);
    b.memory = load_mp(get<uint64_t>(a + 0x40));
    const uint64_t s = get<uint64_t>(a + 0x48);
    b.report_source = s == POOL + 0x28 ? &pool.source : nullptr;
    if (s && s != POOL + 0x28) std::exit(2);
}

void store_block(const QueryBlock& b, uint64_t a, const QueryPool& pool) {
    put(a + 0x08, b.report_bytes);
    put(a + 0x0c, b.slots_per_row);
    put(a + 0x0e, b.unk_0e);
    put(a + 0x0f, b.row);
    put(a + 0x11, b.state);
    put(a + 0x18, b.flag_count);
    put(a + 0x20, (uint64_t)(uintptr_t)b.slot_flags);
    put(a + 0x28, b.slot_total);
    put(a + 0x2c, b.issue_frame);
    put(a + 0x30, b.report_offset);
    put(a + 0x38, b.pool_word);
    put(a + 0x40, g_mps.addr(b.memory));
    put(a + 0x48, b.report_source == &pool.source ? POOL + 0x28 : b.report_source ? ~0ull : 0);
}

struct State {
    InstanceCullModel model;
    CameraIndexParams params;
    InstanceSet set;
    std::vector<Instance*> instances;
    ViewCullRecord rec;
    CullView view;
    ModelCullParams mparams;
    const ViewCamera* cameras[28] = {};
    Occluder occ;
    std::vector<OccluderDepthCell> dcells;
    std::vector<OccluderPyramidCell> pcells;
    std::vector<OccluderLevel> levels;
    lod::SceneLodSettings scene;
    lod::LodOwnerVtable svt;
    lod::SceneParams sparams;
    ReadbackSet readback;
    std::vector<ReadbackRecord> records;
    CascadeContext cascades;
    std::vector<CascadeSet> sets;
    std::vector<CascadePlanes> planes;
    QueryPool pool;
    QueryAllocGlobals alloc;
};

using Call = uint32_t (*)(uint32_t, const InstanceCullArgs&, const lod::LodGlobals&, const CullGlobals&,
                         const QueryGlobals&);

uint32_t run_case(Call fn, uint32_t entry, const uint64_t* args, uint8_t ownerless, uint32_t arena_tls) {
    for (auto* c : {&g_cams}) c->clear();
    g_inst.clear(), g_inst_extra.clear(), g_res.clear(), g_slots.clear(), g_owners.clear(), g_handles.clear();
    g_deps.clear(), g_states.clear(), g_units.clear(), g_uparams.clear(), g_lodparams.clear(), g_nodes.clear();
    g_links.clear(), g_qobjs.clear(), g_queues.clear(), g_qentries.clear(), g_lodbufs.clear(), g_lbvt.clear();
    g_mps.clear(), g_mpbase.clear();
    static State s;
    s = State{};
    const uint64_t m = args[0];
    // the model
    s.model.query_flags = get<uint16_t>(m + 0x12);
    s.model.lod_count = get<uint8_t>(m + 0x17);
    s.params.camera_index = get<uint8_t>(get<uint64_t>(m + 0x38) + 0x22);
    s.model.params = &s.params;
    s.model.lod_tables = ptr<const uint8_t>(get<uint64_t>(m + 0x40));
    const uint64_t is = get<uint64_t>(m + 0x48);
    const uint32_t n = get<uint16_t>(is + 0x24);
    for (uint32_t i = 0; i < n; i++) s.instances.push_back(load_inst(get<uint64_t>(get<uint64_t>(is + 0x10) + 8 * i)));
    s.set.instances = s.instances.data();
    s.set.instance_count = (uint16_t)n;
    s.set.view_count = get<uint32_t>(is + 0x30);
    static_assert(sizeof(VisibleList) == 0x10 && sizeof(VisibleEntry) == 0x28 && sizeof(ArenaSlot) == 0x18);
    s.set.visible_lists = ptr<VisibleList>(get<uint64_t>(is + 0x38));
    s.model.instance_set = &s.set;
    const uint64_t S = get<uint64_t>(m + 0x88);
    if (S) {
        const uint64_t vt = get<uint64_t>(S);
        s.svt.vfunc0 = get<uint64_t>(vt), s.svt.vfunc1 = get<uint64_t>(vt + 8);
        s.scene.vtable = &s.svt;
        s.sparams.model_lod_param = load_node(get<uint64_t>(get<uint64_t>(S + 0xd50) + 0x150));
        s.scene.params = &s.sparams;
        s.scene.distance_offset = get<float>(S + 0xd84);
        s.scene.fovy = get<float>(S + 0xd88);
        s.scene.distance_limit = get<float>(S + 0xd8c);
        s.scene.start_scale = get<float>(S + 0xd90);
        s.scene.render_flags = get<uint64_t>(S + 0xe20);
        s.scene.lod_flags = get<uint32_t>(S + 0xe30);
        s.scene.forced_max_kinds = get<uint8_t>(S + 0xe36);
        s.scene.screen_height = get<float>(S + 0x1510);
        s.scene.screen_scale = get<float>(S + 0x1514);
        std::memcpy(s.scene.kind_size_factor, ptr<void>(S + 0x1518), 16);
        s.model.lod_owner = &s.scene;
    }
    s.model.query_object = ptr<const void>(m + 0x90);
    // R and the view
    const uint64_t r = args[1];
    const uint64_t v = get<uint64_t>(r);
    s.view.view_index = get<uint16_t>(v);
    s.view.flags = get<uint8_t>(v + 2);
    s.view.unk_03 = get<uint8_t>(v + 3);
    s.view.near_flag_depth = get<float>(v + 4);
    s.view.view_depth_limit = get<float>(v + 8);
    s.view.cull_bits = get<uint32_t>(v + 0x10);
    for (int k = 0; k < 4; k++) s.cameras[k] = load_cam(get<uint64_t>(v + 0x18 + 8 * k));
    s.view.cameras = s.cameras;
    s.view.second_camera = s.cameras[3];
    const uint64_t o = get<uint64_t>(v + 0x818);
    if (o) {
        Occluder& O = s.occ;
        O.flags = get<uint32_t>(o);
        O.projection = ptr<const void>(o + 0x5a0);
        O.depth_row_stride = get<int32_t>(o + 0x5c0);
        O.depth_floor = get<float>(o + 0x5c8);
        O.grid_nx_minus_1 = get<uint16_t>(o + 0x5d0);
        O.grid_ny_minus_1 = get<uint16_t>(o + 0x5d2);
        std::memcpy(O.projection_scale, ptr<void>(o + 0x5d4), 8);
        std::memcpy(O.projection_offset, ptr<void>(o + 0x5dc), 8);
        const uint64_t dc = get<uint64_t>(o + 0x668);
        for (int i = 0; i < 0x400; i++) s.dcells.push_back({get<float>(dc + 8 * i), get<uint8_t>(dc + 8 * i + 7)});
        O.depth_cells = s.dcells.data();
        O.skip_depth = get<float>(o + 0x6a0);
        O.pyramid_cell_count = get<uint32_t>(o + 0x6b0);
        const uint64_t pc = get<uint64_t>(o + 0x6b8);
        for (int i = 0; i < 0x200; i++)
            s.pcells.push_back({get<float>(pc + 12 * i), get<float>(pc + 12 * i + 4), get<uint8_t>(pc + 12 * i + 8)});
        O.pyramid_cells = s.pcells.data();
        O.level_count = get<uint32_t>(o + 0x6c0);
        const uint64_t lv = get<uint64_t>(o + 0x6c8);
        for (int i = 0; i < 8; i++) s.levels.push_back({get<uint16_t>(lv + 6 * i), get<uint16_t>(lv + 6 * i + 4)});
        O.levels = s.levels.data();
        O.top_level = get<uint8_t>(o + 0x6da);
        O.projection_mode = OccluderProjection{get<uint8_t>(o + 0x6de)};
        s.view.occluder = &s.occ;
    }
    s.rec.view = &s.view;
    const uint64_t mp = get<uint64_t>(r + 8);
    s.mparams.camera_index = get<uint8_t>(mp + 0x22);
    s.mparams.lod_bias = get<uint8_t>(mp + 0x23);
    s.mparams.flags = get<uint8_t>(mp + 0x24);
    s.mparams.cull_bits = get<uint32_t>(mp + 0x2c);
    s.mparams.unk_31 = get<uint8_t>(mp + 0x31);
    s.rec.model_params = &s.mparams;
    s.rec.mask = get<uint32_t>(r + 0x10);
    s.rec.unk_14 = get<uint32_t>(r + 0x14);
    s.rec.unk_18 = get<uint8_t>(r + 0x18);
    s.rec.biased_lod = get<uint8_t>(r + 0x19);
    s.rec.lod = get<uint8_t>(r + 0x1a);
    s.rec.flags = get<uint8_t>(r + 0x1b);
    s.rec.max_depth = get<float>(r + 0x1c);
    s.rec.fade = get<float>(r + 0x20);
    s.rec.full_mask = get<uint32_t>(r + 0x24);
    s.rec.screen_size = get<float>(r + 0x28);
    s.rec.min_lod = get<uint8_t>(r + 0x2c);
    s.rec.occluder_bits = get<uint32_t>(r + 0x30);
    // K: the read-back records and the cascade context
    const uint64_t k = args[3];
    s.readback.record_count = get<uint32_t>(k + 0x130);
    // the records at [K+0x138], 0x5548 each; four queues inline in each at +0x54e8
    static ReadbackQueue queues[3][4];
    const uint64_t recs = get<uint64_t>(k + 0x138);
    const uint32_t nrec = s.readback.record_count ? s.readback.record_count : 1;
    if (nrec > 3) std::exit(2);
    for (uint32_t i = 0; i < nrec; i++) {
        const uint64_t a = recs + 0x5548 * (uint64_t)i;
        ReadbackRecord e;
        e.flags = get<uint16_t>(a + 0x54dc);
        e.queue_index = get<uint8_t>(a + 0x54e1);
        for (int q = 0; q < 4; q++) {
            const uint64_t qa = a + 0x54e8 + 0x18 * q;
            ReadbackQueue& Q = queues[i][q];
            Q = ReadbackQueue{};
            Q.capacity = get<uint32_t>(qa);
            Q.counter = get<uint32_t>(qa + 0x10);
            std::vector<ReadbackEntry>& es = g_qentries[&Q];
            es.assign(16, ReadbackEntry{});
            for (auto& x : es) x.subject = kNoSubject;
            Q.entries = es.data();
        }
        e.queues = queues[i];
        s.records.push_back(e);
    }
    s.readback.records = s.records.data();
    const uint64_t C = k + 0xae0;
    s.cascades.set_count = get<uint32_t>(C + 0x278);
    const uint64_t sets = get<uint64_t>(C + 0x280);
    s.planes.resize(8);
    for (int i = 0; i < 2; i++) {
        CascadeSet cs;
        const uint64_t a = sets + 0x15d0 * i;
        cs.cascade_count = get<uint32_t>(a + 0x250);
        cs.planes_count = get<uint32_t>(a + 0x388);
        const uint64_t pl = get<uint64_t>(a + 0x390);
        for (int e = 0; e < 4; e++) {
            CascadePlanes& p = s.planes[4 * i + e];
            p.plane_count = get<uint32_t>(pl + 0x628 * e + 0x490);
            p.planes = ptr<const float[4]>(pl + 0x628 * e + 0x494);
        }
        cs.cascade_planes = &s.planes[4 * i];
        s.sets.push_back(cs);
    }
    s.cascades.sets = s.sets.data();
    s.cascades.skip_limits = ptr<const float>(C + 0x2a8);
    // the query pool
    QueryPool& P = s.pool;
    P.capacity = get<uint32_t>(POOL + 0x08);
    for (int i = 0; i < 3; i++) P.frame_cursor[i] = get<uint32_t>(POOL + 0x0c + 4 * i);
    P.cursor = get<uint32_t>(POOL + 0x18);
    P.allocated_slots = get<uint32_t>(POOL + 0x20);
    P.source.base_offset = get<uint64_t>(POOL + 0x30);
    P.source.memory = load_mp(get<uint64_t>(POOL + 0x38));
    P.flag_capacity = get<uint32_t>(POOL + 0x68);
    P.flags = ptr<uint8_t>(get<uint64_t>(POOL + 0x70));
    P.block_ring_size = get<uint32_t>(POOL + 0xd8);
    for (int i = 0; i < 3; i++) P.block_mark[i] = get<uint32_t>(POOL + 0xdc + 4 * i);
    P.block_index = get<uint32_t>(POOL + 0xe8);
    P.status = get<uint32_t>(POOL + 0xec);
    P.allocation_count = get<uint32_t>(POOL + 0xf0);
    P.block_count = get<uint32_t>(POOL + 0x128);
    if (get<uint64_t>(POOL + 0x130) != BLOCKS) std::exit(2);
    for (int i = 0; i < 8; i++) load_block(g_blocks[i], BLOCKS + 0x80 * i, P);
    P.blocks = g_blocks;
    P.frame_slot = get<uint32_t>(POOL + 0x138);
    const uint32_t frame = get<uint32_t>(get<uint64_t>(0) == 0 ? FRAME + 0xc : FRAME + 0xc);
    s.alloc.device = get<uint64_t>(DEVICE + 0x170);
    s.alloc.live_buffers = ptr<uint32_t>(LIVE + 0xd34);
    s.alloc.frame = frame;

    Hooks hooks;
    lod::LodGlobals lg;
    lg.ownerless_distance_rule = ownerless;
    lg.scene_vfunc0 = kSceneVf0;
    lg.scene_vfunc1 = kSceneVf1;
    lg.loader_tls_low = get<uint64_t>(TLSR + 0x98);
    lg.loader_tls_high = get<uint64_t>(TLSR + 0xa0);
    lg.tls_slot = get<uint32_t>(TLSS + 0x48);
    lg.param_type.id = ptr<const void>(kParamType);
    CullGlobals cg;
    const int32_t arena = (int32_t)args[5];
    cg.arena_cursor = ptr<VisibleEntry>(get<uint64_t>(ARENA + 0x18 * (int64_t)arena + 0x10));
    cg.frame_parity = frame;
    cg.lod_flush.default_alignment_fn = kDefaultAlign;
    cg.lod_flush.field_alignment_fn = kFieldAlign;
    cg.lod_flush.lod_member_offset = get<uint32_t>(get<uint64_t>(get<uint64_t>(MEMBER + 0xa0)) + 0x64);
    cg.arena.slots = ptr<ArenaSlot>(ARENA);
    cg.arena.core_tls_slot = arena_tls;
    cg.hooks = &hooks;
    QueryGlobals qg;
    qg.frame = frame;
    qg.pool = &P;
    qg.alloc = &s.alloc;
    qg.hooks = &hooks;
    InstanceCullArgs a;
    a.model = &s.model;
    a.self = ptr<const void>(m);
    a.record = &s.rec;
    a.count = (int32_t)args[2];
    a.readback = &s.readback;
    a.cascades = &s.cascades;
    a.flags = (uint32_t)args[4];
    a.arena = arena;

    const uint32_t res = fn(entry, a, lg, cg, qg);

    // write back
    put(r + 0x10, s.rec.mask);
    put(r + 0x14, s.rec.unk_14);
    put(r + 0x18, s.rec.unk_18);
    put(r + 0x19, s.rec.biased_lod);
    put(r + 0x1a, s.rec.lod);
    put(r + 0x1b, s.rec.flags);
    put(r + 0x1c, s.rec.max_depth);
    put(r + 0x20, s.rec.fade);
    put(r + 0x24, s.rec.full_mask);
    put(r + 0x28, s.rec.screen_size);
    put(r + 0x2c, s.rec.min_lod);
    put(r + 0x30, s.rec.occluder_bits);
    for (auto& [ia, I] : g_inst.by_addr) {
        put(ia + 0x6c, I->lod_nibbles);
        put(ia + 0x78, I->unk_78);
        put(ia + 0x86, I->flags);
        InstanceExtra& x = g_inst_extra[I.get()];
        for (int v = 0; v < 8; v++) {
            const uint64_t ra = x.recs_addr + 0x40 * v;
            const InstanceViewRecord& e = x.recs[v];
            put(ra + 0x08, e.visibility_mask);
            put(ra + 0x0c, e.screen_size);
            put(ra + 0x10, e.view_depth);
            put(ra + 0x14, e.lod);
            put(ra + 0x15, e.occluder_bits);
            put(ra + 0x18, e.query_block);
            put(ra + 0x28, e.query_slot_count);
            const QueryRecordTail& t = x.tails[v];
            put(ra + 0x20, t.previous_block);
            put(ra + 0x2c, t.previous_slot_count);
            put(ra + 0x30, t.result_sum);
            put(ra + 0x38, t.result_ratio);
            put(ra + 0x3c, t.readback_frame);
        }
    }
    for (auto& [qa2, q] : g_qobjs.by_addr) {
        put(qa2 + 0x24, q->passed_views);
        put(qa2 + 0x28, q->passed_views_second);
    }
    for (uint32_t i = 0; i < nrec; i++)
        for (int q = 0; q < 4; q++) {
            const uint64_t qa = recs + 0x5548 * (uint64_t)i + 0x54e8 + 0x18 * q;
            const ReadbackQueue& Q = queues[i][q];
            put(qa, Q.capacity);
            put(qa + 0x10, Q.counter);
            const uint64_t ea = get<uint64_t>(qa + 8);
            const std::vector<ReadbackEntry>& es = g_qentries[&Q];
            for (size_t j = 0; j < es.size(); j++) {
                if (es[j].subject == kNoSubject) continue;
                put(ea + 0x10 * j, es[j].kind);
                put(ea + 0x10 * j + 8, g_inst.addr(static_cast<const Instance*>(es[j].subject)));
            }
        }
    put(POOL + 0x08, P.capacity);
    for (int i = 0; i < 3; i++) put(POOL + 0x0c + 4 * i, P.frame_cursor[i]);
    put(POOL + 0x18, P.cursor);
    put(POOL + 0x20, P.allocated_slots);
    put(POOL + 0x30, P.source.base_offset);
    put(POOL + 0x38, g_mps.addr(P.source.memory));
    put(POOL + 0x68, P.flag_capacity);
    put(POOL + 0x70, (uint64_t)(uintptr_t)P.flags);
    put(POOL + 0xd8, P.block_ring_size);
    for (int i = 0; i < 3; i++) put(POOL + 0xdc + 4 * i, P.block_mark[i]);
    put(POOL + 0xe8, P.block_index);
    put(POOL + 0xec, P.status);
    put(POOL + 0xf0, P.allocation_count);
    put(POOL + 0x128, P.block_count);
    put(POOL + 0x138, P.frame_slot);
    for (int i = 0; i < 8; i++) store_block(g_blocks[i], BLOCKS + 0x80 * i, P);
    return res;
}

struct Seg {
    uint32_t off;
    std::vector<uint8_t> b;
};

}  // namespace

// ---- the port's mutants: the port's sources compiled again in a namespace of their own with one identifier
// redefined (the namespace's using-directives reach the real port for everything the included files do not define)
#define MUTANT_PROLOGUE                                                                                       \
    namespace hr::port { using namespace ::hr::port; }                                                       \
    namespace hr::port::cull { using namespace ::hr::port::cull; }                                           \
    namespace hr::port::lod { using namespace ::hr::port::lod; }
#define MUT_CALL(m) &m::hr::port::cull::cull_instances_view_call
namespace m0 { MUTANT_PROLOGUE
#define kReadbackRequested 0x400u
#include "port/cull/instances_view.cpp"
#undef kReadbackRequested
}
namespace m1 { MUTANT_PROLOGUE
#define near_distance inv_tan_half_fovy
#include "port/cull/instances_view.cpp"
#undef near_distance
}
namespace m2 { MUTANT_PROLOGUE
#define cull_visible_list_add(L, I, v, m, l) ::hr::port::cull::cull_visible_list_add(L, I, v, m, 0)
#include "port/cull/instances_view.cpp"
#undef cull_visible_list_add
}
namespace m3 { MUTANT_PROLOGUE
#define kContextHadFlaggedInstance 0u
#include "port/cull/instances_view.cpp"
#undef kContextHadFlaggedInstance
}
namespace m4 { MUTANT_PROLOGUE
#define skip_depth depth_floor
#include "port/cull/instances_view.cpp"
#undef skip_depth
}
namespace m5 { MUTANT_PROLOGUE
#define cull_cascade_mask_instance(...) (void)0
#include "port/cull/instances_view.cpp"
#undef cull_cascade_mask_instance
}
// (the functions of a second file renamed: the real ones would join by argument-dependent lookup)
namespace m6 { MUTANT_PROLOGUE
namespace hr::port::cull {
uint32_t cull_occluder_sphere_test_mut(const Occluder&, const float v[3], float, float, const OccluderRect& = {});
}
#define cull_occluder_sphere_test cull_occluder_sphere_test_mut
#define projection_scale projection_offset
#include "port/cull/occluder_sphere.cpp"
#undef projection_scale
#include "port/cull/instances_view.cpp"
#undef cull_occluder_sphere_test
}
namespace m7 { MUTANT_PROLOGUE
#define cube_sphere_in cube_sphere_in_mut
#define model_cube_cull model_cube_cull_mut
#define cull_query_rotate cull_query_rotate_mut
#define cull_visible_list_add cull_visible_list_add_mut
#define kQueryReadbackLatency 1u
#include "port/cull/visible_list.cpp"
#undef kQueryReadbackLatency
#include "port/cull/instances_view.cpp"
#undef cube_sphere_in
#undef model_cube_cull
#undef cull_query_rotate
#undef cull_visible_list_add
}
namespace m8 { MUTANT_PROLOGUE
#define resource_ready resource_ready_mut
#define scene_lod_rule scene_lod_rule_mut
#define choose_instance_lod choose_instance_lod_mut
#define forced_lod raise_start
#include "port/lod/instance_lod.cpp"
#undef forced_lod
#include "port/cull/instances_view.cpp"
#undef resource_ready
#undef scene_lod_rule
#undef choose_instance_lod
}

namespace {
struct Mutant {
    const char* what;
    Call fn;
    uint32_t entries;   // 1: entry 79, 2: entry 111 (the entries whose code has the mutated part)
};
const Mutant kMutants[] = {
    {"instances_view: kReadbackRequested 0x400", MUT_CALL(m0), 3},
    {"instances_view: near_distance as inv_tan_half_fovy", MUT_CALL(m1), 3},
    {"instances_view: visible list LOD 0", MUT_CALL(m2), 3},
    {"instances_view: no flagged-instance context bit", MUT_CALL(m3), 3},
    {"instances_view: skip_depth as depth_floor", MUT_CALL(m4), 3},
    {"instances_view: no cascade mask", MUT_CALL(m5), 2},
    {"occluder_sphere: projection_scale as projection_offset", MUT_CALL(m6), 3},
    {"visible_list: read-back latency 1", MUT_CALL(m7), 3},
    {"instance_lod: forced_lod as raise_start", MUT_CALL(m8), 3},
};
}  // namespace

namespace {
struct Case {
    uint64_t args[6];
    uint8_t ownerless;
    uint32_t arena_tls;
    std::vector<Seg> before, after;
    uint64_t x0;
    std::vector<Log> log;
};

uint32_t check(const std::vector<Case>& cases, uint32_t entry, Call fn, bool print) {
    uint8_t* data = ptr<uint8_t>(kD);
    static std::vector<uint8_t> expect(kRegion);
    uint32_t bad = 0;
    for (size_t c = 0; c < cases.size(); c++) {
        const Case& k = cases[c];
        std::memset(data, 0, kRegion);
        for (const Seg& s : k.before) std::memcpy(data + s.off, s.b.data(), s.b.size());
        std::memcpy(expect.data(), data, kRegion);
        for (const Seg& s : k.after) std::memcpy(expect.data() + s.off, s.b.data(), s.b.size());
        g_elog = k.log;
        g_plog.clear(), g_at = 0, g_bad = false;
        const uint32_t res = run_case(fn, entry, k.args, k.ownerless, k.arena_tls);
        bool ok = !g_bad && g_at == g_elog.size() && res == k.x0;
        size_t first = kRegion;
        for (size_t i = 0; i < kRegion; i++)
            if (data[i] != expect[i]) { first = i; break; }
        ok = ok && first == kRegion;
        if (ok) continue;
        if (print && bad < 10) {
            std::printf("case %zu: x0 %llx port %x; log %zu (matched %zu) / port %zu", c, (unsigned long long)k.x0, res,
                        g_elog.size(), g_at, g_plog.size());
            if (first < kRegion)
                std::printf("; region +%#zx: port %02x engine %02x", first, data[first], expect[first]);
            std::printf("\n");
            for (size_t o = first & ~(size_t)15, shown = 0; o < kRegion && shown < 8; o += 16) {
                if (!std::memcmp(data + o, expect.data() + o, 16)) continue;
                shown++;
                std::printf("  +%#zx engine", o);
                for (int j = 0; j < 16; j++) std::printf(" %02x", expect[o + j]);
                std::printf("\n  +%#zx port  ", o);
                for (int j = 0; j < 16; j++) std::printf(" %02x", data[o + j]);
                std::printf("\n");
            }
            for (size_t i = 0; i < std::max(g_elog.size(), g_plog.size()) && i < 40; i++) {
                auto pr = [](const char* w, const std::vector<Log>& L, size_t i) {
                    if (i >= L.size()) return;
                    std::printf("  %s %-6s", w, kName[L[i].id]);
                    for (int j = 0; j < 12; j++) std::printf(" %llx", (unsigned long long)L[i].a[j]);
                    std::printf(" -> %llx\n", (unsigned long long)L[i].r);
                };
                if (i < g_elog.size() && i < g_plog.size() && g_elog[i].id == g_plog[i].id &&
                    !std::memcmp(g_elog[i].a, g_plog[i].a, 96))
                    continue;
                pr("engine", g_elog, i);
                pr("port  ", g_plog, i);
            }
        }
        bad++;
        if (!print) return bad;   // a mutant: one difference is enough
    }
    return bad;
}
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    setvbuf(stdout, nullptr, _IOLBF, 0);
    uint8_t* data = ptr<uint8_t>(kD);
    if (mmap(data, kRegion, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) !=
        (void*)data) {
        std::perror("mmap");
        return 2;
    }
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    auto rd = [&](void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); };
    auto rd_segs = [&](std::vector<Seg>& v) {
        uint32_t ns;
        rd(&ns, 4);
        v.resize(ns);
        for (Seg& s : v) {
            uint32_t len;
            rd(&s.off, 4), rd(&len, 4);
            s.b.resize(len);
            rd(s.b.data(), len);
        }
    };
    uint32_t n, entry;
    rd(&n, 4), rd(&entry, 4);
    std::vector<Case> cases(n);
    uint64_t calls = 0, visible = 0;
    for (Case& k : cases) {
        rd(k.args, 48), rd(&k.ownerless, 1), rd(&k.arena_tls, 4);
        rd_segs(k.before);
        uint32_t nl;
        rd(&k.x0, 8), rd(&nl, 4);
        k.log.resize(nl);
        for (Log& e : k.log) rd(&e.id, 4), rd(e.a, 96), rd(&e.r, 8), rd(e.out, 16);
        rd_segs(k.after);
        calls += nl, visible += k.x0 & 1;
    }
    const uint32_t bad = check(cases, entry, &cull_instances_view_call, true);
    std::printf("entry %u: %llu hook calls, %llu visible; %u cases, %u differ\n", entry, (unsigned long long)calls,
                (unsigned long long)visible, n, bad);
    // the mutants, each in a child process (a crash or a hang counts as caught)
    const uint32_t which = entry == 79 ? 1u : 2u;
    uint32_t caught = 0, planted = 0;
    for (const Mutant& m : kMutants) {
        if (!(m.entries & which)) continue;
        planted++;
        std::fflush(stdout);
        const pid_t pid = fork();
        if (pid == 0) {
            alarm(60);
            _exit(check(cases, entry, m.fn, false) != 0 ? 1 : 0);
        }
        int st = 0;
        waitpid(pid, &st, 0);
        const bool c = !WIFEXITED(st) || WEXITSTATUS(st) == 1;
        caught += c;
        if (!c) std::printf("mutant not caught: %s\n", m.what);
        else if (!WIFEXITED(st)) std::printf("mutant ended abnormally (caught): %s\n", m.what);
    }
    std::printf("mutations: %u / %u\n", caught, planted);
    return bad != 0;
}
