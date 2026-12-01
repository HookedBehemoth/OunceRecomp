// The libs/ variant of host.cpp: compares tera::ViewMaskCameraPlanes, gsys::TestOccluderRect, tera::OccluderBoxTest
// and tera::ViewMaskBuild (libs/src/tera/tera_Height.cpp, libs/src/gsys/gsys_Occluder.cpp) with the engine's from
// emu.py: the volume's words (libs_compare: floats within tolerance, the engine's fused multiply-adds round apart from
// libs' separate operations), the occluder results and the mask bitwise. The data region is mapped at the address emu.py used and used in place (gsys::GridOccluder,
// tera::MaskCamera, tera::MaskVolume, tera::CascadeSystem and the records have the engine's layouts).
// Build and run: LIBS=1 hr/port/tests/run.sh terrain_view_mask [seed]
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "gsys/gsys_Occluder.h"
#include "port/tests/libs_compare.h"
#include "tera/tera_Height.h"

namespace {
constexpr uint64_t kData = 0x10000000, kDataSize = 0x100000;
uint8_t* const g_data = reinterpret_cast<uint8_t*>(kData);

template <class T> T at(uint64_t a) { T v; std::memcpy(&v, reinterpret_cast<const void*>(a), sizeof v); return v; }
template <class T> bool rd(FILE* f, T& v) { return std::fread(&v, sizeof v, 1, f) == 1; }
float fb(uint64_t bits) { float f; uint32_t u = static_cast<uint32_t>(bits); std::memcpy(&f, &u, 4); return f; }
const gsys::GridOccluder& occluder(uint64_t a) { return *reinterpret_cast<const gsys::GridOccluder*>(a); }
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
    int bad[4] = {}, total = 0;
    uint32_t visible[4] = {}, marked = 0;
    for (int kind = 0; kind < 4; kind++) {
        for (uint32_t i = 0; i < ns[kind]; i++) {
            uint32_t k, nchunks;
            if (!rd(f, k) || !rd(f, nchunks) || k != static_cast<uint32_t>(kind)) return 3;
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
                tera::MaskVolume q;
                std::memcpy(&q, reinterpret_cast<const void*>(p[0]), sizeof q);
                tera::ViewMaskCameraPlanes(q, *reinterpret_cast<const tera::MaskCamera*>(p[1]), fb(p[2]));
                const uint8_t* g = reinterpret_cast<const uint8_t*>(&q);
                for (uint32_t off = 0; off < 0xe0; off += 4) {
                    const uint32_t ew = at<uint32_t>(reinterpret_cast<uint64_t>(want.data() + off));
                    const uint32_t gw = at<uint32_t>(reinterpret_cast<uint64_t>(g + off));
                    if (!libs_compare::near(gw, ew)) {
                        if (bad[kind] < 6)
                            std::printf("%s %u: +0x%x engine %08x libs %08x\n", names[kind], i, off,
                                        at<uint32_t>(reinterpret_cast<uint64_t>(want.data() + off)),
                                        at<uint32_t>(reinterpret_cast<uint64_t>(g + off)));
                        ok = false;
                    }
                }
            } else if (kind == 1) {
                got = gsys::TestOccluderRect(occluder(p[0]), *reinterpret_cast<const gsys::OccluderRect*>(p[1]), fb(p[2]));
                ok = got == res;
                visible[kind] += res == 0;
            } else if (kind == 2) {
                got = tera::OccluderBoxTest(occluder(p[0]), reinterpret_cast<const float*>(p[1]),
                                            reinterpret_cast<const float*>(p[2]), fb(p[3]));
                ok = got == res;
                visible[kind] += res == 0;
            } else {
                tera::ViewMaskArgs a{};
                a.deformables = reinterpret_cast<const tera::DeformableList*>(p[1]);
                a.tera_view = static_cast<uint32_t>(p[2]);
                a.camera_index = static_cast<uint32_t>(p[3]);
                a.camera = reinterpret_cast<const tera::MaskCamera*>(p[4]);
                a.occluder = p[5] ? &occluder(p[5]) : nullptr;
                a.record_count = at<int32_t>(p[6]);
                a.records = reinterpret_cast<tera::Record* const*>(at<uint64_t>(p[6] + 8));
                a.mask_records = static_cast<uint32_t>(p[7]);
                a.far_override = fb(p[8]);
                a.cascade_pass = (p[9] & 1) != 0;
                a.deformable_group = static_cast<uint32_t>(p[10]);
                a.cascades = reinterpret_cast<const tera::CascadeSystem*>(p[11]);
                uint64_t* mask = reinterpret_cast<uint64_t*>(p[0]);
                tera::ViewMaskBuild(mask, a);
                ok = std::memcmp(mask, want.data(), outlen) == 0;
                for (int w = 0; w < 64; w++) marked += __builtin_popcountll(mask[w] & 0x5555555555555555ull);
                if (!ok && bad[kind] < 6) {
                    for (int w = 0; w < 64; w++) {
                        const uint64_t e = at<uint64_t>(reinterpret_cast<uint64_t>(want.data() + 8 * w));
                        if (e != mask[w])
                            std::printf("%s %u: word %d engine %016llx libs %016llx\n", names[kind], i, w,
                                        static_cast<unsigned long long>(e), static_cast<unsigned long long>(mask[w]));
                    }
                }
            }
            if (!ok) {
                if ((kind == 1 || kind == 2) && bad[kind] < 6) std::printf("%s %u: engine %u libs %u\n", names[kind], i, res, got);
                bad[kind]++;
            }
        }
    }
    for (int kind = 0; kind < 4; kind++) std::printf("%s: %u cases, %d differ\n", names[kind], ns[kind], bad[kind]);
    std::printf("visible: rect %u box %u; mask bits set %u; %d cases\n", visible[1], visible[2], marked, total);
    return bad[0] + bad[1] + bad[2] + bad[3] ? 1 : 0;
}
