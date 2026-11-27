// Runs hr/port/terrain/grid_mesh.cpp's tera_grid_index_count, tera_grid_mesh_init, tera_grid_mesh_fill,
// tera_strip_indices and tera_grid_write_vertices on the cases emu.py wrote and compares them with the engine's
// bitwise: the count word, or the whole data region after the call. The data region is mapped at the address emu.py
// used, so the pointers in the case data are valid here.
// Build: g++ -std=c++20 -O2 -ffp-contract=off -fno-fast-math -Ihr hr/port/tests/terrain_grid_mesh/host.cpp
//        hr/port/terrain/grid_mesh.cpp -o <scratch>/tgm_host
// Run: <scratch>/tgm_host <cases.bin>   (without an argument only the captured-facts check runs)
// The captured-facts check runs first: the 33x33 and 17x17 grids (kTeraGridDims 10 and 9) placed by
// tera_grid_mesh_init and written by tera_grid_mesh_fill must have the captured index counts 2814 and 702, strips of
// 7 vertex pairs joined by 0xffff pairs (the restart layout), and the same vertex and index bytes as hr's current
// grid builder (hr's former hr/terrain.cpp grid(), now removed; hr_grid below is its verbatim copy, kept as the reference).
#include <sys/mman.h>

#include <cstdio>
#include <algorithm>
#include <cstring>
#include <vector>

#include "port/terrain/grid_mesh.h"

using namespace hr::port::terrain;

namespace {

constexpr uint64_t kData = 0x10000000, kDataSize = 0x80000;
uint8_t* const g_data = reinterpret_cast<uint8_t*>(kData);

template <class T> bool rd(FILE* f, T& v) { return std::fread(&v, sizeof v, 1, f) == 1; }
template <class T> T* at(uint64_t a) { return reinterpret_cast<T*>(a); }

/// Verbatim copy of hr's former hr/terrain.cpp grid() (removed; hr builds the grids from this port): the reference
/// that matched the captured grid bytes
void hr_grid(uint32_t N, std::vector<float>& v, std::vector<uint16_t>& ix) {
    std::vector<int> pos((N + 1) * (N + 1), -1);
    uint32_t c0 = 0, n = 0;
    while (c0 < N + 1) {
        const uint32_t c1 = std::min(c0 + 6 + (c0 == 0 ? 1 : 0), N + 1);
        for (uint32_t z = 0; z <= N; z++)
            for (uint32_t x = c0; x < c1; x++) pos[z * (N + 1) + x] = (int)n++, v.push_back((float)x / N), v.push_back((float)z / N);
        c0 = c1;
    }
    for (uint32_t b0 = 0; b0 < N; b0 += 6)
        for (uint32_t z = 0; z < N; z++) {
            if (!ix.empty()) ix.push_back(0xffff), ix.push_back(0xffff);
            for (uint32_t x = b0; x <= std::min(b0 + 6, N); x++) ix.push_back((uint16_t)pos[z * (N + 1) + x]), ix.push_back((uint16_t)pos[(z + 1) * (N + 1) + x]);
        }
}

/// The captured facts for grid `g` (N cells a side): 0 when they hold
int captured_grid(uint32_t g, uint32_t N, uint32_t want_count) {
    int bad = 0;
    TeraGridMeshObj m;
    uint32_t vc = 0, ic = 0;
    tera_grid_mesh_init(&m, kTeraGridMeshVtable, 0, 0, g, &vc, &ic);
    if (m.cells_x != N || m.cells_y != N || m.index_count != want_count || m.vertex_count != (N + 1) * (N + 1)) {
        std::printf("grid %u: cells %u x %u, %u vertices, %u indices (want %u)\n", N, m.cells_x, m.cells_y, m.vertex_count,
                    m.index_count, want_count);
        bad++;
    }
    std::vector<uint8_t> vtx(m.vertex_count * 8);
    std::vector<uint16_t> idx(m.index_count);
    tera_grid_mesh_fill(&m, vtx.data(), idx.data());
    // the restart layout: per band (7 columns, the last one shorter) and cell row a strip of 2 (columns) indices,
    // strips joined by one 0xffff pair, no restart elsewhere
    size_t at = 0;
    for (uint32_t b0 = 0; b0 < N; b0 += 6)
        for (uint32_t z = 0; z < N; z++) {
            if (at != 0) {
                if (at + 2 > idx.size() || idx[at] != 0xffff || idx[at + 1] != 0xffff) bad++;
                at += 2;
            }
            const uint32_t cols = std::min(b0 + 6, N) - b0 + 1;
            for (uint32_t k = 0; k < 2 * cols; k++)
                if (at + k >= idx.size() || idx[at + k] == 0xffff) { bad++; break; }
            at += 2 * cols;
        }
    if (at != idx.size()) bad++;
    std::vector<float> hv;
    std::vector<uint16_t> hi;
    hr_grid(N, hv, hi);
    if (hv.size() * 4 != vtx.size() || std::memcmp(hv.data(), vtx.data(), vtx.size()) != 0) {
        std::printf("grid %u: vertices differ from hr's grid()\n", N);
        bad++;
    }
    if (hi.size() != idx.size() || std::memcmp(hi.data(), idx.data(), idx.size() * 2) != 0) {
        std::printf("grid %u: indices differ from hr's grid()\n", N);
        bad++;
    }
    std::printf("captured grid %u: %u indices, %s\n", N, m.index_count, bad ? "differs" : "matches (counts, restarts, hr bytes)");
    return bad;
}

}  // namespace

int main(int argc, char** argv) {
    const int captured = captured_grid(10, 32, 2814) + captured_grid(9, 16, 702);
    if (argc < 2) return captured ? 1 : 0;
    if (mmap(g_data, kDataSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) !=
        g_data) {
        std::perror("mmap");
        return 2;
    }
    FILE* f = std::fopen(argv[1], "rb");
    uint32_t ns[5];
    if (!f || std::fread(ns, 4, 5, f) != 5) return 2;
    const char* names[5] = {"index_count", "mesh_init", "mesh_fill", "strip_indices", "write_vertices"};
    int bad[5] = {};
    for (int kind = 0; kind < 5; kind++) {
        for (uint32_t i = 0; i < ns[kind]; i++) {
            uint32_t k, nchunks;
            if (!rd(f, k) || !rd(f, nchunks) || k != (uint32_t)kind) return 3;
            std::memset(g_data, 0, kDataSize);
            uint64_t top = kData;
            for (uint32_t c = 0; c < nchunks; c++) {
                uint64_t a;
                uint32_t len;
                if (!rd(f, a) || !rd(f, len) || a < kData || a + len > kData + kDataSize) return 3;
                if (std::fread(reinterpret_cast<void*>(a), 1, len, f) != len) return 3;
                if (a + len > top) top = a + len;
            }
            uint64_t p[16];
            uint32_t outlen;
            if (std::fread(p, 8, 16, f) != 16 || !rd(f, outlen)) return 3;
            std::vector<uint8_t> want(outlen);
            if (outlen && std::fread(want.data(), 1, outlen, f) != outlen) return 3;
            std::vector<uint8_t> got;
            switch (kind) {
                case 0: {
                    const uint32_t r = tera_grid_index_count((uint32_t)p[0], (uint32_t)p[1], (uint32_t)p[2]);
                    got.resize(4);
                    std::memcpy(got.data(), &r, 4);
                    break;
                }
                case 1:
                    tera_grid_mesh_init(at<TeraGridMeshObj>(p[0]), kTeraGridMeshVtable, p[1] + 0x170, p[2], (uint32_t)p[3],
                                        at<uint32_t>(p[1] + 0x390), at<uint32_t>(p[2] + 0xa8));
                    break;
                case 2: tera_grid_mesh_fill(at<TeraGridMeshObj>(p[0]), at<uint8_t>(p[1]), at<uint16_t>(p[2])); break;
                case 3:
                    tera_strip_indices(at<uint16_t>(p[0]), (uint32_t)p[1], (uint32_t)p[2], (uint32_t)p[3], (uint32_t)p[4],
                                       (uint32_t)p[5], (uint32_t)p[6], (uint32_t)p[7], (uint8_t)p[8]);
                    break;
                case 4:
                    tera_grid_write_vertices(at<uint8_t>(p[0]), (uint32_t)p[1], (uint32_t)p[2], (uint32_t)p[3],
                                             (uint32_t)p[4], (uint32_t)p[5], (uint32_t)p[6], (uint32_t)p[7],
                                             (uint32_t)p[8], (uint32_t)p[9], (uint32_t)p[10]);
                    break;
            }
            if (kind != 0) got.assign(g_data, g_data + (top - kData));
            bool ok = got.size() == want.size() && std::memcmp(got.data(), want.data(), got.size()) == 0;
            if (!ok) {
                if (bad[kind] < 6) {
                    std::printf("%s %u: differs (p 0x%llx 0x%llx 0x%llx 0x%llx 0x%llx 0x%llx 0x%llx 0x%llx 0x%llx)\n",
                                names[kind], i, (unsigned long long)p[0], (unsigned long long)p[1],
                                (unsigned long long)p[2], (unsigned long long)p[3], (unsigned long long)p[4],
                                (unsigned long long)p[5], (unsigned long long)p[6], (unsigned long long)p[7],
                                (unsigned long long)p[8]);
                    for (size_t b = 0, shown = 0; b < std::min(got.size(), want.size()) && shown < 4; b += 4)
                        if (std::memcmp(got.data() + b, want.data() + b, 4) != 0) {
                            uint32_t e, g;
                            std::memcpy(&e, want.data() + b, 4);
                            std::memcpy(&g, got.data() + b, 4);
                            std::printf("  +0x%zx engine %08x port %08x\n", b, e, g);
                            shown++;
                        }
                }
                bad[kind]++;
            }
        }
    }
    int total = 0;
    for (int kind = 0; kind < 5; kind++) {
        std::printf("%s: %u cases, %d differ\n", names[kind], ns[kind], bad[kind]);
        total += bad[kind];
    }
    return total || captured ? 1 : 0;
}
