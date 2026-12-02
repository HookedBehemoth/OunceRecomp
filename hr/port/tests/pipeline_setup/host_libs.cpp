// gsys::RenderPipeline::SetupQueues (libs/src/gsys/gsys_RenderPipelineSetup.cpp) on the arenas of emu.py, in place: the
// calls in order and every byte of the arena. A storage block's write preparation is logged unless the block's virtual
// table is the first (the engine's default, which it does not call).
// Build and run: LIBS=1 hr/port/tests/run.sh pipeline_setup [seed]
#include <sys/mman.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "gsys/gsys_RenderPipeline.h"

namespace {
using Entry = std::array<uint64_t, 5>;
std::vector<Entry> got, want;
FILE* fin;
void rd(void* p, size_t n) { if (n && std::fread(p, n, 1, fin) != 1) { std::puts("short read"); std::exit(2); } }
template <class T> T get() { T v; rd(&v, sizeof v); return v; }
uint64_t A(const void* p) { return reinterpret_cast<uint64_t>(p); }
constexpr uint64_t kPipeline = 0x10000000, kManager = kPipeline + 0x13cb0;   // (emu.py's regions)
bool hasManager;
}  // namespace

void nn::os::LockMutex(MutexType* m) { got.push_back({3, A(m)}); }
void nn::os::UnlockMutex(MutexType* m) { got.push_back({4, A(m)}); }
bool nn::vfx::System::HasGroupEmitters(s32 group, u64 mask) const {
    const size_t i = got.size();
    const uint64_t r = i < want.size() ? want[i][4] : 0;
    got.push_back({1, A(this), static_cast<uint32_t>(group), mask, r});
    return r != 0;
}
namespace gsys {
VfxManager* GetPipelineVfxManager() { return hasManager ? reinterpret_cast<VfxManager*>(kManager) : nullptr; }
void EnvObjectNameRef::Resolve() { got.push_back({2, A(this)}); }
void PrepareStorageBlockWrite(const agl::ShaderStorageBlock& block, u32 size) {
    if (*reinterpret_cast<const uint64_t*>(&block) == 0x30000400) return;
    got.push_back({5, A(&block), size});
}
}  // namespace gsys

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
        hasManager = get<uint32_t>() != 0;
        rd(mem, size);
        want.resize(get<uint32_t>());
        for (auto& e : want) { e[0] = get<uint32_t>(); rd(&e[1], 32); }
        rd(after.data(), size);
        got.clear();
        reinterpret_cast<gsys::RenderPipeline*>(kPipeline)->SetupQueues();
        const bool calls = got != want, memory = std::memcmp(mem, after.data(), size) != 0;
        if (!calls && !memory) continue;
        if (bad++ < 5) {
            std::printf("case %u%s\n", c, calls ? " calls" : "");
            for (size_t i = 0; i < got.size() && i < want.size(); i++)
                if (got[i] != want[i]) {
                    for (auto* e : {&got[i], &want[i]}) std::printf("  %zu: %lu %lx %lx %lx %lx\n", i, (*e)[0], (*e)[1], (*e)[2], (*e)[3], (*e)[4]);
                    break;
                }
            const auto* p = static_cast<const uint32_t*>(mem);
            for (uint32_t i = 0, k = 0; i < size / 4 && k < 6; i++)
                if (p[i] != after[i]) k++, std::printf("  +%05x libs %08x engine %08x\n", 4 * i, p[i], after[i]);
        }
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
