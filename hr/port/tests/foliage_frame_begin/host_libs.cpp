// Tests gsys::FoliageCullContext::BeginFrame (libs/src/gsys/gsys_FoliageCullFrame.cpp) against cull_frame_begin
// 0x805879e0: the calls in order and every byte of the region after, exactly, in place at the emulator's address.
// Stubs: everything it calls (the scene's and lists' frame start, the views' blocks, the query's pop and read).
// Build and run: LIBS=1 hr/port/tests/run.sh foliage_frame_begin [seed]
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "gsys/gsys_Foliage.h"
#include "gsys/gsys_FrameTimer.h"
#include "gsys/gsys_ModelViews.h"

namespace {
constexpr uint64_t kD = 0x10000000, kRSize = 0xa000;
struct Entry { uint32_t id; uint64_t a[3]; };
std::vector<Entry> g_log;
size_t g_at;
bool g_bad;
gsys::FoliageGatherQuery* g_pQuery;
uint64_t at(const void* p) { return reinterpret_cast<uint64_t>(p); }
void hook(uint32_t id, uint64_t a, uint64_t b = 0, uint64_t c = 0) {
    if (g_at >= g_log.size()) { g_bad = true; return; }
    const Entry& e = g_log[g_at++];
    if (e.id != id || e.a[0] != a || e.a[1] != b || e.a[2] != c) g_bad = true;
}
template <typename T> T* P(uint64_t o) { return reinterpret_cast<T*>(kD + o); }
}  // namespace
namespace gsys {
void FoliageScene::BeginFrame(const FoliageSystem&, sead::Random&) { hook(1, at(this)); }
void FoliageMeshObjects::ResetLists() { hook(2, at(this)); }
void FoliageCullContext::UpdateCtxBlocks(FoliageCullView& view, FoliageCtxArg& arg) { hook(3, at(this), at(&view), at(&arg)); }
FoliageGatherQuery* FoliageGatherQueryQueue::Pop() { hook(4, at(this)); return g_pQuery; }
void FoliageGatherQuery::ReadBack() { hook(5, at(this)); }
}  // namespace gsys

int main(int, char** argv) {
    auto* mem = static_cast<uint8_t*>(mmap(reinterpret_cast<void*>(kD), kRSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0));
    if (at(mem) != kD) return 2;
    FILE* f = std::fopen(argv[1], "rb");
    auto rd = [&](void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); };
    uint32_t n, bad = 0;
    rd(&n, 4);
    std::vector<uint8_t> after(kRSize);
    for (uint32_t i = 0; i < n; i++) {
        int32_t count;
        uint32_t hasQuery, nl;
        rd(&count, 4), rd(&hasQuery, 4), rd(mem, kRSize), rd(&nl, 4);
        g_log.resize(nl);
        for (Entry& e : g_log) rd(&e.id, 4), rd(e.a, 24);
        rd(after.data(), kRSize);
        g_at = 0, g_bad = false, g_pQuery = hasQuery != 0 ? P<gsys::FoliageGatherQuery>(0x9900) : nullptr;
        P<gsys::FoliageCullContext>(0)->BeginFrame(*P<gsys::FoliageSystem>(0x3000), *P<gsys::FrameTimer>(0x3800), *P<sead::Random>(0x3c00),
                                                   P<gsys::ModelView>(0x6000), count);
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
