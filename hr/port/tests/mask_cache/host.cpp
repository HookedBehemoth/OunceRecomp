// Runs hr/port/terrain/mask_cache.cpp's tera_mask_cache_lookup with terrain/view_mask.cpp's tera_view_mask_build on
// the cases emu.py wrote and compares it with the engine's block of draw_deformable_model: the entry returned
// ([sp+0xd0]), every chunk of the data region bitwise (the cache's keys, stamps and masks) and the stub calls in order
// (os_get_tls_value's slot, GetCurrentCoreNumber). The data region is mapped at the address emu.py used, so the
// case's pointers are valid here. The arguments are the integration's: the occluder of passes 0 / 3 is S's view entry
// (w1, clamped) +0xd0 converted to the port's form (terrain/view_mask.h TeraMaskOccluder), the deformable list S +
// 0x2d58, the alternate far distance f[P+0x1e0], the workers b[[[g_84eb0cf8]+0x68]+0x240].
// Build and run: hr/port/tests/run.sh mask_cache [seed]
#include <sys/mman.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

#include "port/os_core.h"
#include "port/terrain/mask_cache.h"
#include "port/terrain/view_mask.h"

using namespace hr::port::terrain;
using hr::port::cull::Occluder;

namespace {

constexpr uint64_t kData = 0x10000000, kDataSize = 0x100000;
uint8_t* const g_data = reinterpret_cast<uint8_t*>(kData);

template <class T> T at(uint64_t a) { T v; std::memcpy(&v, reinterpret_cast<const void*>(a), sizeof v); return v; }
template <class T> void put(uint64_t a, T v) { std::memcpy(reinterpret_cast<void*>(a), &v, sizeof v); }
template <class T> bool rd(FILE* f, T& v) { return std::fread(&v, sizeof v, 1, f) == 1; }

struct Chunk {
    uint64_t address;
    std::vector<uint8_t> before, after;
};
using Call = std::array<uint64_t, 12>;

/// One case as emu.py wrote it (the chunks are loaded into the data region)
struct Case {
    uint32_t kind = 0;
    std::vector<Chunk> chunks;
    uint64_t p[16] = {};
    std::vector<Call> calls;
};

bool read_case(FILE* f, Case& c) {
    uint32_t nchunks, ncalls;
    if (!rd(f, c.kind) || !rd(f, nchunks)) return false;
    std::memset(g_data, 0, kDataSize);
    c.chunks.assign(nchunks, {});
    for (Chunk& k : c.chunks) {
        uint32_t len;
        if (!rd(f, k.address) || !rd(f, len) || k.address < kData || k.address + len > kData + kDataSize) return false;
        k.before.resize(len);
        if (std::fread(k.before.data(), 1, len, f) != len) return false;
        std::memcpy(reinterpret_cast<void*>(k.address), k.before.data(), len);
    }
    if (std::fread(c.p, 8, 16, f) != 16 || !rd(f, ncalls)) return false;
    c.calls.assign(ncalls, {});
    for (Call& k : c.calls)
        if (std::fread(k.data(), 8, 12, f) != 12) return false;
    for (Chunk& k : c.chunks) {
        uint8_t changed;
        if (!rd(f, changed)) return false;
        k.after = k.before;
        if (changed && std::fread(k.after.data(), 1, k.after.size(), f) != k.after.size()) return false;
    }
    return true;
}

/// The calls of the given kinds, in order
std::vector<Call> calls_of(const std::vector<Call>& calls, std::initializer_list<uint64_t> kinds) {
    std::vector<Call> r;
    for (const Call& c : calls)
        for (uint64_t k : kinds)
            if (c[0] == k) r.push_back(c);
    return r;
}

/// The first byte of the region that differs from the engine's (-1: none); prints up to 4 words when report
int64_t first_difference(const Case& c, uint32_t i, bool report) {
    int64_t first = -1;
    int shown = 0;
    for (const Chunk& k : c.chunks) {
        const uint8_t* got = reinterpret_cast<const uint8_t*>(k.address);
        for (size_t o = 0; o < k.after.size(); o++) {
            if (got[o] == k.after[o]) continue;
            if (first < 0) first = (int64_t)(k.address + o);
            if (report && shown < 4) {
                std::printf("case %u: [%#llx] engine %02x got %02x\n", i, (unsigned long long)(k.address + o), k.after[o], got[o]);
                shown++;
            }
        }
    }
    return first;
}

}  // namespace

namespace {

std::vector<Call> g_log;
uint64_t g_tls = 0, g_core = 0;

/// The occluder at address a (engine layout, gsys::GridOccluder) in the port's form (its arrays converted)
struct HostOccluder {
    Occluder o;
    TeraMaskOccluder mo;
    std::vector<hr::port::cull::OccluderDepthCell> depth;
    std::vector<hr::port::cull::OccluderPyramidCell> pyramid;
    std::vector<hr::port::cull::OccluderLevel> levels;
    explicit HostOccluder(uint64_t a) {
        o.flags = at<uint32_t>(a);
        o.projection = reinterpret_cast<const void*>(a + 0x5a0);
        o.depth_row_stride = at<int32_t>(a + 0x5c0);
        o.depth_floor = at<float>(a + 0x5c8);
        o.grid_nx_minus_1 = at<uint16_t>(a + 0x5d0);
        o.grid_ny_minus_1 = at<uint16_t>(a + 0x5d2);
        for (int k = 0; k < 2; k++) {
            o.projection_scale[k] = at<float>(a + 0x5d4 + 4 * k);
            o.projection_offset[k] = at<float>(a + 0x5dc + 4 * k);
        }
        const uint64_t pd = at<uint64_t>(a + 0x668), pp = at<uint64_t>(a + 0x6b8), pl = at<uint64_t>(a + 0x6c8);
        const uint64_t depth_count = (uint64_t)o.depth_row_stride * (o.grid_ny_minus_1 + 1u);   // (emu.py's grid)
        for (uint64_t i = 0; i < depth_count; i++) depth.push_back({at<float>(pd + 8 * i), at<uint8_t>(pd + 8 * i + 7)});
        o.pyramid_cell_count = at<uint32_t>(a + 0x6b0);
        for (uint64_t i = 0; i < o.pyramid_cell_count; i++)
            pyramid.push_back({at<float>(pp + 12 * i), at<float>(pp + 12 * i + 4), at<uint8_t>(pp + 12 * i + 8)});
        o.level_count = at<uint32_t>(a + 0x6c0);
        for (int i = 0; i < 6; i++) levels.push_back({at<uint16_t>(pl + 6 * i), at<uint16_t>(pl + 6 * i + 4)});
        o.depth_cells = depth.data();
        o.pyramid_cells = pyramid.data();
        o.levels = levels.data();
        o.skip_depth = at<float>(a + 0x6a0);
        o.top_level = at<uint8_t>(a + 0x6da);
        o.projection_mode = (hr::port::cull::OccluderProjection)at<uint8_t>(a + 0x6de);
        mo.grid = &o;
        std::memcpy(mo.to_view, reinterpret_cast<const void*>(a + 0x328), sizeof mo.to_view);
        mo.box_corners = at<uint8_t>(a + 0x6df);
    }
};

}  // namespace

namespace hr::port {
uint64_t hook_os_get_tls_value(uint32_t slot) {
    g_log.push_back({4, slot});
    return g_tls;
}
int32_t hook_os_get_current_core_number() {
    g_log.push_back({5});
    return (int32_t)g_core;
}
}  // namespace hr::port

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(g_data, kDataSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != g_data) {
        std::perror("mmap");
        return 2;
    }
    FILE* f = std::fopen(argv[1], "rb");
    uint32_t n;
    if (!f || !rd(f, n)) return 2;
    uint32_t bad = 0, builds = 0, hits = 0;
    for (uint32_t i = 0; i < n; i++) {
        Case c;
        if (!read_case(f, c)) return 3;
        const uint64_t S = c.p[3];
        std::unique_ptr<HostOccluder> ho;
        const uint32_t w1 = (uint32_t)c.p[1];
        const uint32_t views = at<uint32_t>(S + 0x1e28);
        const uint64_t o = at<uint64_t>(at<uint64_t>(S + 0x1e30) + 0xf8 * (uint64_t)(w1 < views ? w1 : 0u) + 0xd0);
        if (o != 0) ho = std::make_unique<HostOccluder>(o);
        TeraMaskCacheArgs a;
        a.cache = reinterpret_cast<TeraMaskCache*>(c.p[0] + 0x90);
        a.drawer_view = w1;
        a.ctx = reinterpret_cast<const uint8_t*>(c.p[2]);
        a.cameras = reinterpret_cast<const TeraCameraTable*>(at<uint64_t>(c.p[2] + 0x18));
        a.workers = (uint8_t)c.p[12];
        a.tls_slot = (uint32_t)c.p[10];
        a.deformables = reinterpret_cast<const TeraDeformableList*>(S + 0x2d58);
        a.occluder = ho ? &ho->mo : nullptr;
        a.stage = reinterpret_cast<const TeraGroundStage*>(c.p[4]);
        a.alt_far = at<float>(c.p[9] + 0x1e0);
        a.cascades = reinterpret_cast<const TeraCascadeSystem*>(c.p[6]);
        g_tls = c.p[7], g_core = c.p[8];
        g_log.clear();
        TeraMaskCacheEntry* got = tera_mask_cache_lookup(a);
        const std::vector<Call> want = calls_of(c.calls, {4, 5});
        builds += calls_of(c.calls, {3}).size();
        hits += calls_of(c.calls, {3}).empty();
        bool ok = first_difference(c, i, bad < 6) < 0;
        bool calls_ok = want.size() == g_log.size();
        for (size_t k = 0; calls_ok && k < want.size(); k++) calls_ok = want[k][0] == g_log[k][0] && want[k][1] == g_log[k][1];
        const bool entry_ok = reinterpret_cast<uint64_t>(got) == c.p[11];
        if (!calls_ok && bad < 6) std::printf("case %u: the stub calls differ (engine %zu, port %zu)\n", i, want.size(), g_log.size());
        if (!entry_ok && bad < 6)
            std::printf("case %u: entry engine %#llx port %#llx\n", i, (unsigned long long)c.p[11], (unsigned long long)reinterpret_cast<uint64_t>(got));
        if (!ok || !calls_ok || !entry_ok) bad++;
    }
    std::printf("mask_cache: %u cases, %u differ\n", n, bad);
    std::printf("rebuilt %u, used as cached %u\n", builds, hits);
    return bad ? 1 : 0;
}
