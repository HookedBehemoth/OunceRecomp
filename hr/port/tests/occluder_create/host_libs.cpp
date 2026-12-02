// gsys::GridOccluder::Create (libs/src/gsys/gsys_OccluderCreate.cpp) on the arenas of emu.py, in place, with the same
// bump heap: the allocations in order and every byte of the arena.
// Build and run: LIBS=1 hr/port/tests/run.sh occluder_create [seed]
#include <sys/mman.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "gsys/gsys_Occluder.h"
#include "sead/sead_Delegate1.h"

namespace {
using Entry = std::array<uint64_t, 3>;
std::vector<Entry> got, want;
FILE* fin;
void rd(void* p, size_t n) { if (n && std::fread(p, n, 1, fin) != 1) { std::puts("short read"); std::exit(2); } }
template <class T> T get() { T v; rd(&v, sizeof v); return v; }
constexpr uint64_t kOccluder = 0x10000000, kPool = kOccluder + 0x800, kHeap = 0x30000100, kDebugHeap = 0x30000110;
uint64_t g_next;
uint32_t g_fail;
}  // namespace

void* operator new[](std::size_t size, sead::Heap* pHeap, s32 alignment, const std::nothrow_t&) noexcept {
    const size_t k = got.size();
    got.push_back({reinterpret_cast<uint64_t>(pHeap), size, static_cast<uint64_t>(alignment)});
    if (g_fail >> k & 1) return nullptr;
    void* p = reinterpret_cast<void*>(g_next);
    g_next = (g_next + size + 15) & ~15ull;
    return p;
}

int main(int argc, char** argv) {
    if (argc < 2 || !(fin = std::fopen(argv[1], "rb"))) return 2;
    const auto n = get<uint32_t>();
    const auto base = get<uint64_t>();
    const auto size = get<uint32_t>();
    void* mem = reinterpret_cast<void*>(base);
    if (mmap(mem, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != mem) return 2;
    std::vector<uint32_t> after(size / 4);
    uint32_t bad = 0;
    for (uint32_t c = 0; c < n; c++) {
        const auto w = get<int32_t>(), h = get<int32_t>();
        const auto debug = get<uint32_t>();
        g_fail = get<uint32_t>();
        rd(mem, size);
        want.resize(get<uint32_t>());
        rd(want.data(), want.size() * sizeof(Entry));
        rd(after.data(), size);
        got.clear();
        g_next = kPool;
        reinterpret_cast<gsys::GridOccluder*>(kOccluder)
            ->Create(w, h, reinterpret_cast<sead::Heap*>(kHeap), debug ? reinterpret_cast<sead::Heap*>(kDebugHeap) : nullptr);
        const bool calls = got != want;
        if (!calls && !std::memcmp(mem, after.data(), size)) continue;
        if (bad++ < 5) {
            std::printf("case %u: %d x %d debug %u fail %x%s (%zu %zu)\n", c, w, h, debug, g_fail, calls ? " calls" : "", got.size(), want.size());
            const auto* p = static_cast<const uint32_t*>(mem);
            for (uint32_t i = 0, k = 0; i < size / 4 && k < 6; i++)
                if (p[i] != after[i]) k++, std::printf("  +%05x libs %08x engine %08x\n", 4 * i, p[i], after[i]);
        }
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
