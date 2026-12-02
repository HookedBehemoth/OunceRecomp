// Runs hr/port/terrain/precull.cpp's tera_scene_precull (kind 0) and tera_drawable_precull (kind 1) with
// terrain/view_mask.cpp's tera_view_mask_build on the cases emu.py wrote and compares them with the engine's
// f_83a741c0 / 0x83398530: every chunk of the data region bitwise (the mask caches' keys, stamps and masks), and the
// stub calls in order (a drawable's own vfunc +0x38: all its arguments; the stage cast: the stage). The data region is
// mapped at the address emu.py used, so the case's pointers are valid here. The port reads the occluder at the view
// entry's +0xd0 in its own form (terrain/view_mask.h TeraMaskOccluder): each one is converted and its pointer swapped
// in for the run, then put back (the integration's part).
// Build and run: hr/port/tests/run.sh precull [seed]
#include <sys/mman.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <vector>

#include "port/terrain/precull.h"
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

/// The view entries' occluder words swapped for the port's form (address of the word -> the engine's pointer)
struct OccluderSwap {
    std::map<uint64_t, uint64_t> words;
    std::map<uint64_t, std::unique_ptr<HostOccluder>> converted;
    void drawer(const TeraDrawer* s) {
        const uint32_t n = s->view_count ? s->view_count : 1u;
        for (uint32_t v = 0; v < n; v++) {
            const uint64_t w = reinterpret_cast<uint64_t>(&s->views[v]) + 0xd0;
            const uint64_t o = at<uint64_t>(w);
            if (o == 0 || words.count(w)) continue;
            words[w] = o;
            if (!converted.count(o)) converted[o] = std::make_unique<HostOccluder>(o);
            put<uint64_t>(w, reinterpret_cast<uint64_t>(&converted[o]->mo));
        }
    }
    void restore() {
        for (auto& [w, o] : words) put<uint64_t>(w, o);
    }
};

}  // namespace

namespace hr::port::terrain {
void* tera_stage_cast(void* stage) {
    g_log.push_back({2, reinterpret_cast<uint64_t>(stage)});
    return reinterpret_cast<void*>(at<uint64_t>(reinterpret_cast<uint64_t>(stage) + 0x18));
}
void tera_drawable_precull_virtual(TeraDrawable* d, const TeraPrecullArgs& a) {
    g_log.push_back({1, reinterpret_cast<uint64_t>(d), a.drawer_view, a.tera_view, a.camera_index,
                     reinterpret_cast<uint64_t>(a.stamp), reinterpret_cast<uint64_t>(a.camera)});
}
}  // namespace hr::port::terrain

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(g_data, kDataSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != g_data) {
        std::perror("mmap");
        return 2;
    }
    FILE* f = std::fopen(argv[1], "rb");
    uint32_t ns[2];
    if (!f || std::fread(ns, 4, 2, f) != 2) return 2;
    const char* names[2] = {"scene_precull", "drawable_precull"};
    uint32_t bad[2] = {}, builds = 0, virtuals = 0, casts = 0;
    for (uint32_t kind = 0; kind < 2; kind++) {
        for (uint32_t i = 0; i < ns[kind]; i++) {
            Case c;
            if (!read_case(f, c) || c.kind != kind) return 3;
            TeraPrecullArgs a;
            a.drawer_view = (uint32_t)c.p[1];
            a.tera_view = (uint32_t)c.p[2];
            a.camera_index = (uint32_t)c.p[3];
            a.stamp = reinterpret_cast<const uint32_t*>(c.p[4]);
            a.camera = reinterpret_cast<const TeraMaskCamera*>(c.p[5]);
            a.cascades = reinterpret_cast<const TeraCascadeSystem*>(c.p[6]);
            OccluderSwap swap;
            std::vector<TeraDrawable*> drawables;
            if (kind == 0) {
                auto* scene = reinterpret_cast<TeraPrecullScene*>(c.p[0]);
                for (TeraDrawableLink* l = scene->head.next; l != &scene->head; l = l->next)
                    drawables.push_back(reinterpret_cast<TeraDrawable*>(reinterpret_cast<uint8_t*>(l) - scene->link_offset));
            } else {
                drawables.push_back(reinterpret_cast<TeraDrawable*>(c.p[0]));
            }
            for (TeraDrawable* d : drawables) swap.drawer(d->drawer);
            g_log.clear();
            if (kind == 0) tera_scene_precull(reinterpret_cast<TeraPrecullScene*>(c.p[0]), a);
            else tera_drawable_precull(reinterpret_cast<TeraDrawable*>(c.p[0]), a);
            swap.restore();
            const std::vector<Call> want = calls_of(c.calls, {1, 2});
            builds += calls_of(c.calls, {3}).size();
            virtuals += calls_of(c.calls, {1}).size(), casts += calls_of(c.calls, {2}).size();
            bool ok = first_difference(c, i, bad[kind] < 6) < 0;
            bool calls_ok = want.size() == g_log.size();
            for (size_t k = 0; calls_ok && k < want.size(); k++)
                calls_ok = want[k][0] == g_log[k][0] &&
                           (want[k][0] == 2 ? want[k][1] == g_log[k][1]
                                            : std::equal(want[k].begin() + 1, want[k].begin() + 7, g_log[k].begin() + 1));
            if (!calls_ok && bad[kind] < 6) std::printf("%s %u: the stub calls differ (engine %zu, port %zu)\n", names[kind], i, want.size(), g_log.size());
            if (!ok && bad[kind] < 6) {
                // (each build again on its own, from the engine's arguments: does tera_view_mask_build alone differ?)
                for (const Call& b : calls_of(c.calls, {3})) {
                    uint64_t mask[64];
                    for (const Chunk& k : c.chunks)
                        if (b[1] >= k.address && b[1] < k.address + k.before.size())
                            std::memcpy(mask, k.before.data() + (b[1] - k.address), sizeof mask);
                    TeraViewMaskArgs m;
                    m.deformables = reinterpret_cast<const TeraDeformableList*>(b[2] + 0x2d58);   // (x1 = S)
                    m.tera_view = (uint32_t)b[3];
                    m.camera_index = (uint32_t)b[4];
                    m.camera = reinterpret_cast<const TeraMaskCamera*>(b[5]);
                    HostOccluder* ho = b[6] ? new HostOccluder(b[6]) : nullptr;
                    m.occluder = ho ? &ho->mo : nullptr;
                    m.record_count = at<int32_t>(b[7]);
                    m.records = reinterpret_cast<TeraRecord* const*>(at<uint64_t>(b[7] + 8));
                    m.mask_records = (uint32_t)b[8];
                    float far;
                    const uint32_t fw = (uint32_t)b[9];
                    std::memcpy(&far, &fw, 4);
                    m.far_override = far;
                    m.cascade_pass = (b[10] & 0xff) != 0;
                    m.deformable_group = (uint32_t)b[11];
                    m.cascades = a.cascades;
                    tera_view_mask_build(mask, m);
                    const uint64_t* got = reinterpret_cast<const uint64_t*>(b[1]);
                    std::printf("  build x0 %#llx cam %u occ %#llx far %08x cascade %u: alone %s, in the run %s\n",
                                (unsigned long long)b[1], m.camera_index, (unsigned long long)b[6], fw, (unsigned)m.cascade_pass,
                                std::memcmp(mask, got, sizeof mask) == 0 ? "= the run" : "differs from the run", "");
                    delete ho;
                }
            }
            if (!ok || !calls_ok) bad[kind]++;
        }
    }
    for (uint32_t kind = 0; kind < 2; kind++) std::printf("%s: %u cases, %u differ\n", names[kind], ns[kind], bad[kind]);
    std::printf("calls: build %u, virtual %u, cast %u\n", builds, virtuals, casts);
    return bad[0] + bad[1] ? 1 : 0;
}
