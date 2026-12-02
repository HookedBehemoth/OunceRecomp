// The libs side of DepthBufferEx's depth grid read back: agl::DepthBufferEx::ReadDepthGrid (agl_DepthBufferEx.cpp) on
// emu.py's objects, in place. The two blocks become host objects with the case's fields and alignment. Compared exactly:
// the region after the call (the blocks' virtual table words apart) and the calls in order (the cache invalidations and
// the block's +0x40 slot).
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <new>
#include <vector>

#include "agl/agl_OcclusionDepth.h"

namespace {
constexpr uint64_t D = 0x10000000;
constexpr size_t kSize = 0x14000;
constexpr uint64_t kNone = 0x834bc140;
uint8_t* const g_data = reinterpret_cast<uint8_t*>(D);
struct Entry {
    uint64_t v[4];
};
std::vector<Entry> g_log;
bool g_silent[2];

uint64_t Addr(const void* p) { return reinterpret_cast<uint64_t>(p); }

struct Block final : agl::ShaderStorageBlock {
    Block() {}
    void BeginCpuRead(u32 size) const override {
        if (!g_silent[(Addr(this) - D - 0x2bb0) / 0x90]) g_log.push_back({{1, Addr(this), size, 0}});
    }
};
static_assert(sizeof(Block) == 0x90);
}  // namespace

namespace agl::detail {
void InvalidateMappedRange(MemoryPool* pPool, s64 offset, s64 size) {
    g_log.push_back({{2, Addr(pPool), static_cast<uint64_t>(offset), static_cast<uint64_t>(size)}});
}
}  // namespace agl::detail
int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(g_data, kSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != g_data) return 2;
    FILE* f = std::fopen(argv[1], "rb");
    uint32_t n, bad = 0;
    if (!f || std::fread(&n, 4, 1, f) != 1) return 2;
    std::vector<uint8_t> after(kSize);
    for (uint32_t c = 0; c < n; c++) {
        uint32_t count;
        if (std::fread(g_data, kSize, 1, f) != 1 || std::fread(after.data(), kSize, 1, f) != 1 || std::fread(&count, 4, 1, f) != 1) return 2;
        std::vector<Entry> want(count);
        if (count && std::fread(want.data(), sizeof(Entry), count, f) != count) return 2;
        g_log.clear();
        for (int k = 0; k < 2; k++) {
            uint8_t* p = g_data + 0x2bb0 + 0x90 * k;
            uint64_t vt, slot;
            std::memcpy(&vt, p, 8), std::memcpy(&slot, reinterpret_cast<void*>(vt + 0x40), 8);
            g_silent[k] = slot == kNone;
            // (the virtual table word is the host class's, the rest stays the case's)
            alignas(8) uint8_t host[sizeof(Block)];
            new (host) Block;
            std::memcpy(p, host, 8);
            std::memcpy(after.data() + 0x2bb0 + 0x90 * k, host, 8);
        }
        reinterpret_cast<agl::DepthBufferEx*>(g_data)->ReadDepthGrid();
        const char* what = nullptr;
        size_t at = 0;
        for (size_t i = 0; i < kSize && !what; i++)
            if (g_data[i] != after[i]) what = "data", at = i;
        if (!what && (g_log.size() != want.size() || std::memcmp(g_log.data(), want.data(), count * sizeof(Entry)) != 0)) what = "log";
        if (what && bad++ < 12) std::printf("case %u: %s at %zx (%zu calls, engine %u)\n", c, what, at, g_log.size(), count);
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
