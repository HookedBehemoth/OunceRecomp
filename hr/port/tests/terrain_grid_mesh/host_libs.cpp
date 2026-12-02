// The libs/ variant of host.cpp: runs tera::GridIndexCount, GridMeshInit, GridMeshFill, StripIndices and
// GridWriteVertices (libs/src/tera/tera_GridMesh.cpp; hr/terrain.cpp builds its grids with GridMeshInit / GridMeshFill)
// on emu.py's cases and compares the count word or every word of the data region after the call with the engine's
// (libs_compare: floats within tolerance, integers exact). The region is mapped at emu.py's address.
// Build and run: LIBS=1 hr/port/tests/run.sh terrain_grid_mesh [seed]
#include <sys/mman.h>

#include <cstdio>
#include <algorithm>
#include <cstring>
#include <new>
#include <vector>

#include "port/tests/libs_compare.h"
#include "tera/tera_GridMesh.h"

namespace {

constexpr uint64_t kData = 0x10000000, kDataSize = 0x80000;
uint8_t* const g_data = reinterpret_cast<uint8_t*>(kData);

template <class T> bool rd(FILE* f, T& v) { return std::fread(&v, sizeof v, 1, f) == 1; }
template <class T> T* at(uint64_t a) { return reinterpret_cast<T*>(a); }

constexpr uint64_t kGridMeshVtable = 0x84c789a0;

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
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
    uint32_t inexact = 0, total = 0;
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
            total++;
            switch (kind) {
                case 0: {
                    const uint32_t r = tera::GridIndexCount((uint32_t)p[0], (uint32_t)p[1], (uint32_t)p[2]);
                    got.resize(4);
                    std::memcpy(got.data(), &r, 4);
                    break;
                }
                case 1:
                    // (the mesh constructed in place, then the engine's vtable word stored over the host's)
                    tera::GridMeshInit(new (at<void>(p[0])) tera::GridMesh, p[1] + 0x170, at<tera::IndexBuffer>(p[2]), (uint32_t)p[3],
                                       at<uint32_t>(p[1] + 0x390), at<uint32_t>(p[2] + 0xa8));
                    std::memcpy(at<void>(p[0]), &kGridMeshVtable, 8);
                    break;
                case 2: tera::GridMeshFill(at<tera::GridMesh>(p[0]), at<uint8_t>(p[1]), at<uint16_t>(p[2])); break;
                case 3:
                    tera::StripIndices(at<uint16_t>(p[0]), (uint32_t)p[1], (uint32_t)p[2], (uint32_t)p[3], (uint32_t)p[4],
                                       (uint32_t)p[5], (uint32_t)p[6], (uint32_t)p[7], (uint8_t)p[8]);
                    break;
                case 4:
                    tera::GridWriteVertices(at<uint8_t>(p[0]), (uint32_t)p[1], (uint32_t)p[2], (uint32_t)p[3],
                                             (uint32_t)p[4], (uint32_t)p[5], (uint32_t)p[6], (uint32_t)p[7],
                                             (uint32_t)p[8], (uint32_t)p[9], (uint32_t)p[10]);
                    break;
            }
            if (kind != 0) got.assign(g_data, g_data + (top - kData));
            std::vector<uint32_t> gw(got.size() / 4), ww(want.size() / 4);
            std::memcpy(gw.data(), got.data(), gw.size() * 4);
            std::memcpy(ww.data(), want.data(), ww.size() * 4);
            const int cmp = got.size() == want.size() ? libs_compare::compare(gw, ww) : 2;
            if (cmp == 1) inexact++;
            bool ok = cmp != 2 && std::memcmp(got.data() + gw.size() * 4, want.data() + ww.size() * 4, got.size() % 4) == 0;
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
                            std::printf("  +0x%zx engine %08x libs %08x\n", b, e, g);
                            shown++;
                        }
                }
                bad[kind]++;
            }
        }
    }
    int nbad = 0;
    for (int kind = 0; kind < 5; kind++) {
        std::printf("%s: %u cases, %d differ\n", names[kind], ns[kind], bad[kind]);
        nbad += bad[kind];
    }
    std::printf("bitwise: %u of %u not bitwise equal (within tolerance)\n", inexact, (unsigned)total);
    return nbad ? 1 : 0;
}