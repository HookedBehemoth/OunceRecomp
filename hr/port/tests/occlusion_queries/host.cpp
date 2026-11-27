// The host side of tests/occlusion_queries: reads emu.py's cases, builds render/occlusion_depth.h's query inputs from each
// case's data region at the engine's offsets (the mark bytes and Q+0x70 in place), runs occlusion_queries (kind 0) or
// occlusion_query_draw (kind 1) with hooks that log the engine's calls in the stubs' form, and compares the logs value
// by value, the result and the bytes written (w[S], b[Q+0x70], the mark bytes).
// Usage: host <cases.bin>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <stdexcept>
#include <vector>

#include "port/render/occlusion_depth.h"
#include "port/render/occlusion_gated_draw.h"
#include "port/render/ubo_object_bind.h"

using namespace hr::port::render;

namespace {
constexpr uint64_t kData = 0x10000000, kDataSize = 0x80000, kStubs = 0x30000000;
constexpr uint64_t M64 = ~0ull;
struct Entry {
    uint32_t id;
    std::vector<uint64_t> v;
    bool operator==(const Entry&) const = default;
};
std::vector<Entry> g_log;
std::map<const void*, uint64_t> g_addr;   // a built object -> its guest address
std::vector<uint8_t> g_mem(kDataSize);   // the data region after the case's chunks
uint8_t* at(uint64_t a) {
    if (a < kData || a >= kData + kDataSize) throw std::runtime_error("address outside the data region");
    return &g_mem[a - kData];
}
uint64_t rd(uint64_t a, int n) {
    uint64_t v = 0;
    for (int i = 0; i < n; i++) v |= (uint64_t)*at(a + i) << (8 * i);
    return v;
}
uint64_t q(uint64_t a) { return rd(a, 8); }
uint32_t w(uint64_t a) { return (uint32_t)rd(a, 4); }
uint64_t gaddr(uint64_t x) { return (x * 0x9E3779B97F4A7C15ull) ^ (x >> 7) ^ 0x5bd1e995ull; }
uint8_t state_pattern(int i) { return (uint8_t)(i * 37 + 11); }
uint32_t fbits(float f) { uint32_t u; std::memcpy(&u, &f, 4); return u; }

std::map<uint64_t, UniformObjectVtable> g_vt;
UniformObject object_at(uint64_t a) {
    UniformObject o;
    const uint64_t v = q(a);
    auto [it, fresh] = g_vt.try_emplace(v);
    if (fresh && v) it->second.alignment = q(v + 0x28), it->second.bind = q(v + 0x50);
    o.vtable = &it->second;
    o.size = w(a + 0x40);
    o.element_count = (uint16_t)rd(a + 0x48, 2);
    o.copies = (uint8_t)rd(a + 0x4a, 1);
    o.base_address = q(a + 0x80);
    o.storage_alignment = w(a + 0x88);
    return o;
}

/// Program objects by guest address (one host object per address, so the port's pointer compares are the engine's)
struct Words {
    uint32_t u[24] = {}, s[24] = {};
};
std::map<uint64_t, Words> g_words;
std::map<uint64_t, OcclusionProgram*> g_progs;
std::vector<OcclusionProgram*> g_owned;
void prog_fill(OcclusionProgram& p, uint64_t a) {
    Words& wd = g_words[a];
    for (int i = 0; i < 24; i++) wd.u[i] = w(q(a + 0x50) + 4 * i), wd.s[i] = w(q(a + 0x60) + 4 * i);
    p.uniform_count = w(a + 0x48), p.uniform_locations = wd.u;
    p.storage_count = w(a + 0x58), p.storage_locations = wd.s;
    g_addr[&p] = a;
    g_progs[a] = &p;
}
const OcclusionProgram* prog_at(uint64_t a) {
    if (!a) return nullptr;
    if (auto it = g_progs.find(a); it != g_progs.end()) return it->second;
    OcclusionProgram* p = new OcclusionProgram;
    g_owned.push_back(p);
    prog_fill(*p, a);
    return p;
}
void reset_case() {
    g_addr.clear(), g_vt.clear(), g_words.clear(), g_progs.clear();
    for (OcclusionProgram* p : g_owned) delete p;
    g_owned.clear();
    g_log.clear();
}
void log(uint32_t id, std::vector<uint64_t> v) { g_log.push_back({id, std::move(v)}); }

struct CaseFile {
    FILE* f;
    void get(void* p, size_t n) { if (std::fread(p, 1, n, f) != n) throw std::runtime_error("short read"); }
    std::vector<uint64_t> params;
    std::vector<Entry> want;
    void next() {
        uint32_t nc = 0;
        get(&nc, 4);
        std::memset(g_mem.data(), 0, g_mem.size());
        for (uint32_t i = 0; i < nc; i++) {
            uint64_t a = 0;
            uint32_t len = 0;
            get(&a, 8), get(&len, 4);
            std::vector<uint8_t> b(len);
            get(b.data(), len);
            std::memcpy(at(a), b.data(), len);
        }
        uint32_t k = 0;
        get(&k, 4);
        params.resize(k);
        get(params.data(), 8 * k);
        uint32_t ll = 0;
        get(&ll, 4);
        std::vector<uint8_t> lb(ll);
        get(lb.data(), ll);
        want.clear();
        for (size_t o = 0; o < ll;) {
            Entry e;
            uint32_t n = 0;
            std::memcpy(&e.id, &lb[o], 4), std::memcpy(&n, &lb[o + 4], 4), o += 8;
            e.v.resize(n);
            std::memcpy(e.v.data(), &lb[o], 8 * n), o += 8 * n;
            want.push_back(std::move(e));
        }
    }
};
void print_diff(uint32_t ci, const std::vector<Entry>& want, const std::vector<Entry>& got) {
    std::printf("case %u differs: engine %zu calls, port %zu\n", ci, want.size(), got.size());
    for (size_t i = 0; i < std::max(want.size(), got.size()); i++) {
        auto pr = [](const std::vector<Entry>& l, size_t i) {
            if (i >= l.size()) return std::printf(" -");
            std::printf(" %u:", l[i].id);
            for (uint64_t v : l[i].v) std::printf(" %llx", (unsigned long long)v);
            return 0;
        };
        std::printf("  [%zu] engine", i), pr(want, i), std::printf(" | port"), pr(got, i), std::printf("\n");
    }
}
}  // namespace

namespace hr::port::render {
const UniformObject* uniform_object_from_handle(uint64_t) { std::abort(); }
uint32_t uniform_object_alignment(uint64_t, const UniformObject*) { std::abort(); }
void uniform_object_bind(uint64_t function, const UniformObject* obj, uint64_t cmd, ShaderStage stage, int32_t slot,
                         uint64_t address, uint64_t size) {
    if (function != kStubs + 16 * 9) std::abort();
    log(9, {g_addr.at(obj), cmd, (uint32_t)stage, (uint32_t)slot, address, size});
}
void command_bind_uniform_buffer(uint64_t cmd, ShaderStage stage, int32_t slot, uint64_t address, uint64_t size) {
    log(1, {cmd, (uint32_t)stage, (uint32_t)slot, address, size});
}
void command_bind_storage_buffer(uint64_t cmd, ShaderStage stage, int32_t slot, uint64_t address, uint64_t size) {
    log(2, {cmd, (uint32_t)stage, (uint32_t)slot, address, size});
}
}  // namespace hr::port::render

namespace {
struct Case {
    uint64_t holder, S, set, mesh, quad;
    std::vector<uint64_t> objs;
};
Case g_c;
uint64_t cmd() { return q(g_c.holder + 0xd8); }

struct Hooks final : OcclusionQueryHooks {
    void draw_state(const OcclusionDrawState& s) override {
        uint8_t b[0x70];
        for (int i = 0; i < 0x70; i++) b[i] = state_pattern(i);
        std::memcpy(b, &s.h00, 2);
        if (s.set_w04) std::memcpy(b + 4, &s.w04, 4);
        std::memcpy(b + 0x1c, &s.w1c, 4);
        if (s.set_b6e) b[0x6e] = s.b6e;
        log(15, {});
        std::vector<uint64_t> v{g_c.holder};
        for (int i = 0; i < 14; i++) { uint64_t x; std::memcpy(&x, b + 8 * i, 8); v.push_back(x); }
        log(16, v);
    }
    void point_size(float s) override { log(21, {cmd(), fbits(s)}); }
    void reset_counter() override { log(22, {cmd(), 1}); }
    bool test(uint32_t i, const OcclusionQueryView& v) override {
        log(25, {g_c.objs.at(i), g_addr.at(&v.block) - 0x18 + 8});
        return q(g_c.objs[i] + 0x40) & 1;
    }
    void special_bind(const OcclusionProgram& p) override {
        log(3, {cmd(), 0x10, g_c.quad + 0xa84});
        log(4, {cmd(), 0x10, g_c.quad + 0xac8});
        log(29, {g_c.quad + 0x968, g_c.holder});
        log(17, {g_addr.at(&p), g_c.holder});
        log(30, {g_c.mesh + 0x760, g_c.holder, 0, 1});
    }
    const OcclusionProgram* program(uint32_t i) override {
        log(26, {g_c.objs.at(i)});
        return prog_at(q(g_c.objs[i] + 0x48));
    }
    void bind_view(uint32_t i, const OcclusionQueryView& v) override {
        log(27, {g_c.objs.at(i), g_c.holder, g_addr.at(&v.block)});
    }
    void bind_program(const OcclusionProgram& p) override { log(17, {g_addr.at(&p), g_c.holder}); }
    void bind_query_geometry() override {
        log(3, {cmd(), 0x10, g_c.quad + 0x6c4});
        log(4, {cmd(), 0x10, g_c.quad + 0x708});
        const int32_t n = (int32_t)w(g_c.quad + 0x6b0);
        for (int32_t i = 0; i < n; i++) {
            const uint64_t b = q(q(g_c.quad + 0x6b8) + 8 * i);
            if (!b) continue;
            log(5, {b + 8});
            log(6, {cmd(), (uint32_t)i, gaddr(b + 8), w(b + 0x120)});
        }
    }
    void draw_mesh(uint32_t kind) override {
        const uint64_t u = g_c.mesh + 0x23c0 + 0x68ull * kind;
        log(5, {u + 0x38});
        log(7, {cmd(), w(u + 0xc), w(u + 8), w(u + 0x30), gaddr(u + 0x38)});
    }
    void draw(uint32_t i) override { log(28, {g_c.objs.at(i), g_c.holder, g_c.S + 0x18, i}); }
    void report_counter(uint32_t i, uint64_t address) override {
        log(5, {g_c.objs.at(i) + 0x50});
        log(23, {cmd(), 1, address});
    }
    void barrier(uint32_t bits) override { log(24, {cmd(), bits}); }
};
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    CaseFile cf{std::fopen(argv[1], "rb")};
    if (!cf.f) return 2;
    uint32_t n = 0;
    cf.get(&n, 4);
    uint32_t differ = 0, kinds[2] = {}, draws = 0, specials = 0, reports = 0, binds = 0;
    for (uint32_t ci = 0; ci < n; ci++) {
        cf.next();
        reset_case();
        const auto& p = cf.params;
        const uint32_t kind = (uint32_t)p[0];
        kinds[kind & 1]++;
        g_c = {p[2], p[5], p[6], p[7], p[8], {}};
        const uint64_t S = g_c.S;
        // the program set 134
        std::vector<OcclusionProgram> vars(3);
        const uint64_t arr = q(g_c.set + 0x20);
        for (int k = 0; k < 3; k++) prog_fill(vars[k], arr + 0x170ull * k);
        OcclusionProgramSet set;
        set.count = w(g_c.set + 0x18);
        set.variations = vars.data();
        uint32_t counts[3];
        for (int k = 0; k < 3; k++) counts[k] = w(g_c.mesh + 0x23c0 + 0x68 * k + 0x30);
        // the query set
        OcclusionQuerySet s;
        s.flags = w(S);
        s.count = w(S + 8);
        std::vector<OcclusionQueryObject> objs((int32_t)s.count > 0 ? s.count : 0);
        std::vector<OcclusionQueryObject*> ptrs;
        for (uint32_t i = 0; i < objs.size(); i++) {
            const uint64_t o = q(q(S + 0x10) + 8 * i), vt = q(o);
            g_c.objs.push_back(o);
            OcclusionQueryObject& x = objs[i];
            x.vtable_test = q(vt + 0x28), x.vtable_program = q(vt + 0x30), x.vtable_bind = q(vt + 0x38), x.vtable_draw = q(vt + 0x40);
            x.report_c = (uint16_t)rd(o + 0xc, 2);
            x.report_f = (uint8_t)rd(o + 0xf, 1);
            x.kind = (uint8_t)rd(o + 0x10, 1);
            x.view_mask = (uint16_t)rd(o + 0x12, 2);
            x.marks = w(o + 0x18);
            x.mark_bytes = at(q(o + 0x20));
            x.report_address = gaddr(o + 0x50);
            ptrs.push_back(&x);
        }
        s.objects = ptrs.data();
        s.objects_block = object_at(S + 0x18), g_addr[&s.objects_block] = S + 0x18;
        s.views = w(S + 0xa0);
        const uint64_t vb = q(S + 0xa8);
        uint64_t v = kind == 0 ? rd(p[3] + 8, 1) : (uint32_t)p[3];
        const uint64_t nv = std::min<uint64_t>(v, 255) + 1;
        std::vector<OcclusionQueryView> views(nv);
        for (uint64_t k = 0; k < nv; k++) {
            const uint64_t ea = vb + OcclusionQueryView::kStride * k;
            if (k == (v < s.views ? v : 0)) views[k].block = object_at(ea + 0x18);   // the one emu.py wrote (another: null vtable)
            g_addr[&views[k].block] = ea + 0x18;   // (the view's own address is its block's - 0x18)
        }
        s.view_blocks = views.data();
        uint32_t ps = w(S + 0xb0);
        std::memcpy(&s.point_size, &ps, 4);
        JobHolder job{cmd()};
        Hooks hk;
        const uint64_t Q = p[1];
        if (kind == 0) {
            OcclusionQueryInput in;
            in.set = q(Q + 0x48) ? &s : nullptr;
            in.q_flags_70 = at(Q + 0x70);
            in.program_134 = &set;
            in.unit_mesh_counts = counts;
            in.view = (uint8_t)v;
            in.colour_target = p[4] & 1;
            occlusion_queries(in, job, hk);
        } else {
            const bool r = occlusion_query_draw(s, set, counts, job, (uint32_t)v, (uint32_t)p[4], hk);
            log(98, {(uint64_t)r});
        }
        std::memcpy(at(S), &s.flags, 4);
        // the written bytes, at the addresses the engine's log names
        for (const Entry& e : cf.want) {
            if (e.id != 99) continue;
            std::vector<uint8_t> b((e.v[1] + 7) & ~7ull);
            std::memcpy(b.data(), at(e.v[0]), e.v[1]);
            std::vector<uint64_t> vv{e.v[0], e.v[1]};
            for (size_t k = 0; k < b.size() / 8; k++) { uint64_t x; std::memcpy(&x, &b[8 * k], 8); vv.push_back(x); }
            log(99, vv);
        }
        for (const Entry& e : cf.want) draws += e.id == 7, specials += e.id == 30, reports += e.id == 23, binds += e.id == 1 || e.id == 2 || e.id == 9;
        if (g_log != cf.want && differ++ < 5) print_diff(ci, cf.want, g_log);
    }
    std::printf("calls: %u draws, %u special binds, %u reports, %u block binds; %u f_80684a40, %u f_80684b20\n", draws,
                specials, reports, binds, kinds[0], kinds[1]);
    std::printf("occlusion_queries: %u cases, %u differ\n", n, differ);
    return differ ? 1 : 0;
}
