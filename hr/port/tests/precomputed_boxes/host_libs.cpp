// The libs side of the precomputed culling's update parts: game::PrecomputedCulling::KeepPreviousBoxes, FindBoxes,
// ActivateLists and AddBasePosition (libs/src/game/game_PrecomputedCulling.cpp) on emu.py's objects, in place. The region (the candidates'
// padding bytes apart) and the mutex calls are compared exactly, but a candidate's priority (a distance cut to an integer)
// may be one off.
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "game/game_PrecomputedCulling.h"

namespace {
constexpr uint64_t D = 0x10000000, CAND = 0x900, GRID = 0x1000;
constexpr size_t kSize = 0x2000;
uint8_t* const g_data = reinterpret_cast<uint8_t*>(D);
struct Entry { uint32_t id, a; bool operator==(const Entry&) const = default; };
std::vector<Entry> g_log;
uint32_t low(const void* p) { return static_cast<uint32_t>(reinterpret_cast<uint64_t>(p)); }
template <class T> T& at(uint64_t a) { return *reinterpret_cast<T*>(D + a); }
}  // namespace

namespace nn::os {
void LockMutex(MutexType* p) { g_log.push_back({4, low(p)}); }
void UnlockMutex(MutexType* p) { g_log.push_back({5, low(p)}); }
}  // namespace nn::os

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(g_data, kSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != g_data) return 2;
    FILE* f = std::fopen(argv[1], "rb");
    uint32_t n, bad = 0, off_by_one = 0;
    if (!f || std::fread(&n, 4, 1, f) != 1) return 2;
    std::vector<uint8_t> after(kSize);
    for (uint32_t c = 0; c < n; c++) {
        struct { uint32_t kind; int32_t positions; uint32_t event, grid; } h;
        uint32_t count;
        if (std::fread(&h, sizeof h, 1, f) != 1 || std::fread(g_data, kSize, 1, f) != 1 || std::fread(after.data(), kSize, 1, f) != 1 ||
            std::fread(&count, 4, 1, f) != 1) return 2;
        std::vector<Entry> want(count);
        if (count && std::fread(want.data(), sizeof(Entry), count, f) != count) return 2;
        g_log.clear();
        auto& culling = at<game::PrecomputedCulling>(0);
        if (h.kind == 0) culling.KeepPreviousBoxes();
        if (h.kind == 1) culling.FindBoxes(at<game::PrecomputedCullingBoxTable>(0x300), &at<nn::util::Float3>(0x600), h.positions, h.event != 0);
        if (h.kind == 2) culling.ActivateLists(h.grid ? &at<game::PlacementGrid>(GRID) : nullptr);
        if (h.kind == 3) culling.AddBasePosition(at<nn::util::Float3>(0x600));
        const char* what = nullptr;
        size_t where = 0;
        bool one = false;
        for (size_t i = 0; i < 12 && !what; i++) {
            int32_t a, b;
            std::memcpy(&a, g_data + CAND + 16 * i + 8, 4), std::memcpy(&b, &after[CAND + 16 * i + 8], 4);
            if (a == b + 1 || a + 1 == b) one = true, std::memcpy(&after[CAND + 16 * i + 8], &a, 4);
        }
        for (size_t i = 0; i < kSize && !what; i++) {
            if (i >= CAND && i < CAND + 0xc0 && (i & 0xf) > 0xc) continue;
            if (g_data[i] != after[i]) what = "data", where = i;
        }
        if (!what && g_log != want) what = "log";
        off_by_one += one;
        if (what && bad++ < 12) std::printf("case %u kind %u: %s at %zx\n", c, h.kind, what, where);
    }
    std::printf("%u cases, %u differ\npriorities one off: %u cases\n", n, bad, off_by_one);
    return bad != 0;
}
