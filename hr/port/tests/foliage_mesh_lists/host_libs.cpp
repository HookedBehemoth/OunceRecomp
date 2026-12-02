// Tests gsys::FoliageMeshObjects::ResetLists (libs/src/gsys/gsys_FoliageMeshLists.cpp, with FoliageMeshPlacement::ReadBack)
// against cull_gpu_lists_reset 0x80361c80 with cull_gpu_list_reset_one and report_reader_b: the calls in order and every
// byte of the region after, exactly, in place at the emulator's address.
// Stubs: the lists' blocks' step before a read (virtual; a placement's own block has the class's, which does nothing), the memory pools' flush and invalidate.
// Not tested: a block class that is neither storage nor has its alignment at +0x88.
// Build and run: LIBS=1 hr/port/tests/run.sh foliage_mesh_lists [seed]
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "gsys/gsys_Foliage.h"

namespace {
constexpr uint64_t kD = 0x10000000, kRSize = 0x30000;
struct Entry { uint32_t id; uint64_t a[3]; };
std::vector<Entry> g_log;
size_t g_at;
bool g_bad;
uint64_t at(const void* p) { return reinterpret_cast<uint64_t>(p); }
void hook(uint32_t id, uint64_t a, uint64_t b, uint64_t c = 0) {
    if (g_bad || g_at >= g_log.size()) { g_bad = true; return; }
    const Entry& e = g_log[g_at++];
    if (e.id == id && e.a[0] == a && e.a[1] == b && e.a[2] == c) return;
    g_bad = true;
    std::printf("  call %zu: %u %llx %llx %llx, engine %u %llx %llx %llx\n", g_at, id, (unsigned long long)a, (unsigned long long)b, (unsigned long long)c,
                e.id, (unsigned long long)e.a[0], (unsigned long long)e.a[1], (unsigned long long)e.a[2]);
}
struct Block final : agl::ShaderStorageBlock {
    void BeginCpuRead(u32 size) const override { hook(1, at(this), size); }
    void BindStage(nn::gfx::CommandBuffer*, nvn::ShaderStage, s32, u64, usize) const override { std::abort(); }
    void Barrier(agl::JobHolder&, const BarrierOption&) const override { std::abort(); }
    void FlushForRead(agl::JobHolder&, s32) const override { std::abort(); }
};
}  // namespace
namespace agl::detail {
void FlushMappedRange(MemoryPool* p, s64 offset, s64 size) { hook(2, at(p), uint64_t(offset), uint64_t(size)); }
void InvalidateMappedRange(MemoryPool* p, s64 offset, s64 size) { hook(3, at(p), uint64_t(offset), uint64_t(size)); }
}  // namespace agl::detail

int main(int, char** argv) {
    auto* mem = static_cast<uint8_t*>(mmap(reinterpret_cast<void*>(kD), kRSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0));
    if (at(mem) != kD) return 2;
    static Block block;
    FILE* f = std::fopen(argv[1], "rb");
    auto rd = [&](void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); };
    uint32_t n, bad = 0;
    rd(&n, 4);
    std::vector<uint8_t> after(kRSize);
    for (uint32_t i = 0; i < n; i++) {
        uint32_t nb, nl;
        rd(mem, kRSize), rd(&nb, 4);
        std::vector<uint32_t> blocks(nb);
        rd(blocks.data(), 4 * nb), rd(&nl, 4);
        g_log.resize(nl);
        for (Entry& e : g_log) rd(&e.id, 4), rd(e.a, 24);
        rd(after.data(), kRSize);
        for (uint32_t o : blocks) std::memcpy(mem + o, static_cast<void*>(&block), 8);
        g_at = 0, g_bad = false;
        reinterpret_cast<gsys::FoliageMeshObjects*>(mem)->ResetLists();
        for (uint32_t o : blocks) std::memcpy(mem + o, after.data() + o, 8);
        bool ok = !g_bad && g_at == nl;
        if (!ok && bad < 8) std::printf("case %u: calls %zu of %u\n", i, g_at, nl);
        for (uint32_t o = 0; o < kRSize && ok; o++) {
            if (mem[o] == after[o]) continue;
            if (bad < 8) std::printf("case %u: region +%#x: libs %02x engine %02x\n", i, o, mem[o], after[o]);
            ok = false;
        }
        bad += !ok;
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
