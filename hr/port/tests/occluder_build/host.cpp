// Runs hr/port/cull/occluder_build.cpp's cull_occluder_proj_setup, cull_cpu_objects, cull_grid_occluder and
// hr/port/cull/depth_grid.cpp's depth_grid_stage, depth_grid_camera_write and hr/port/view/view_camera_m23.cpp's
// view_camera_m23_write on the cases emu.py wrote and compares them
// with the engine's results: every chunk of the data region word by word (NaN-class equal: the host's NaN payloads and
// default NaN sign are not the A64 ones; everything else bitwise) and, for depth_grid_camera_write, the hook call log.
// The data region is mapped at the address emu.py used, so the guest structs (GridOccluder, Frustum, ProjSetup,
// DepthGridStaging: exact layouts) are used in place; the hooks do what emu.py's stubs do.
// Build: g++ -std=c++20 -O2 -ffp-contract=off -fno-fast-math -Ihr hr/port/tests/occluder_build/host.cpp
//        hr/port/cull/occluder_build.cpp hr/port/cull/depth_grid.cpp hr/port/view/view_camera_m23.cpp
//        hr/port/math/logf.cpp -o <scratch>/ob_host
// Run: <scratch>/ob_host <cases.bin> [case]
#include <sys/mman.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "port/cull/depth_grid.h"
#include "port/cull/occluder_build.h"
#include "port/view/view_camera_m23.h"

using namespace hr::port::cull::grid;

namespace {

constexpr uint64_t kData = 0x10000000, kDataSize = 0x200000;

template <class T> T at(uint64_t a) { T v; std::memcpy(&v, reinterpret_cast<const void*>(a), sizeof v); return v; }
template <class T> bool rd(FILE* f, T& v) { return std::fread(&v, sizeof v, 1, f) == 1; }
float fb(uint64_t bits) { float f; uint32_t u = (uint32_t)bits; std::memcpy(&f, &u, 4); return f; }

std::vector<uint64_t> g_ticks, g_script, g_log;
uint64_t g_blocks_guest = 0, g_view_block_guest = 0;
const DepthGridBlock* g_blocks = nullptr;
uint64_t guest_of(const DepthGridBlock& k) { return g_blocks_guest + 0x90 * (uint64_t)(&k - g_blocks); }
uint64_t pop(std::vector<uint64_t>& v) {
    if (v.empty()) { std::fprintf(stderr, "script underrun\n"); std::exit(2); }
    const uint64_t x = v.front();
    v.erase(v.begin());
    return x;
}

bool word_equal(const uint8_t* a, const uint8_t* b, int& nan_only) {
    if (std::memcmp(a, b, 4) == 0) return true;
    float x, y;
    std::memcpy(&x, a, 4);
    std::memcpy(&y, b, 4);
    if (std::isnan(x) && std::isnan(y)) {
        nan_only++;
        return true;
    }
    return false;
}

}  // namespace

// ---- the hooks (emu.py's stubs) -------------------------------------------------------------------------------------

namespace hr::port::cull::grid {
bool mtx34_inverse(float out[3][4], const float in[3][4]) {
    std::memcpy(out, in, 0x30);
    return true;
}
void frustum_from_projection(float near_z, float far_z, float fovy, float aspect, Frustum& f, const void* projection,
                             const void* offset) {
    auto* b = reinterpret_cast<uint8_t*>(&f);
    auto* p = static_cast<const uint8_t*>(projection);
    std::memcpy(b + 0x148, p, 0x80);
    std::memcpy(b + 0x48, p + 0x80, 0x60);
    const float s[4] = {near_z, far_z, fovy, aspect};
    std::memcpy(b + 0x1c8, s, 16);
    std::memcpy(b + 0x1dc, offset, 4);
}
uint64_t os_get_system_tick() { return pop(g_ticks); }
int64_t os_ticks_to_microseconds(int64_t ticks) { return (int64_t)((uint64_t)ticks * 3u + 5u); }

uint32_t grid_block_alignment(uint64_t, DepthGridBlock& k) {
    g_log.insert(g_log.end(), {0x61, guest_of(k)});
    return (uint32_t)pop(g_script);
}
void grid_block_reserve(uint64_t, DepthGridBlock& k, uint32_t size) {
    g_log.insert(g_log.end(), {0x72, guest_of(k), size});
}
void grid_memcpy_to_guest(uint64_t dst, const void* src, uint64_t n) {
    g_log.insert(g_log.end(), {0x6d, dst, n});
    std::memcpy(reinterpret_cast<void*>(dst), src, n);
}
uint32_t grid_pool_get_flags(uint64_t pool) {
    g_log.insert(g_log.end(), {0x66, pool});
    return (uint32_t)pop(g_script);
}
void grid_pool_flush_mapped_range(uint64_t pool, uint64_t offset, uint64_t size) {
    g_log.insert(g_log.end(), {0x46, pool, offset, size});
}
}  // namespace hr::port::cull::grid

namespace hr::port::view {
uint32_t block_alignment(uint64_t fn, const ViewBlock*) {
    g_log.insert(g_log.end(), {fn == kAlignmentGetAddress ? 0x62u : 0x61u, g_view_block_guest});
    return (uint32_t)pop(g_script);
}
void guest_memcpy(uint64_t dst, uint64_t src, int64_t size) {
    g_log.insert(g_log.end(), {0x6d, dst, (uint64_t)size});
    std::memcpy(reinterpret_cast<void*>(dst), reinterpret_cast<const void*>(src), (size_t)size);
}
void guest_store(uint64_t dst, const void* src, uint32_t n) { std::memcpy(reinterpret_cast<void*>(dst), src, n); }
void guest_memset(uint64_t dst, int32_t c, int64_t n) {
    g_log.insert(g_log.end(), {0x73, dst, (uint64_t)(uint32_t)c, (uint64_t)n});
    std::memset(reinterpret_cast<void*>(dst), c, (size_t)n);
}
}  // namespace hr::port::view

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    const int64_t only = argc > 2 ? std::atoll(argv[2]) : -1;   // run only this case
    void* m = mmap(reinterpret_cast<void*>(kData), kDataSize, PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (m != reinterpret_cast<void*>(kData)) { std::perror("mmap"); return 2; }
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) { std::perror("open"); return 2; }
    uint32_t n = 0;
    if (!rd(f, n)) return 2;
    static const char* kNames[] = {"", "proj_setup", "cpu_objects", "grid_occluder", "stage", "camera_write", "m23"};
    int fails[7] = {}, counts[7] = {}, nan_only = 0, shown = 0;
    for (uint32_t c = 0; c < n; c++) {
        uint32_t kind = 0, nchunks = 0;
        if (!rd(f, kind) || !rd(f, nchunks) || kind < 1 || kind > 6) { std::fprintf(stderr, "bad case %u\n", c); return 2; }
        std::memset(m, 0, kDataSize);
        std::vector<std::pair<uint64_t, uint32_t>> chunks(nchunks);
        for (auto& [a, len] : chunks) {
            if (!rd(f, a) || !rd(f, len) || a < kData || a + len > kData + kDataSize) return 2;
            if (std::fread(reinterpret_cast<void*>(a), 1, len, f) != len) return 2;
        }
        uint64_t p[8];
        uint32_t loglen = 0;
        if (std::fread(p, 8, 8, f) != 8 || !rd(f, loglen)) return 2;
        std::vector<uint64_t> want_log(loglen);
        if (loglen && std::fread(want_log.data(), 8, loglen, f) != loglen) return 2;
        g_log.clear();
        g_script.clear();
        g_ticks.clear();
        if (only >= 0 && (int64_t)c != only) kind = 0;   // read and skip
        switch (kind) {
            case 1:
                cull_occluder_proj_setup(*reinterpret_cast<ProjSetup*>(p[0]), *reinterpret_cast<const Frustum*>(p[1]),
                                         fb(p[2]));
                break;
            case 2:
                g_ticks = {p[2], p[3]};
                cull_cpu_objects(*reinterpret_cast<GridOccluder*>(p[0]), *reinterpret_cast<const Frustum*>(p[1]));
                break;
            case 3: {
                g_ticks = {p[2], p[3]};
                const uint64_t d = p[0];
                GridDepthBuffer dbx;
                dbx.state = at<uint16_t>(d + 0x10);
                dbx.grid = reinterpret_cast<const GridSample*>(at<uint64_t>(d + 0x2cd8));
                dbx.near_z = at<float>(d + 0x2ce0);
                dbx.far_z = at<float>(d + 0x2ce4);
                dbx.aspect = at<float>(d + 0x2ce8);
                dbx.offset_arg = reinterpret_cast<const void*>(d + 0x2cf0);
                dbx.fovy = at<float>(d + 0x2d18);
                std::memcpy(dbx.view, reinterpret_cast<const void*>(d + 0x2d20), sizeof dbx.view);
                dbx.projection_arg = reinterpret_cast<const void*>(d + 0x2d80);
                dbx.camera = reinterpret_cast<const Frustum*>(d + 0x2f50);
                dbx.grid_width = at<int32_t>(d + 0x37bc);
                dbx.grid_height = at<int32_t>(d + 0x37c0);
                cull_grid_occluder(dbx, *reinterpret_cast<GridOccluder*>(p[1]));
                break;
            }
            case 4:
                depth_grid_stage(*reinterpret_cast<const GridOccluder*>(p[0] + 0x608),
                                 *reinterpret_cast<DepthGridStaging*>(p[0] + 0xd40));
                break;
            case 5: {
                const uint64_t d = p[0];
                std::vector<DepthGridBlock> blocks(p[2]);
                for (uint64_t k = 0; k < p[2]; k++) {
                    const uint64_t kb = d + 0x2bb0 + 0x90 * k, vt = at<uint64_t>(kb);
                    DepthGridBlock& b = blocks[k];
                    b.alignment_vfunc = at<uint64_t>(vt + 0x28);
                    b.reserve_vfunc = at<uint64_t>(vt + 0x40);
                    b.layout = reinterpret_cast<const hr::port::view::MemberLayout*>(at<uint64_t>(kb + 0x10));
                    b.current_cpu = at<uint64_t>(kb + 0x18);
                    b.offset = at<uint64_t>(kb + 0x20);
                    b.memory_pool = at<uint64_t>(kb + 0x30);
                    b.copy_size = at<uint32_t>(kb + 0x40);
                    b.copy_stride = at<uint16_t>(kb + 0x48);
                    b.copy_state = at<uint8_t>(kb + 0x4a);
                }
                g_blocks_guest = d + 0x2bb0;
                g_blocks = blocks.data();
                g_script = {p[3], p[4], p[5], p[6], p[7]};
                DepthGridBlocks dbx{at<uint8_t>(d + 0x13), blocks.data()};
                depth_grid_camera_write(dbx, *reinterpret_cast<const DepthGridStaging*>(p[1]));
                break;
            }
            case 6: {
                const uint64_t vr = p[0], kb = vr + 0x3e0;
                hr::port::view::ViewBlock b;
                b.alignment_vfunc = at<uint64_t>(at<uint64_t>(kb) + 0x28);
                b.layout = reinterpret_cast<const hr::port::view::MemberLayout*>(at<uint64_t>(kb + 0x10));
                b.current_cpu = at<uint64_t>(kb + 0x18);
                g_view_block_guest = kb;
                g_script = {p[1], p[2]};
                hr::port::view::view_camera_m23_write(b, at<uint64_t>(vr + 0x2d0), at<uint64_t>(vr + 0x2e0));
                break;
            }
        }
        if (kind == 0) {
            for (auto& [a, len] : chunks) std::fseek(f, len, SEEK_CUR);
            continue;
        }
        counts[kind]++;
        bool ok = g_log == want_log;
        if (!ok && shown < 10) std::printf("case %u (%s): hook log differs\n", c, kNames[kind]);
        for (auto& [a, len] : chunks) {
            std::vector<uint8_t> want(len);
            if (std::fread(want.data(), 1, len, f) != len) return 2;
            const auto* got = reinterpret_cast<const uint8_t*>(a);
            for (uint32_t o = 0; o + 4 <= len; o += 4) {
                if (word_equal(got + o, want.data() + o, nan_only)) continue;
                if (ok && shown < 10)
                    std::printf("case %u (%s): chunk %#llx +%#x: got %08x want %08x\n", c, kNames[kind],
                                (unsigned long long)a, o, at<uint32_t>(a + o),
                                (unsigned)(want[o] | want[o + 1] << 8 | want[o + 2] << 16 | (uint32_t)want[o + 3] << 24));
                ok = false;
            }
            for (uint32_t o = len & ~3u; o < len; o++) {
                if (got[o] == want[o]) continue;
                if (ok && shown < 10)
                    std::printf("case %u (%s): chunk %#llx +%#x: got byte %02x want %02x\n", c, kNames[kind],
                                (unsigned long long)a, o, got[o], want[o]);
                ok = false;
            }
        }
        if (!ok) {
            fails[kind]++;
            shown++;
        }
    }
    int total = 0;
    for (int k = 1; k <= 6; k++) {
        std::printf("%-14s %d cases, %d differ\n", kNames[k], counts[k], fails[k]);
        total += fails[k];
    }
    std::printf("NaN-class-only word differences: %d\n", nan_only);
    return total ? 1 : 0;
}
