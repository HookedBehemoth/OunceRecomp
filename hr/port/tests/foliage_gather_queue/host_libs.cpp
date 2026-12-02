// Runs gsys::FoliageGatherQueryQueue / FoliageGatherQuery / FoliageSystem::PostGatherQuery (gsys_FoliageGatherQuery.cpp)
// on emu.py's cases, in place at the emulator's address; the results and the region after are compared bitwise.
// Build and run: LIBS=1 hr/port/tests/run.sh foliage_gather_queue [seed]
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "gsys/gsys_Foliage.h"

namespace agl::detail {
void FlushMappedRange(MemoryPool*, s64, s64) { std::abort(); }   // (the blocks have no memory pool)
}  // namespace agl::detail

int main(int, char** argv) {
    constexpr uint64_t kD = 0x10000000, kRSize = 0x6000;
    auto* mem = reinterpret_cast<uint8_t*>(kD);
    if (mmap(mem, kRSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != mem) return 2;
    FILE* f = std::fopen(argv[1], "rb");
    auto rd = [&](void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); };
    uint32_t n, bad = 0;
    rd(&n, 4);
    std::vector<uint8_t> after(kRSize);
    for (uint32_t i = 0; i < n; i++) {
        uint32_t kind, nosys;
        uint64_t arg, res, got = 0;
        rd(&kind, 4), rd(&arg, 8), rd(&nosys, 4), rd(mem, kRSize), rd(&res, 8), rd(after.data(), kRSize);
        auto* sys = reinterpret_cast<gsys::FoliageSystem*>(mem);
        auto* queue = reinterpret_cast<gsys::FoliageGatherQueryQueue*>(mem + 0x400);
        auto* q = reinterpret_cast<gsys::FoliageGatherQuery*>(arg);
        gsys::FoliageSystem::s_pInstance = nosys ? nullptr : sys;
        switch (kind) {
        case 0: got = reinterpret_cast<uint64_t>(queue->Pop()); break;
        case 1: got = queue->PushBack(q); break;
        case 2: got = static_cast<uint64_t>(sys->PostGatherQuery(q)); break;
        case 3: got = static_cast<uint64_t>(q->Submit()); break;
        case 4: q->ReadBack(); break;
        case 5: q->Reset(); break;
        default: reinterpret_cast<gsys::FoliageCounterList*>(mem + 0x1400)->ReadBack(); break;
        }
        bool ok = got == res;
        if (!ok && bad < 10) std::printf("case %u kind %u: result %llx engine %llx\n", i, kind, (unsigned long long)got, (unsigned long long)res);
        for (uint32_t o = 0; o < kRSize && ok; o++) {
            if (mem[o] == after[o]) continue;
            if (bad < 10) std::printf("case %u kind %u: region +%#x: libs %02x engine %02x\n", i, kind, o, mem[o], after[o]);
            ok = false;
        }
        bad += !ok;
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
