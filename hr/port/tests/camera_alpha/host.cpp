// The host side of tests/camera_alpha: reads emu.py's cases, builds render/camera_alpha.h's inputs from each case's data
// region at the engine's offsets, runs pass_camera_alpha (or camera_alpha_depth_draw / camera_alpha_colour_draw for the
// direct cases) with hooks that log the engine's calls in the stubs' form (the hooks' own engine detail, the object
// construction and the GPU calls, from the case's memory), and compares the logs value by value (floats as their bits).
// Usage: host <cases.bin>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <stdexcept>
#include <vector>

#include "port/render/camera_alpha.h"
#include "port/render/occlusion_gated_draw.h"
#include "port/render/ubo_object_bind.h"

using namespace hr::port::render;

namespace {
constexpr uint64_t kData = 0x10000000, kDataSize = 0x80000, kStubs = 0x30000000;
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
void log(uint32_t id, std::vector<uint64_t> v) { g_log.push_back({id, std::move(v)}); }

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

/// Program objects by guest address
struct Words {
    uint32_t u[24] = {}, s[24] = {};
};
std::map<uint64_t, Words> g_words;
void prog_fill(OcclusionProgram& p, uint64_t a) {
    Words& wd = g_words[a];
    for (int i = 0; i < 24; i++) wd.u[i] = w(q(a + 0x50) + 4 * i), wd.s[i] = w(q(a + 0x60) + 4 * i);
    p.uniform_count = w(a + 0x48), p.uniform_locations = wd.u;
    p.storage_count = w(a + 0x58), p.storage_locations = wd.s;
    g_addr[&p] = a;
}
/// A program set: [obj+8] = {+0x10 base, +0x18 count, +0x20 the variations}
struct HostSet {
    OcclusionProgram base;
    OcclusionProgram var[2];
    OcclusionProgramSet set;
};
std::unique_ptr<HostSet> set_at(uint64_t obj) {
    auto s = std::make_unique<HostSet>();
    const uint64_t h = q(obj + 8);
    prog_fill(s->base, q(h + 0x10));
    prog_fill(s->var[0], q(h + 0x20));
    prog_fill(s->var[1], q(h + 0x20) + 0x170);
    s->set.base = &s->base, s->set.count = w(h + 0x18), s->set.variations = s->var;
    return s;
}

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
// f_80291fc0's objects from the entry sp (sp = entry - 0x4b0, x29 = entry - 0x60)
constexpr uint64_t kTarget = (uint64_t)-0xf0, kViewport = (uint64_t)-0x3a0, kColourView = (uint64_t)-0x1f8,
                   kDepthView = (uint64_t)-0x300, kTexture = (uint64_t)-0x498;
constexpr uint64_t kTargetNameEmpty = 0x83f04f8c, kTargetNameEmptyWord = 0x83d76dae;   // "" ([g_84c9dad0]), "Empty"
constexpr uint64_t kStackTexture = 1;   // the handle colour_texture() returns

struct Case {
    uint64_t kind, x, holder, view, a, tex, va, ps, mode, dta, flags, block_colour, block_depth;
};
Case g_c;
uint64_t cmd() { return q(g_c.holder + 0xd8); }

std::vector<uint64_t> tvp(const OcclusionTarget& t, const OcclusionViewport& vp) {
    return {fbits(t.width), fbits(t.height), fbits(t.width), fbits(t.height), t.colour ? kColourView : 0, kDepthView,
            fbits(vp.x0), fbits(vp.y0), fbits(vp.x1), fbits(vp.y1), (uint32_t)vp.mode, fbits(vp.depth_near),
            fbits(vp.depth_far)};
}

struct Hooks final : CameraAlphaHooks {
    int allocs = 0;
    void bind_program(const OcclusionProgram& p) override { log(17, {g_addr.at(&p), g_c.holder}); }
    void dispatch_compute() override { log(18, {cmd(), 1, 1, 1}); }
    OcclusionTargetFields alloc_target(const OcclusionTargetDesc& d) override {
        uint8_t name[16] = {};
        std::strncpy((char*)name, d.name, 15);
        uint64_t n0, n1;
        std::memcpy(&n0, name, 8), std::memcpy(&n1, name + 8, 8);
        log(10, {g_c.dta, g_c.holder, n0, n1, d.format, d.type, d.width, d.height, d.depth, d.mips, 0, 0, 0, 0, d.w30, 1});
        const uint64_t b = allocs++ == 0 ? g_c.block_colour : g_c.block_depth;
        return {(uint16_t)rd(b + 0x40, 2), (uint16_t)rd(b + 0x42, 2), (uint16_t)rd(b + 0x4a, 2), 0};
    }
    void setup_colour_view() override { log(11, {kColourView}); }
    void setup_depth_view() override { log(12, {kDepthView}); }
    void draw_state_default() override { log(15, {}); }
    void draw_state_blend(const CameraAlphaDrawState& s) override {
        uint8_t b[0x70];
        for (int i = 0; i < 0x70; i++) b[i] = state_pattern(i);
        if (s.set_h00) std::memcpy(b, &s.h00, 2);
        uint32_t w04;
        std::memcpy(&w04, b + 4, 4);
        w04 = (w04 | s.w04_or) & s.w04_and;
        std::memcpy(b + 4, &w04, 4);
        if (s.set_w1c) std::memcpy(b + 0x1c, &s.w1c, 4);
        if (s.set_b65) b[0x65] = s.b65;
        std::vector<uint64_t> v{g_c.holder};
        for (int i = 0; i < 14; i++) { uint64_t x; std::memcpy(&x, b + 8 * i, 8); v.push_back(x); }
        log(16, v);
    }
    void viewport_scissor(const OcclusionViewport& vp, const OcclusionTarget& t) override {
        std::vector<uint64_t> v{kViewport, g_c.holder, kTarget};
        for (uint64_t x : tvp(t, vp)) v.push_back(x);
        log(13, v);
    }
    void rt_setup(const OcclusionTarget& t, const OcclusionViewport& vp, uint32_t w3, uint32_t w4,
                  const OcclusionClearValues& values) override {
        std::vector<uint64_t> v{kTarget, g_c.holder, kViewport, w3, w4};
        for (float f : values.values) v.push_back(fbits(f));
        for (uint64_t x : tvp(t, vp)) v.push_back(x);
        log(14, v);
    }
    void end_target() override { log(21, {kTarget, g_c.holder}); }
    void barrier(uint32_t bits) override { log(20, {cmd(), bits}); }
    void push_target(const char* name) override {
        log(22, {g_c.holder, kTarget, name[0] ? kTargetNameEmptyWord : kTargetNameEmpty});
    }
    void set_render_targets() override { log(23, {kTarget, g_c.holder, 0, 0}); }
    uint64_t colour_texture() override { return kStackTexture; }
    void bind_texture(const OcclusionProgram& p, uint64_t t) override {
        if (t == kStackTexture) log(24, {g_addr.at(&p), g_c.holder, 0, kTexture, q(g_c.block_colour)});
        else log(24, {g_addr.at(&p), g_c.holder, 0, t, q(t)});
    }
    void free_targets() override {
        log(19, {g_c.dta, g_c.block_colour});
        log(19, {g_c.dta, g_c.block_depth});
    }
    void bind_vertex_array(uint32_t array) override {
        const uint64_t a = g_c.va + array;
        log(3, {cmd(), 0x10, a + 0x11c});
        log(4, {cmd(), 0x10, a + 0x160});
        const int32_t n = (int32_t)w(a + 0x108);
        for (int32_t i = 0; i < n; i++) {
            const uint64_t b = q(q(a + 0x110) + 8 * i);
            if (!b) continue;
            log(5, {b + 8});
            log(6, {cmd(), (uint32_t)i, gaddr(b + 8), w(b + 0x120)});
        }
    }
    void draw_mesh(uint32_t mesh, const CameraAlphaMesh& m) override {
        const uint64_t buf = g_c.ps + mesh + 0x38;
        log(5, {buf});
        log(7, {cmd(), m.primitive, m.index_type, m.count, gaddr(buf)});
    }
};

CameraAlphaMesh mesh_at(uint32_t off) {
    const uint64_t a = g_c.ps + off;
    return {w(a + 8), w(a + 0xc), w(a + 0x30)};
}
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    CaseFile cf{std::fopen(argv[1], "rb")};
    if (!cf.f) return 2;
    uint32_t n = 0;
    cf.get(&n, 4);
    uint32_t differ = 0, passes = 0, draws = 0, dispatches = 0;
    for (uint32_t ci = 0; ci < n; ci++) {
        cf.next();
        g_addr.clear(), g_vt.clear(), g_words.clear(), g_log.clear();
        const auto& p = cf.params;
        g_c = {p[0], p[1], p[2], p[3], p[4], p[5], p[6], p[7], p[8], p[9], p[10], p[11], p[12]};
        const uint64_t xa = g_c.x;
        CameraAlphaRenderer x;
        x.flags = w(xa + 0x28);
        x.views = w(xa + 0x30);
        const uint32_t used = (uint32_t)g_c.view < x.views ? (uint32_t)g_c.view : 0;
        std::vector<CameraAlphaView> views(used + 1);
        for (uint32_t i = 0; i <= used; i++) {
            if (i != used) continue;
            const uint64_t e = q(xa + 0x38) + 0xa0ull * i;
            views[i].block = object_at(e + 0x10), g_addr[&views[i].block] = e + 0x10;
            views[i].width = w(e + 0x98), views[i].height = w(e + 0x9c);
        }
        x.view_blocks = views.data();
        auto draw = set_at(q(xa + 0x80)), cs = set_at(q(xa + 0x88));
        x.draw_programs = &draw->set, x.compute_programs = &cs->set;
        std::vector<std::unique_ptr<CameraAlphaItem>> owned;
        auto items = [&](uint64_t off, std::vector<const CameraAlphaItem*>& out) {
            const uint32_t c = w(xa + off);
            for (uint32_t i = 0; i < c; i++) {
                const uint64_t ia = q(q(xa + off + 8) + 8ull * i);
                auto it = std::make_unique<CameraAlphaItem>();
                it->mode = w(ia + 8), it->shape = w(ia + 0xc);
                it->block = object_at(ia + 0x10), g_addr[&it->block] = ia + 0x10;
                out.push_back(it.get());
                owned.push_back(std::move(it));
            }
            return c;
        };
        std::vector<const CameraAlphaItem*> depth, colour;
        x.depth_count = items(0x58, depth), x.depth_items = depth.data();
        x.colour_count = items(0x68, colour), x.colour_items = colour.data();
        x.results = object_at(xa + 0x90), g_addr[&x.results] = xa + 0x90;
        namespace G = CameraAlphaGeometry;
        CameraAlphaShapes s{mesh_at(G::kBoxTriangles), mesh_at(G::kBoxLines), mesh_at(G::kCylinderTriangles),
                            mesh_at(G::kCylinderLines), mesh_at(G::kShape1Triangles), mesh_at(G::kShape1Lines),
                            mesh_at(G::kShape2Triangles), mesh_at(G::kShape2Lines)};
        JobHolder job{cmd()};
        Hooks hk;
        if (g_c.kind == 0) {
            CameraAlphaInput in;
            in.renderer = &x, in.shapes = &s;
            in.viewport_mode = (int32_t)g_c.mode, in.barrier_flags = (uint32_t)g_c.flags;
            pass_camera_alpha(in, job, (uint32_t)g_c.view, hk);
        } else if (g_c.kind == 1) {
            camera_alpha_depth_draw(x, s, job, (uint32_t)g_c.view, (uint32_t)g_c.a, hk);
        } else {
            camera_alpha_colour_draw(x, s, job, (uint32_t)g_c.view, g_c.tex, (uint32_t)g_c.a, hk);
        }
        for (const Entry& e : cf.want) passes += e.id == 14, draws += e.id == 7, dispatches += e.id == 18;
        if (g_log != cf.want && differ++ < 5) print_diff(ci, cf.want, g_log);
    }
    std::printf("calls: %u dispatches, %u target passes, %u draws\n", dispatches, passes, draws);
    std::printf("camera_alpha: %u cases, %u differ\n", n, differ);
    return differ ? 1 : 0;
}
