// Tests gsys::FoliageScene::BeginFrame (libs/src/gsys/gsys_FoliageScene.cpp, with FoliageUnitRecord::WriteTasks,
// FoliageTaskList::NotifyCut, FoliageTask::NotifyCut and PointerRing) against cull_object_b_frame 0x80586fd0 with
// cull_veg_task_records_write, grass_cut_task_match, grass_cut_task_notify and f_82c21c30: the calls in order and every
// byte of the region after, in place at the emulator's address. Exact but for the cut's direction
// and length, whose squares the engine sums fused. Those may be off by u = 2^-24 times
//   the length: 7 x the value (the squares and sums 5 over two, two roots; two more products when it was rescaled);
//   the direction: 9 x the value (the length's 4.5 without the rescaling, two quotients, two products).
// Stubs: the lists' reads (their own tests), the owner's event, the mutex, the blocks' step before a read (virtual), the
// memory pools' flush.
// Not tested: waiting for another thread, more than 0x400 units (the engine then copies past its array).
// Build and run: LIBS=1 hr/port/tests/run.sh foliage_scene_frame [seed]
#include <sys/mman.h>

#include <algorithm>
#include <cmath>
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
// Whether the word is one of the cut's floats, and close
bool near(const uint8_t* got, const uint8_t* want, const uint8_t* mem, uint32_t o) {
    uint64_t pBlocks, pLayout, pMembers, data;
    uint32_t index, count;
    std::memcpy(&index, mem + 0x68, 4), std::memcpy(&count, mem + 0x70, 4), std::memcpy(&pBlocks, mem + 0x78, 8);
    const uint64_t block = pBlocks - kD + 0x90 * (index < count ? index : 0u);
    std::memcpy(&pLayout, mem + block + 0x10, 8), std::memcpy(&data, mem + block + 0x18, 8);
    std::memcpy(&pMembers, mem + (pLayout - kD), 8);
    for (const uint32_t member : {2u, 3u}) {
        uint32_t offset;
        std::memcpy(&offset, mem + (pMembers - kD) + 12 * member + 4, 4);
        const uint64_t start = data - kD + offset;
        if (o < start || o >= start + (member == 3 ? 4 : 12)) continue;
        float a, b;
        std::memcpy(&a, got, 4), std::memcpy(&b, want, 4);
        return std::fabs(a - b) <= (member == 3 ? 7 : 9) * std::fabs(b) * 0x1p-24f;
    }
    return false;
}
}  // namespace
namespace agl::detail {
void FlushMappedRange(MemoryPool* p, s64 offset, s64 size) { hook(2, at(p), uint64_t(offset), uint64_t(size)); }
void InvalidateMappedRange(MemoryPool*, s64, s64) { std::abort(); }
}  // namespace agl::detail
namespace gsys {
void FoliageGatherList::ReadBack(const FoliageSystem&, sead::Random&) { hook(3, at(this), 0); }
void FoliageCounterList::ReadBack() { hook(4, at(this), 0); }
void FoliageTask::NotifyOwner(void* pOwner) { hook(5, at(pOwner), 0); }
}  // namespace gsys
namespace nn::os {
void LockMutex(MutexType* p) { hook(6, at(p), 0); }
void UnlockMutex(MutexType* p) { hook(7, at(p), 0); }
}  // namespace nn::os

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
        reinterpret_cast<gsys::FoliageScene*>(mem)->BeginFrame(*reinterpret_cast<gsys::FoliageSystem*>(mem), *reinterpret_cast<sead::Random*>(mem));
        for (uint32_t o : blocks) std::memcpy(mem + o, after.data() + o, 8);
        bool ok = !g_bad && g_at == nl;
        if (!ok && bad < 8) std::printf("case %u: calls %zu of %u\n", i, g_at, nl);
        for (uint32_t o = 0; o < kRSize && ok; o++) {
            if (mem[o] == after[o]) continue;
            if (near(mem + (o & ~3u), after.data() + (o & ~3u), mem, o)) { o |= 3; continue; }
            if (bad < 8) std::printf("case %u: region +%#x: libs %02x engine %02x\n", i, o, mem[o], after[o]);
            ok = false;
        }
        bad += !ok;
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
