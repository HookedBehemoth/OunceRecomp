// Runs hr/port/terrain/view_mask.cpp's tera_view_mask_camera_planes, cull_occluder_rect_test, cull_occluder_box_test
// and tera_view_mask_build on the cases emu.py wrote and compares them with the engine's results: the volume's words
// (floats NaN-class equal: the host's NaN payloads and default NaN sign are not the A64 ones; everything else bitwise),
// the occluder results and the mask bitwise. The data region is mapped at the address emu.py used, so the pointers in
// the case data are valid here; the occluder is converted to hr::port::cull::Occluder.
// Build: g++ -std=c++20 -O2 -ffp-contract=off -fno-fast-math -ffunction-sections -fdata-sections -fuse-ld=lld -Wl,--gc-sections -Ihr hr/port/tests/terrain_view_mask/host.cpp
//        hr/port/terrain/view_mask.cpp hr/port/render/cull_cpu_shapes.cpp -o <scratch>/tvm_host
// Run: <scratch>/tvm_host <cases.bin>
#include <sys/mman.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "port/terrain/view_mask.h"

using namespace hr::port::terrain;
using hr::port::cull::Occluder;

namespace {

constexpr uint64_t kData = 0x10000000, kDataSize = 0x100000;
uint8_t* const g_data = reinterpret_cast<uint8_t*>(kData);

template <class T> T at(uint64_t a) { T v; std::memcpy(&v, reinterpret_cast<const void*>(a), sizeof v); return v; }
template <class T> bool rd(FILE* f, T& v) { return std::fread(&v, sizeof v, 1, f) == 1; }
float fb(uint64_t bits) { float f; uint32_t u = (uint32_t)bits; std::memcpy(&f, &u, 4); return f; }

/// The occluder at address o in the port's form (its arrays converted)
struct HostOccluder {
    Occluder o;
    TeraMaskOccluder mo;
    std::vector<hr::port::cull::OccluderDepthCell> depth;
    std::vector<hr::port::cull::OccluderPyramidCell> pyramid;
    std::vector<hr::port::cull::OccluderLevel> levels;
    HostOccluder(uint64_t a, uint64_t depth_count) {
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

bool word_equal(const uint8_t* a, const uint8_t* b, bool floats, int& nan_only) {
    if (std::memcmp(a, b, 4) == 0) return true;
    float x, y;
    std::memcpy(&x, a, 4);
    std::memcpy(&y, b, 4);
    if (floats && std::isnan(x) && std::isnan(y)) {
        nan_only++;
        return true;
    }
    return false;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(g_data, kDataSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) !=
        g_data) {
        std::perror("mmap");
        return 2;
    }
    FILE* f = std::fopen(argv[1], "rb");
    uint32_t ns[4];
    if (!f || std::fread(ns, 4, 4, f) != 4) return 2;
    const char* names[4] = {"camera_planes", "rect_test", "box_test", "mask_build"};
    int bad[4] = {}, nan_only = 0, total = 0;
    uint32_t visible[4] = {}, marked = 0;
    for (int kind = 0; kind < 4; kind++) {
        for (uint32_t i = 0; i < ns[kind]; i++) {
            uint32_t k, nchunks;
            if (!rd(f, k) || !rd(f, nchunks) || k != (uint32_t)kind) return 3;
            std::memset(g_data, 0, kDataSize);
            for (uint32_t c = 0; c < nchunks; c++) {
                uint64_t a;
                uint32_t len;
                if (!rd(f, a) || !rd(f, len) || a < kData || a + len > kData + kDataSize) return 3;
                if (std::fread(reinterpret_cast<void*>(a), 1, len, f) != len) return 3;
            }
            uint64_t p[16];
            uint32_t res, outlen;
            if (std::fread(p, 8, 16, f) != 16 || !rd(f, res) || !rd(f, outlen)) return 3;
            std::vector<uint8_t> want(outlen);
            if (outlen && std::fread(want.data(), 1, outlen, f) != outlen) return 3;
            total++;
            bool ok = true;
            uint32_t got = 0;
            if (kind == 0) {
                TeraMaskVolume q;
                std::memcpy(&q, reinterpret_cast<const void*>(p[0]), sizeof q);
                tera_view_mask_camera_planes(q, *reinterpret_cast<const TeraMaskCamera*>(p[1]), fb(p[2]));
                const uint8_t* g = reinterpret_cast<const uint8_t*>(&q);
                for (uint32_t off = 0; off < 0xe0; off += 4) {
                    const bool floats = off >= 4;
                    if (!word_equal(want.data() + off, g + off, floats, nan_only)) {
                        if (bad[kind] < 6)
                            std::printf("%s %u: +0x%x engine %08x port %08x\n", names[kind], i, off,
                                        *reinterpret_cast<const uint32_t*>(want.data() + off),
                                        *reinterpret_cast<const uint32_t*>(g + off));
                        ok = false;
                    }
                }
            } else if (kind == 1) {
                HostOccluder ho(p[0], p[3]);
                got = cull_occluder_rect_test(ho.o, *reinterpret_cast<const hr::port::cull::OccluderRect*>(p[1]), fb(p[2]));
                ok = got == res;
                visible[kind] += res == 0;
            } else if (kind == 2) {
                HostOccluder ho(p[0], p[4]);
                got = cull_occluder_box_test(ho.mo, reinterpret_cast<const float*>(p[1]),
                                             reinterpret_cast<const float*>(p[2]), fb(p[3]));
                ok = got == res;
                visible[kind] += res == 0;
            } else {
                HostOccluder* ho = p[5] ? new HostOccluder(p[5], p[12]) : nullptr;
                TeraViewMaskArgs a{};
                a.deformables = reinterpret_cast<const TeraDeformableList*>(p[1]);
                a.tera_view = (uint32_t)p[2];
                a.camera_index = (uint32_t)p[3];
                a.camera = reinterpret_cast<const TeraMaskCamera*>(p[4]);
                a.occluder = ho ? &ho->mo : nullptr;
                a.record_count = at<int32_t>(p[6]);
                a.records = reinterpret_cast<TeraRecord* const*>(at<uint64_t>(p[6] + 8));
                a.mask_records = (uint32_t)p[7];
                a.far_override = fb(p[8]);
                a.cascade_pass = (p[9] & 1) != 0;
                a.deformable_group = (uint32_t)p[10];
                a.cascades = reinterpret_cast<const TeraCascadeSystem*>(p[11]);
                uint64_t* mask = reinterpret_cast<uint64_t*>(p[0]);
                tera_view_mask_build(mask, a);
                ok = std::memcmp(mask, want.data(), outlen) == 0;
                for (int w = 0; w < 64; w++) marked += __builtin_popcountll(mask[w] & 0x5555555555555555ull);
                if (!ok && bad[kind] < 6) {
                    for (int w = 0; w < 64; w++) {
                        uint64_t e;
                        std::memcpy(&e, want.data() + 8 * w, 8);
                        if (e != mask[w])
                            std::printf("%s %u: word %d engine %016llx port %016llx\n", names[kind], i, w,
                                        (unsigned long long)e, (unsigned long long)mask[w]);
                    }
                }
                delete ho;
            }
            if (!ok) {
                if (kind == 1 || kind == 2)
                    if (bad[kind] < 6) std::printf("%s %u: engine %u port %u\n", names[kind], i, res, got);
                bad[kind]++;
            }
        }
    }
    for (int kind = 0; kind < 4; kind++) std::printf("%s: %u cases, %d differ\n", names[kind], ns[kind], bad[kind]);
    std::printf("visible: rect %u box %u; mask bits set %u; NaN-class-only float matches %d; %d cases\n", visible[1],
                visible[2], marked, nan_only, total);
    return bad[0] + bad[1] + bad[2] + bad[3] ? 1 : 0;
}
