// The host side of tests/view_frustum_cluster: reads emu.py's cases, builds render/view_frustum_cluster_dispatch.h's
// inputs from each case's memory at the engine's offsets, runs the port with hooks that log the engine's calls in the
// stubs' form, and compares the logs value by value.
// Usage: host <cases.bin>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <stdexcept>
#include <vector>

#include "port/render/occlusion_gated_draw.h"
#include "port/render/ubo_object_bind.h"
#include "port/render/view_frustum_cluster_dispatch.h"

using namespace hr::port::render;

namespace {
constexpr uint64_t kStubs = 0x30000000;
struct Entry {
    uint32_t id;
    std::vector<uint64_t> v;
    bool operator==(const Entry&) const = default;
};
std::vector<Entry> g_log;
std::map<const void*, uint64_t> g_addr;   // a built object -> its guest address
struct Chunk {
    uint64_t a;
    std::vector<uint8_t> b;
};
std::vector<Chunk> g_mem;
uint64_t rd(uint64_t a, int n) {
    uint64_t v = 0;
    for (int i = 0; i < n; i++)
        for (const Chunk& c : g_mem)
            if (a + i >= c.a && a + i < c.a + c.b.size()) v |= (uint64_t)c.b[a + i - c.a] << (8 * i);
    return v;
}
uint64_t q(uint64_t a) { return rd(a, 8); }
uint32_t w(uint64_t a) { return (uint32_t)rd(a, 4); }

std::map<uint64_t, UniformObjectVtable> g_vt;
std::vector<UniformObject*> g_objs;
UniformObject object_at(uint64_t a) {
    UniformObject o;
    const uint64_t v = q(a);
    auto [it, fresh] = g_vt.try_emplace(v);
    if (fresh) it->second.alignment = q(v + 0x28), it->second.bind = q(v + 0x50);
    o.vtable = &it->second;
    o.size = w(a + 0x40);
    o.element_count = (uint16_t)rd(a + 0x48, 2);
    o.copies = (uint8_t)rd(a + 0x4a, 1);
    o.base_address = q(a + 0x80);
    o.storage_alignment = w(a + 0x88);
    return o;
}
UniformObject* new_object(uint64_t a) {
    auto* o = new UniformObject(object_at(a));
    g_addr[o] = a;
    g_objs.push_back(o);
    return o;
}

struct Prog {
    ClusterProgram p;
    uint32_t uniform_word = 0;
    uint32_t words[32] = {};
};
void fill(Prog& pr, uint64_t a) {
    pr.uniform_word = w(q(a + 0x50));
    for (int i = 0; i < 32; i++) pr.words[i] = w(q(a + 0x60) + 4 * i);
    pr.p.uniform_location = &pr.uniform_word;
    pr.p.location_count = w(a + 0x58);
    pr.p.locations = pr.words;
    g_addr[&pr.p] = a;
}

uint64_t g_ctx = 0;
struct Hooks final : ViewFrustumClusterHooks {
    void bind_program(const ClusterProgram& p) override { g_log.push_back({5, {g_addr.at(&p)}}); }
    void dispatch(uint32_t x, uint32_t y, uint32_t z) override { g_log.push_back({3, {q(g_ctx + 0xd8), x, y, z}}); }
    void barrier(uint32_t bits) override { g_log.push_back({4, {q(g_ctx + 0xd8), bits}}); }
    void cluster_data_after(const UniformObject* b, uint32_t lo, uint32_t hi) override {
        g_log.push_back({6, {g_addr.at(b), g_ctx, (uint64_t)hi << 32 | lo}});
    }
};
}  // namespace

namespace hr::port::render {
const UniformObject* uniform_object_from_handle(uint64_t) { std::abort(); }
uint32_t uniform_object_alignment(uint64_t, const UniformObject*) { std::abort(); }
void uniform_object_bind(uint64_t function, const UniformObject* obj, uint64_t cmd, ShaderStage stage, int32_t slot,
                         uint64_t address, uint64_t size) {
    if (function != kStubs + 16 * 7) std::abort();
    g_log.push_back({7, {g_addr.at(obj), cmd, (uint32_t)stage, (uint32_t)slot, address, size}});
}
void command_bind_uniform_buffer(uint64_t cmd, ShaderStage stage, int32_t slot, uint64_t address, uint64_t size) {
    g_log.push_back({1, {cmd, (uint32_t)stage, (uint32_t)slot, address, size}});
}
void command_bind_storage_buffer(uint64_t cmd, ShaderStage stage, int32_t slot, uint64_t address, uint64_t size) {
    g_log.push_back({2, {cmd, (uint32_t)stage, (uint32_t)slot, address, size}});
}
}  // namespace hr::port::render

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    auto get = [&](void* p, size_t n) { if (std::fread(p, 1, n, f) != n) throw std::runtime_error("short read"); };
    uint32_t n = 0;
    get(&n, 4);
    uint32_t differ = 0, calls = 0, dispatched = 0, occluded = 0;
    for (uint32_t ci = 0; ci < n; ci++) {
        uint32_t nc = 0;
        get(&nc, 4);
        g_mem.clear();
        for (uint32_t i = 0; i < nc; i++) {
            Chunk c;
            uint32_t len = 0;
            get(&c.a, 8), get(&len, 4);
            c.b.resize(len);
            get(c.b.data(), len);
            g_mem.push_back(std::move(c));
        }
        uint64_t p[4];
        get(p, sizeof p);
        uint32_t ll = 0;
        get(&ll, 4);
        std::vector<uint8_t> lb(ll);
        get(lb.data(), ll);
        std::vector<Entry> want;
        for (size_t o = 0; o < ll;) {
            Entry e;
            uint32_t k = 0;
            std::memcpy(&e.id, &lb[o], 4), std::memcpy(&k, &lb[o + 4], 4), o += 8;
            e.v.resize(k);
            std::memcpy(e.v.data(), &lb[o], 8 * k), o += 8 * k;
            want.push_back(std::move(e));
        }
        // the inputs, at the engine's offsets
        const uint64_t a0 = p[0];
        g_ctx = p[1];
        g_addr.clear(), g_vt.clear();
        for (UniformObject* o : g_objs) delete o;
        g_objs.clear();
        ViewFrustumCluster c;
        c.flags = w(a0), c.size_x = w(a0 + 0x10), c.size_y = w(a0 + 0x14), c.size_z = w(a0 + 0x18);
        c.cluster_data = q(a0 + 0x420) ? new_object(q(a0 + 0x420)) : nullptr;
        c.bounding = q(a0 + 0x428) ? new_object(q(a0 + 0x428)) : nullptr;
        c.header = object_at(a0 + 0x430), g_addr[&c.header] = a0 + 0x430;
        c.index = object_at(a0 + 0x4b8), g_addr[&c.index] = a0 + 0x4b8;
        c.temp = object_at(a0 + 0x548), g_addr[&c.temp] = a0 + 0x548;
        c.barrier = q(a0 + 0x578);
        std::vector<UniformObject> occ;
        if (const uint64_t h = q(a0 + 0x5e8)) {
            c.occlusion_current = (uint8_t)rd(h + 0x13, 1);
            occ.resize(c.occlusion_current + 1u);
            const uint64_t at = h + 0x2bb0 + 0x90 * (uint64_t)c.occlusion_current;
            occ[c.occlusion_current] = object_at(at);
            g_addr[&occ[c.occlusion_current]] = at;
            c.occlusion_blocks = occ.data();
        }
        const uint64_t p0a = p[2], sa = q(p0a + 8), arr = q(sa + 0x20);
        Prog p0, vars[2];
        fill(p0, p0a);
        for (int i = 0; i < 2; i++) fill(vars[i], arr + 0x170 * i);
        ClusterProgram arrp[2] = {vars[0].p, vars[1].p};
        g_addr[&arrp[0]] = arr, g_addr[&arrp[1]] = arr + 0x170;
        ClusterProgramSet set{w(sa + 0x18), arrp};
        p0.p.set = &set;
        JobHolder job{q(g_ctx + 0xd8)};
        Hooks hk;
        g_log.clear();
        view_frustum_cluster_dispatch(c, p0.p, job, hk);
        calls += (uint32_t)want.size();
        for (const Entry& e : want) dispatched += e.id == 3, occluded += e.id == 5 && e.v[0] == arr + 0x170;
        if (g_log != want) {
            if (differ++ < 5) {
                std::printf("case %u differs: engine %zu calls, port %zu\n", ci, want.size(), g_log.size());
                for (size_t i = 0; i < std::max(want.size(), g_log.size()); i++) {
                    auto pr = [](const std::vector<Entry>& l, size_t i) {
                        if (i >= l.size()) return std::printf(" -");
                        std::printf(" %u:", l[i].id);
                        for (uint64_t v : l[i].v) std::printf(" %llx", (unsigned long long)v);
                        return 0;
                    };
                    std::printf("  [%zu] engine", i), pr(want, i), std::printf(" | port"), pr(g_log, i), std::printf("\n");
                }
            }
        }
    }
    std::printf("calls: %u engine calls, %u dispatches, %u binds of variation 1\n", calls, dispatched, occluded);
    std::printf("view_frustum_cluster: %u cases, %u differ\n", n, differ);
    return differ ? 1 : 0;
}
