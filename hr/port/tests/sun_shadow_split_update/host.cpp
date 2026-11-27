// Compares hr/port/shadow/sun_shadow_split_update.cpp with the engine's results from emu.py: every byte of the mutable
// regions (Q, the focus views, K, the three F, their splits / margins arrays, the cascade records, the clip planes and
// the B28 records) bitwise, with the guest pointers put back first, and the hook calls (the target refresh's
// argument; each debug print's format and the arguments it reads: d bits, w3, the string choice). No masks.
// Build and run: hr/port/tests/run.sh sun_shadow_split_update [seed]
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "port/shadow/sun_shadow_split_update.h"

using namespace hr::port::shadow;

namespace {

struct Region { uint64_t base; uint32_t size; };
constexpr Region kReg[13] = {
    {0x100000, 0x108}, {0x101000, 0x30}, {0x110000, 0x19e8}, {0x120000, 3 * 0x15d0}, {0x130000, 0x60},
    {0x131000, 0x60}, {0x140000, 12 * 0x628}, {0x150000, 6 * 0x14}, {0x160000, 0x1e4}, {0x161000, 0x6a4},
    {0x170000, 0x7224}, {0x180000, 0x230}, {0x181000, 3 * 0x790},
};
constexpr int kMutable[] = {0, 1, 2, 3, 4, 5, 6, 7, 12};
alignas(16) uint8_t g_mem[13][0x4a00];
static_assert(sizeof(g_mem[0]) >= 12 * 0x628 && sizeof(g_mem[0]) >= 0x4170);
alignas(16) uint8_t g_ds[0x7230];

uint8_t* host_of(int r) { return r == 10 ? g_ds : g_mem[r]; }

/// (region, offset) of every pointer field
struct PtrField { int r; uint32_t off; };
std::vector<PtrField> ptr_fields() {
    std::vector<PtrField> v = {{0, 0x8}, {0, 0x18}, {2, 0xd60}, {2, 0x19e0}, {11, 0x228}};
    for (uint32_t i = 0; i < 3; i++)
        for (uint32_t o : {0x330u, 0x378u, 0x390u}) v.push_back({3, 0x15d0 * i + o});
    return v;
}

uint64_t to_host(uint64_t g) {
    for (int r = 0; r < 13; r++)
        if (g >= kReg[r].base && g < kReg[r].base + kReg[r].size) return reinterpret_cast<uint64_t>(host_of(r)) + (g - kReg[r].base);
    return g;
}
uint64_t to_guest(uint64_t h) {
    for (int r = 0; r < 13; r++) {
        const uint64_t b = reinterpret_cast<uint64_t>(host_of(r));
        if (h >= b && h < b + kReg[r].size) return kReg[r].base + (h - b);
    }
    return h;
}

struct Log { uint32_t kind; uint64_t a; int64_t b; uint64_t c; uint64_t d[8]; };
std::vector<Log> g_log;

template <class T> T rd(FILE* f) { T v; if (std::fread(&v, sizeof v, 1, f) != 1) { std::fprintf(stderr, "short read\n"); std::exit(2); } return v; }

}  // namespace

namespace hr::port::shadow {
void split_target_refresh(uint8_t* target) { g_log.push_back({0, to_guest(reinterpret_cast<uint64_t>(target)), 0, 0, {}}); }
void split_debug_print(SplitPrint format, int32_t i, uint32_t s, const double d[8]) {
    Log l{1, static_cast<uint64_t>(format), i, s ? 0x83d39671ull : 0x83cfdd43ull, {}};
    std::memcpy(l.d, d, sizeof l.d);
    g_log.push_back(l);
}
}  // namespace hr::port::shadow

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    const uint32_t n = rd<uint32_t>(f);
    const auto ptrs = ptr_fields();
    uint32_t bad = 0, bad_log = 0, shown = 0;
    std::vector<uint8_t> before[13];
    for (uint32_t c = 0; c < n; c++) {
        const uint64_t seed = rd<uint64_t>(f);
        const uint32_t view = rd<uint32_t>(f), x3 = rd<uint32_t>(f), x5 = rd<uint32_t>(f);
        uint64_t s = seed;
        for (int r = 0; r < 13; r++) {
            uint8_t* m = host_of(r);
            for (uint32_t i = 0; i < kReg[r].size; i += 8) {
                s ^= s << 13; s ^= s >> 7; s ^= s << 17;
                std::memcpy(m + i, &s, kReg[r].size - i < 8 ? kReg[r].size - i : 8);
            }
        }
        const uint32_t np = rd<uint32_t>(f);
        for (uint32_t i = 0; i < np; i++) {
            const uint8_t r = rd<uint8_t>(f);
            const uint32_t off = rd<uint32_t>(f), len = rd<uint32_t>(f);
            if (std::fread(host_of(r) + off, 1, len, f) != len) return 2;
        }
        for (int r = 0; r < 13; r++) before[r].assign(host_of(r), host_of(r) + kReg[r].size);
        std::vector<uint8_t> want[13];
        for (int r : kMutable) want[r] = before[r];
        const uint32_t nc = rd<uint32_t>(f);
        for (uint32_t i = 0; i < nc; i++) {
            const uint8_t r = rd<uint8_t>(f);
            const uint32_t off = rd<uint32_t>(f);
            want[r][off] = rd<uint8_t>(f);
        }
        std::vector<Log> want_log(rd<uint32_t>(f));
        for (auto& l : want_log) {
            l.kind = rd<uint32_t>(f); l.a = rd<uint64_t>(f); l.b = rd<int64_t>(f); l.c = rd<uint64_t>(f);
            for (auto& d : l.d) d = rd<uint64_t>(f);
        }
        // the guest pointers to host pointers
        for (const auto& p : ptrs) {
            uint64_t g;
            std::memcpy(&g, host_of(p.r) + p.off, 8);
            const uint64_t h = to_host(g);
            std::memcpy(host_of(p.r) + p.off, &h, 8);
        }
        g_log.clear();
        auto* q = reinterpret_cast<SunShadowQuality*>(host_of(0));
        const auto* cam = reinterpret_cast<const SplitCamera*>(host_of(8));
        const auto* dr = x3 ? reinterpret_cast<const SplitDepthRange*>(host_of(9)) : nullptr;
        const auto* ds = reinterpret_cast<const SplitDepthSource*>(host_of(10));
        auto* b28 = x5 ? reinterpret_cast<SplitB28*>(host_of(11)) : nullptr;
        sun_shadow_split_update(*q, view, *cam, dr, *ds, b28);
        for (const auto& p : ptrs) {
            uint64_t h;
            std::memcpy(&h, host_of(p.r) + p.off, 8);
            const uint64_t g = to_guest(h);
            std::memcpy(host_of(p.r) + p.off, &g, 8);
        }
        bool differ = false;
        for (int r : kMutable) {
            if (std::memcmp(host_of(r), want[r].data(), kReg[r].size) != 0) {
                differ = true;
                if (shown < 10) {
                    for (uint32_t i = 0; i < kReg[r].size; i++)
                        if (host_of(r)[i] != want[r][i]) {
                            std::printf("case %u: region %d +0x%x: port %02x engine %02x\n", c, r, i, host_of(r)[i], want[r][i]);
                            break;
                        }
                }
            }
        }
        // the log: the fields each format reads
        bool log_differ = g_log.size() != want_log.size();
        for (size_t i = 0; !log_differ && i < g_log.size(); i++) {
            const Log &a = g_log[i], &b = want_log[i];
            if (a.kind != b.kind || a.a != b.a) { log_differ = true; break; }
            if (a.kind == 0) continue;
            int nd = 0; bool w3 = false, x4 = false;
            switch (a.a) {
                case 0: nd = 7; break;
                case 1: nd = 4; w3 = true; break;
                case 2: nd = 8; w3 = true; x4 = true; break;
                case 3: nd = 4; w3 = true; break;
            }
            if (w3 && static_cast<int32_t>(a.b) != static_cast<int32_t>(b.b)) log_differ = true;
            if (x4 && a.c != b.c) log_differ = true;
            for (int j = 0; j < nd; j++) if (a.d[j] != b.d[j]) log_differ = true;
        }
        if (log_differ && shown < 10) std::printf("case %u: hook log differs (port %zu, engine %zu entries)\n", c, g_log.size(), want_log.size());
        if (differ || log_differ) shown++;
        bad += differ || log_differ;
        bad_log += log_differ;
    }
    std::printf("%u cases, %u differ (%u in the hook log)\n", n, bad, bad_log);
    return bad != 0;
}
