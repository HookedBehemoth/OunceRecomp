// Compares hr/port/shadow/shadow_body_clip.cpp (the box functions f_83566170 / f_83566350 with f_835665b0, the body
// clip f_835671e0 with its callees) with the engine's results from emu.py: the two out boxes and every word of the body
// and its polygon storage after the clip. The case's bytes are mapped at the engine's addresses; the body is used in
// place (ShadowBody's layout is the engine's), the record is a model filled from its bytes.
// Build and run: hr/port/tests/run.sh shadow_body_clip [seed]
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "port/shadow/shadow_body_clip.h"

using namespace hr::port::shadow;

namespace {
constexpr uintptr_t kData = 0x10000000, kDataSize = 0x20000;
constexpr uintptr_t REC = 0x10000000, BOX = 0x10000700, OUT1 = 0x10000740, OUT2 = 0x10000760, PLANE = 0x10000780,
                    BODY = 0x10000800;
FILE* fin;
void rd(void* p, size_t n) {
    if (std::fread(p, n, 1, fin) != 1) { std::puts("short read"); std::exit(2); }
}
uint32_t rd32() { uint32_t v; rd(&v, 4); return v; }
template <class T> T at(uintptr_t a) { T v; std::memcpy(&v, reinterpret_cast<const void*>(a), sizeof v); return v; }
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(reinterpret_cast<void*>(kData), kDataSize, PROT_READ | PROT_WRITE,
             MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != reinterpret_cast<void*>(kData)) {
        std::puts("mmap failed");
        return 2;
    }
    fin = std::fopen(argv[1], "rb");
    if (!fin) return 2;
    const uint32_t n = rd32();
    uint32_t bad = 0, shown = 0;
    for (uint32_t c = 0; c < n; c++) {
        std::memset(reinterpret_cast<void*>(kData), 0, kDataSize);
        const uint32_t nb = rd32();
        for (uint32_t b = 0; b < nb; b++) {
            const uint32_t addr = rd32(), len = rd32();
            rd(reinterpret_cast<void*>(static_cast<uintptr_t>(addr)), len);
        }
        std::vector<uint32_t> want(rd32());
        rd(want.data(), 4 * want.size());

        CascadeFitRecord r;
        for (int k = 0; k < 3; k++) r.corner_min[k] = at<int32_t>(REC + 0x138 + 4 * k), r.corner_max[k] = at<int32_t>(REC + 0x148 + 4 * k);
        std::memcpy(r.light_view, reinterpret_cast<void*>(REC + 0x158), 48);
        std::memcpy(r.light_proj, reinterpret_cast<void*>(REC + 0x188), 64);
        const float* box = reinterpret_cast<const float*>(BOX);
        shadow_box_light_extent(r, reinterpret_cast<float*>(OUT1), box);
        shadow_box_projected_extent(r, reinterpret_cast<float*>(OUT2), box);
        ShadowBody& body = *reinterpret_cast<ShadowBody*>(BODY);
        shadow_body_clip_plane(body, at<float>(BODY + 0xb0), reinterpret_cast<const float*>(PLANE));

        std::vector<uint32_t> out(12);
        std::memcpy(out.data(), reinterpret_cast<void*>(OUT1), 48);
        const size_t nw = (kDataSize - (BODY - kData)) / 4;
        out.resize(12 + nw);
        std::memcpy(out.data() + 12, reinterpret_cast<void*>(BODY), 4 * nw);
        if (out != want) {
            bad++;
            if (shown++ < 8) {
                std::printf("case %u differs\n", c);
                for (size_t i = 0, k = 0; i < out.size() && i < want.size() && k < 8; i++)
                    if (out[i] != want[i])
                        std::printf("  word %zu (%s +%#zx) port %08x engine %08x\n", i, i < 12 ? "boxes" : "body",
                                    i < 12 ? 4 * i : 4 * (i - 12), out[i], want[i]), k++;
            }
        }
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad ? 1 : 0;
}
