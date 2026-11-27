// The host side of tests/occlusion_depth: reads emu.py's cases, builds render/occlusion_depth.h's inputs from each case's
// data region at the engine's offsets, runs pass_occlusion_depth with hooks that log the engine's calls in the stubs'
// form (the hooks' own engine detail, the object construction and the GPU calls, from the case's memory), and compares
// the logs value by value (floats as their bits).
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
// The frame offsets the engine's objects have from the entry sp (the frame is entry sp - 0x3c0)
constexpr uint64_t kFrame = (uint64_t)-0x3c0;
constexpr uint64_t kTarget = kFrame + 0xe0, kViewport = kFrame + 0xb8, kDepthView = kFrame + 0x148,
                   kColourView = kFrame + 0x250, kRecord = kFrame + 0x30;

struct Case {
    uint64_t dbx, holder, cb, x3, prog, mesh, quad, dta, block_depth, block_colour;
    OcclusionTargetFields fields;
};
Case g_c;
uint64_t cmd() { return q(g_c.holder + 0xd8); }

std::vector<uint64_t> name_words(const char* s) {
    uint8_t b[48] = {};
    std::strncpy((char*)b, s, 47);
    std::vector<uint64_t> v(6);
    std::memcpy(v.data(), b, 48);
    return v;
}
void log_alloc(const OcclusionTargetDesc& d) {
    std::vector<uint64_t> v{g_c.dta, g_c.holder};
    for (uint64_t x : name_words(d.name)) v.push_back(x);
    for (uint32_t x : {d.format, d.type, d.width, d.height, d.depth, d.mips}) v.push_back(x);
    for (int i = 0; i < 5; i++) v.push_back(0);
    v.push_back(1);
    log(10, v);
}
OcclusionTarget g_target;
std::vector<uint64_t> tvp(const OcclusionTarget& t, const OcclusionViewport& vp) {
    return {fbits(t.width), fbits(t.height), fbits(t.width), fbits(t.height), (uint64_t)t.colour, kDepthView,
            fbits(vp.x0), fbits(vp.y0), fbits(vp.x1), fbits(vp.y1), (uint32_t)vp.mode, fbits(vp.depth_near),
            fbits(vp.depth_far)};
}

struct Hooks final : OcclusionDepthHooks {
    OcclusionTargetFields alloc_depth_target(const OcclusionTargetDesc& d) override {
        log_alloc(d);
        log(11, {kDepthView, g_c.block_depth, 0, 0});
        return g_c.fields;
    }
    bool alloc_colour_target(const OcclusionTargetDesc& d) override {
        log_alloc(d);
        log(12, {kColourView, g_c.block_colour, 0, 0});
        return g_c.block_colour != 0;
    }
    void viewport_scissor(const OcclusionViewport& vp, const OcclusionTarget& t) override {
        std::vector<uint64_t> v{kViewport, g_c.holder, kTarget};
        for (uint64_t x : tvp(t, vp)) v.push_back(x);
        log(13, v);
    }
    void rt_setup(const OcclusionTarget& t, const OcclusionViewport& vp, uint32_t clear,
                  const OcclusionClearValues& values) override {
        std::vector<uint64_t> v{kTarget, g_c.holder, kViewport, 0, clear};
        for (float f : values.values) v.push_back(fbits(f));
        for (uint64_t x : tvp(t, vp)) v.push_back(x);
        log(14, v);
    }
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
    void bind_program(const OcclusionProgram& p) override { log(17, {g_addr.at(&p), g_c.holder}); }
    void bind_quad_geometry() override {
        log(3, {cmd(), 0x10, g_c.quad + 0x124});
        log(4, {cmd(), 0x10, g_c.quad + 0x168});
        const int32_t n = (int32_t)w(g_c.quad + 0x110);
        for (int32_t i = 0; i < n; i++) {
            const uint64_t b = q(q(g_c.quad + 0x118) + 8 * i);
            if (!b) continue;
            log(5, {b + 8});
            log(6, {cmd(), (uint32_t)i, gaddr(b + 8), w(b + 0x120)});
        }
    }
    void draw_quad() override {
        log(5, {g_c.mesh + 0x798});
        log(7, {cmd(), w(g_c.mesh + 0x76c), w(g_c.mesh + 0x768), w(g_c.mesh + 0x790), gaddr(g_c.mesh + 0x798)});
    }
    void draw_quad_instanced(uint32_t n) override {
        log(5, {g_c.mesh + 0x798});
        log(8, {cmd(), w(g_c.mesh + 0x76c), w(g_c.mesh + 0x768), w(g_c.mesh + 0x790), gaddr(g_c.mesh + 0x798), 0, 0, n});
    }
    void callback(bool colour) override { log(18, {g_c.cb, g_c.holder, g_c.dbx, g_c.x3, (uint64_t)colour}); }
    void end(bool colour) override {
        if (colour) log(19, {g_c.dta, g_c.block_colour});
        log(19, {g_c.dta, g_c.block_depth});
    }
};
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    CaseFile cf{std::fopen(argv[1], "rb")};
    if (!cf.f) return 2;
    uint32_t n = 0;
    cf.get(&n, 4);
    uint32_t differ = 0, colour = 0, drawn = 0, instanced = 0;
    for (uint32_t ci = 0; ci < n; ci++) {
        cf.next();
        reset_case();
        const auto& p = cf.params;
        g_c = {p[0], p[1], p[2], p[3], p[4], p[5], p[6], p[8], p[9], p[10], {}};
        g_c.fields = {(uint16_t)p[11], (uint16_t)(p[11] >> 16), (uint16_t)(p[11] >> 32), (uint8_t)(p[11] >> 48)};
        DepthBufferEx d;
        const uint64_t a = g_c.dbx;
        d.flags_0d = (uint8_t)rd(a + 0xd, 1);
        d.flags_10 = (uint16_t)rd(a + 0x10, 2);
        d.slot_14 = (uint8_t)rd(a + 0x14, 1);
        d.grid_x = w(a + 0x37bc), d.grid_y = w(a + 0x37c0);
        d.view = object_at(a + 0x2a98), g_addr[&d.view] = a + 0x2a98;
        d.work = object_at(a + 0x2b20), g_addr[&d.work] = a + 0x2b20;
        std::vector<UniformObject> slots(d.slot_14 + 1u);
        const uint64_t sa = a + 0x2bb0 + 0x90ull * d.slot_14;
        slots[d.slot_14] = object_at(sa), g_addr[&slots[d.slot_14]] = sa;
        d.slots = slots.data();
        OcclusionProgramSet set;
        set.base = prog_at(g_c.prog);
        OcclusionDepthInput in;
        in.dbx = &d;
        in.program_242 = &set;
        in.viewport_mode = (int32_t)p[7];
        in.quad_index_count = w(g_c.mesh + 0x790);
        JobHolder job{cmd()};
        Hooks hk;
        pass_occlusion_depth(in, job, hk);
        for (const Entry& e : cf.want) colour += e.id == 12, drawn += e.id == 7, instanced += e.id == 8;
        if (g_log != cf.want && differ++ < 5) print_diff(ci, cf.want, g_log);
    }
    std::printf("calls: %u colour targets, %u draws, %u instanced draws\n", colour, drawn, instanced);
    std::printf("occlusion_depth: %u cases, %u differ\n", n, differ);
    return differ ? 1 : 0;
}
