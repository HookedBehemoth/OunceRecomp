// Runs tera::SceneGetOrCreateNode (libs/src/tera/tera_Node.cpp) on emu.py's cases, in place at the emulator's address,
// 8 calls in a row per case. The results and the region after are compared bitwise.
// Build and run: LIBS=1 hr/port/tests/run.sh terrain_node_tree [seed]
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "tera/tera_Node.h"

namespace {
constexpr uint64_t kD = 0x10000000, kRSize = 0x8000, kNodes = kD + 0x3000, kHeap = kD + 0x2e00, kMgr = kD + 0x2e40, kTls = kD + 0x2e80;
uint32_t g_mode, g_nodes;
bool g_bad;
void* node(u64 size, u64 align) {
    if (size != 0x58 || align != 8) g_bad = true;
    return reinterpret_cast<void*>(kNodes + 0x60 * g_nodes++);
}
}  // namespace
namespace tera {
HeapManager* HeapManager::GetInstance() { return g_mode == 0 ? nullptr : reinterpret_cast<HeapManager*>(kMgr); }
u32 HeapManager::GetTlsSlot() { return 3; }
u64 Thread::GetTlsValue(u32 slot) { if (slot != 3) g_bad = true; return g_mode == 2 ? kTls : 0; }
void* Heap::Alloc(u64 size, u64 align) { if (this != reinterpret_cast<Heap*>(kHeap) || g_mode == 0) g_bad = true; return node(size, align); }
void* Heap::AlignedAlloc(u64 align, u64 size) { if (g_mode != 0) g_bad = true; return node(size, align); }
}  // namespace tera

int main(int, char** argv) {
    auto* mem = reinterpret_cast<uint8_t*>(kD);
    if (mmap(mem, kRSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != mem) return 2;
    FILE* f = std::fopen(argv[1], "rb");
    auto rd = [&](void* p, size_t n) { if (std::fread(p, n, 1, f) != 1) std::exit(2); };
    uint32_t n, bad = 0;
    rd(&n, 4);
    std::vector<uint8_t> after(kRSize);
    for (uint32_t i = 0; i < n; i++) {
        float calls[8][3];
        uint64_t res[8];
        rd(&g_mode, 4), rd(calls, sizeof calls), rd(mem, kRSize), rd(res, sizeof res), rd(after.data(), kRSize);
        g_nodes = 0, g_bad = false;
        bool ok = true;
        for (int j = 0; j < 8; j++) {
            auto* heap = g_mode == 1 ? reinterpret_cast<tera::Heap*>(kHeap) : nullptr;
            const auto* got = tera::SceneGetOrCreateNode(reinterpret_cast<tera::Scene*>(kD), heap, {calls[j][0], calls[j][1]}, calls[j][2]);
            if (reinterpret_cast<uint64_t>(got) != res[j]) {
                if (ok && bad < 10) std::printf("case %u call %d: node %p engine %llx\n", i, j, static_cast<const void*>(got), (unsigned long long)res[j]);
                ok = false;
            }
        }
        std::memcpy(mem + 0x2f80, after.data() + 0x2f80, 8);  // (the position's place in the region)
        for (uint32_t o = 0; o < kRSize && ok; o++) {
            if (mem[o] == after[o]) continue;
            if (bad < 10) std::printf("case %u: region +%#x: libs %02x engine %02x\n", i, o, mem[o], after[o]);
            ok = false;
        }
        bad += !ok || g_bad;
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
