// Runs tera::HeightBounds::ReleaseRangeJob (libs/src/tera/tera_HeightJob.cpp) on emu.py's cases: the calls of the owner
// and its pool, in order, and the job's bytes after.
// Build and run: LIBS=1 hr/port/tests/run.sh terrain_range_job [seed]
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "tera/tera_Height.h"

namespace {
std::vector<uint32_t> g_log;
struct Pool final : tera::RangeJobOwnerPool {
    void Free(tera::RangeJobOwner*) override { g_log.push_back(3); }
};
struct Owner final : tera::RangeJobOwner {
    ~Owner() override { g_log.push_back(1); }
    // (the engine's deleting destructor: one call)
    static void operator delete(void*) { g_log.back() = 2; }
};
}  // namespace
namespace tera {
RangeJobOwner::~RangeJobOwner() = default;
#define V(n) void RangeJobOwnerPool::Virtual##n() { std::abort(); }
V(0) V(1) V(2) V(3) V(4) V(5) V(6)
}  // namespace tera

int main(int, char** argv) {
    FILE* f = std::fopen(argv[1], "rb");
    auto rd = [&](void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); };
    uint32_t n, bad = 0;
    rd(&n, 4);
    for (uint32_t i = 0; i < n; i++) {
        uint8_t before[0x80], after[0x80];
        uint32_t count;
        rd(before, 0x80), rd(after, 0x80), rd(&count, 4);
        std::vector<uint32_t> want(count);
        rd(want.data(), 4 * count);
        uint64_t owner, pool;
        std::memcpy(&owner, before + 0x18, 8), std::memcpy(&pool, before + 0x38, 8);
        Pool hostPool;
        alignas(Owner) uint8_t storage[sizeof(Owner)];
        Owner* hostOwner = new (storage) Owner;
        hostOwner->pool = pool ? &hostPool : nullptr;
        tera::RangeJobArgs job;
        std::memcpy(&job, before, sizeof job);
        job.owner = owner ? hostOwner : nullptr;
        g_log.clear();
        tera::HeightBounds::ReleaseRangeJob(job);
        if ((g_log != want || std::memcmp(&job, after, sizeof job) != 0) && bad++ < 5) std::printf("case %u: %zu calls, engine %u\n", i, g_log.size(), count);
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
