// The libs/ variant of host.cpp: compares tera::DescriptorGetOrAdd and tera::NodeResourcesSet
// (libs/src/tera/tera_Node.cpp) with the engine's f_80a36390 and f_80a364e0 from emu.py: the data region is mapped at
// the emulator's address and used in place (tera::DescriptorList, tera::Descriptor and tera::NodeResourceSlots
// have the engine's layouts); the result, the engine calls (ResourceSource::GetResource's indices, Heap::Alloc's size
// and alignment) and the region after the call are compared bitwise.
// Build and run: LIBS=1 hr/port/tests/run.sh terrain_resource_slots [seed]
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "tera/tera_Node.h"

namespace {
constexpr uintptr_t kData = 0x10000000;
constexpr size_t kRegion = 0x4000;

struct Log {
    uint32_t id;
    uint64_t a, b;
    bool operator==(const Log& o) const { return id == o.id && a == o.a && b == o.b; }
};
std::vector<Log> g_log;
const std::vector<Log>* g_engine;
tera::HeapManager g_manager;
}  // namespace

namespace tera {
// the engine's stub answered from the case's script: the same answer for the same index
struct TestSource : ResourceSource {
    const void* GetResource(s32 index) override;
};
const void* TestSource::GetResource(s32 index) {
    uint64_t v = 0;
    for (const Log& e : *g_engine)
        if (e.id == 1 && e.a == static_cast<uint32_t>(index)) v = e.b;
    g_log.push_back({1, static_cast<uint32_t>(index), v});
    return reinterpret_cast<const void*>(v);
}
void* Heap::Alloc(u64 size, u64 align) {
    g_log.push_back({2, size, align});
    return reinterpret_cast<void*>(kData + 0x3000);
}
HeapManager* HeapManager::GetInstance() { return &g_manager; }
}  // namespace tera

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    void* data = reinterpret_cast<void*>(kData);
    if (mmap(data, kRegion, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != data) {
        std::perror("mmap");
        return 2;
    }
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    auto rd = [&](void* p, size_t n) { if (std::fread(p, n, 1, f) != 1) std::exit(2); };
    uint32_t n, bad = 0, counts[2] = {};
    rd(&n, 4);
    std::vector<uint8_t> after(kRegion);
    for (uint32_t c = 0; c < n; c++) {
        uint32_t kind;
        rd(&kind, 4);
        rd(data, kRegion);
        uint8_t qkind = 0;
        uint32_t records = 0;
        if (kind == 0) rd(&qkind, 1);
        else rd(&records, 4);
        uint64_t x0;
        uint32_t nlog;
        rd(&x0, 8);
        rd(&nlog, 4);
        std::vector<Log> elog(nlog);
        for (Log& e : elog) rd(&e.id, 4), rd(&e.a, 8), rd(&e.b, 8);
        rd(after.data(), kRegion);
        counts[kind & 1]++;
        bool same = true;
        if (kind == 0) {
            tera::Descriptor* r = tera::DescriptorGetOrAdd(reinterpret_cast<tera::DescriptorList*>(kData), qkind);
            same = reinterpret_cast<uint64_t>(r) == x0;
        } else {
            g_log.clear();
            g_engine = &elog;
            tera::TestSource source;
            // (the allocator argument: any heap; the engine's stub logs the size and alignment only)
            tera::NodeResourcesSet(reinterpret_cast<tera::NodeResourceSlots*>(kData), reinterpret_cast<tera::Heap*>(&g_manager),
                                   records, reinterpret_cast<const tera::DescriptorList*>(kData + 0x40), &source);
            same = g_log == elog;
        }
        if (std::memcmp(data, after.data(), kRegion) != 0) same = false;
        if (!same && bad++ < 10) {
            size_t at = 0;
            while (at < kRegion && static_cast<uint8_t*>(data)[at] == after[at]) at++;
            std::printf("case %u (kind %u) differs (first region byte %#zx)\n", c, kind, at);
        }
    }
    std::printf("%u cases (%u get or add, %u resources), %u differ\n", n, counts[0], counts[1], bad);
    return bad != 0;
}
