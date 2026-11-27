// Compares hr/port/shadow/shadow_cascade_words.cpp with the engine's block writes from emu.py: m7 (the 4 matrices),
// m8 (splits), m9 (bias) and m25's first 0x128 bytes (matrices, texel, splits, bias). No masks.
// Build and run: hr/port/tests/run.sh shadow_cascade_words [seed]
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "port/shadow/shadow_cascade_words.h"

using namespace hr::port::shadow;

namespace {

constexpr uintptr_t kData = 0x10000000, kDataSize = 0x10000;
constexpr uintptr_t A = 0x10000000, CFG = 0x10001000, F = 0x10003000, RECS = 0x10006000, A1 = 0x10008100,
                    V0 = 0x10009000, IDB = 0x1000c000, TEXB = 0x1000c100;

FILE* fin;
void rd(void* p, size_t n) {
    if (std::fread(p, n, 1, fin) != 1) { std::puts("short read"); std::exit(2); }
}
uint32_t rd32() { uint32_t v; rd(&v, 4); return v; }
template <class T> T at(uintptr_t a) { T v; std::memcpy(&v, reinterpret_cast<const void*>(a), sizeof v); return v; }

DepthShadowConfig g_cfg;
SunShadowView g_f[2];
CascadeFitRecord g_rec[4];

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

        g_cfg = {};
        g_cfg.unk_4e0 = at<uint8_t>(CFG + 0x4e0), g_cfg.create_depth_shadow = at<uint8_t>(CFG + 0xa40);
        g_cfg.unk_19f8 = at<uint8_t>(CFG + 0x19f8), g_cfg.shadow_bias = at<float>(CFG + 0x1b38);
        g_cfg.unk_1bd8 = at<uint8_t>(CFG + 0x1bd8);
        for (int k = 0; k < 4; k++) {
            g_rec[k] = {};
            std::memcpy(g_rec[k].tex_matrix, reinterpret_cast<void*>(RECS + 0x628 * k + 0x2a8), 64);
        }
        for (int k = 0; k < 2; k++) {
            const uintptr_t b = F + 0x15d0 * k;
            g_f[k] = {};
            g_f[k].cascade_count = at<int32_t>(b + 0x250);
            g_f[k].cascade_near = reinterpret_cast<float*>(at<uint64_t>(b + 0x330));
            g_f[k].record_count = at<uint32_t>(b + 0x388), g_f[k].records = g_rec;
            g_f[k].unk_408 = at<int32_t>(b + 0x408), g_f[k].unk_428 = at<int32_t>(b + 0x428);
        }
        SunShadowModuleView a;
        a.config = &g_cfg;
        a.shadow_count = at<uint32_t>(A + 0x278), a.shadows = g_f;
        a.view_enable = at<uint32_t>(A + 0x360);
        a.override_on = at<uint8_t>(A + 0x370), a.split_offset = at<float>(A + 0x374);
        float inv[12];
        std::memcpy(inv, reinterpret_cast<void*>(V0 + 0x30), 48);
        ShadowCascadeWordDefaults d;
        d.identity = reinterpret_cast<const float*>(IDB), d.texel = reinterpret_cast<const float*>(TEXB);
        ShadowCascadeWords w;
        shadow_cascade_words(a, at<uint8_t>(A1 + 8), inv, d, w);

        std::vector<uint32_t> out;
        auto put = [&](const float* p, int k) {
            for (int i = 0; i < k; i++) { uint32_t u; std::memcpy(&u, p + i, 4); out.push_back(u); }
        };
        put(&w.matrices[0][0], 64), put(w.splits, 4), put(w.bias, 2);
        put(&w.matrices[0][0], 64), put(w.texel, 4), put(w.splits, 4), put(w.bias, 2);
        if (out != want) {
            bad++;
            if (shown++ < 8) {
                std::printf("case %u:\n", c);
                for (size_t i = 0, k = 0; i < out.size() && i < want.size() && k < 8; i++)
                    if (out[i] != want[i]) std::printf("  out[%zu] port %08x engine %08x\n", i, out[i], want[i]), k++;
            }
        }
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
