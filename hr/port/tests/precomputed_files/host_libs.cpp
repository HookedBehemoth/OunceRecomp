// The libs side of the precomputed culling's file parsers: game::PrecomputedCullingSet::Parse and
// PrecomputedCullingBoxTable::Parse (libs/src/game/game_PrecomputedCulling.cpp) on emu.py's files, in place. Compared
// exactly: the result, the region after the call, the allocations and frees.
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <new>
#include <vector>

#include "game/game_PrecomputedCulling.h"

namespace {
constexpr uint64_t D = 0x10000000, HEAP = 0x100, DATA = 0x400, MEM = 0x1000;
constexpr size_t kSize = 0x2000;
uint8_t* const g_data = reinterpret_cast<uint8_t*>(D);
struct Entry { uint64_t id, a; bool operator==(const Entry&) const = default; };
std::vector<Entry> g_log;
struct Head { uint32_t kind, size, ok, result; } g_head;
uint32_t g_allocations;
template <class T> T& at(uint64_t a) { return *reinterpret_cast<T*>(D + a); }
}  // namespace

void* operator new[](std::size_t size, sead::Heap*, int, const std::nothrow_t&) noexcept {
    g_log.push_back({1, size});
    const uint32_t i = g_allocations++;
    return i < g_head.ok ? reinterpret_cast<void*>(D + MEM + 0x800 * (i & 1)) : nullptr;
}
namespace nn::os {
void LockMutex(MutexType*) {}
void UnlockMutex(MutexType*) {}
}  // namespace nn::os
namespace game {
void FreePrecomputedCullingTable(u64* p, sead::Heap*) { g_log.push_back({2, reinterpret_cast<uint64_t>(p)}); }
}  // namespace game

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(g_data, kSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != g_data) return 2;
    FILE* f = std::fopen(argv[1], "rb");
    uint32_t n, bad = 0, trues[2] = {};
    if (!f || std::fread(&n, 4, 1, f) != 1) return 2;
    std::vector<uint8_t> after(kSize);
    for (uint32_t c = 0; c < n; c++) {
        uint32_t count;
        if (std::fread(&g_head, sizeof g_head, 1, f) != 1 || std::fread(g_data, kSize, 1, f) != 1 || std::fread(after.data(), kSize, 1, f) != 1 ||
            std::fread(&count, 4, 1, f) != 1) return 2;
        std::vector<Entry> want(count);
        if (count && std::fread(want.data(), sizeof(Entry), count, f) != count) return 2;
        g_log.clear();
        g_allocations = 0;
        auto* heap = &at<sead::Heap*>(HEAP);
        const bool got = g_head.kind == 0
                             ? at<game::PrecomputedCullingSet>(0).Parse(g_data + DATA, g_head.size, reinterpret_cast<sead::Heap*>(heap))
                             : at<game::PrecomputedCullingBoxTable>(0).Parse(g_data + DATA, g_head.size, reinterpret_cast<sead::Heap*>(heap));
        trues[g_head.kind] += g_head.result;
        const char* what = got == (g_head.result != 0) ? nullptr : "result";
        size_t where = 0;
        for (size_t i = 0; i < kSize && !what; i++)
            if (g_data[i] != after[i]) what = "data", where = i;
        if (!what && g_log != want) what = "log";
        if (what && bad++ < 12) std::printf("case %u kind %u: %s at %zx, result %d engine %u\n", c, g_head.kind, what, where, got, g_head.result);
    }
    std::printf("parsed: %u, %u\n%u cases, %u differ\n", trues[0], trues[1], n, bad);
    return bad != 0;
}
