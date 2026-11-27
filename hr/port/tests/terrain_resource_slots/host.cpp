// Compares hr/port/terrain/resource_slots.cpp's tera_descriptor_get_or_add and tera_node_resources_set with the
// engine's f_80a36390 and f_80a364e0 under unicorn (emu.py): the data region is mapped at the emulator's address,
// the port runs on the case's region, and the result, the hook log (the callback's record indices, the allocation's
// size and alignment) and the region after the call are compared bitwise. Build (repository root):
//   g++ -std=c++20 -O2 -Ihr hr/port/tests/terrain_resource_slots/host.cpp hr/port/terrain/resource_slots.cpp -o <scratch>/rs
// Run: <scratch>/rs <cases.bin>
#include <sys/mman.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "port/terrain/resource_slots.h"

using namespace hr::port::terrain;

namespace {
constexpr uintptr_t kData = 0x10000000;
constexpr size_t kRegion = 0x4000;

struct Log {
    uint32_t id;
    uint64_t a, b;
    bool operator==(const Log& o) const { return id == o.id && a == o.a && b == o.b; }
};

struct Hooks final : TeraNodeResourceHooks {
    std::vector<Log> log;
    const std::vector<Log>* engine = nullptr;
    const void* resource(int32_t i) override {
        // the engine's stub answered from the case's script: the same answer for the same index
        uint64_t v = 0;
        for (const Log& e : *engine)
            if (e.id == 1 && e.a == (uint32_t)i) v = e.b;
        log.push_back({1, (uint32_t)i, v});
        return (const void*)(uintptr_t)v;
    }
    const void** alloc(uint32_t bytes) override {
        log.push_back({2, bytes, 8});
        return (const void**)(kData + 0x3000);
    }
};
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    void* data = (void*)kData;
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
        for (Log& e : elog) {
            uint32_t id;
            rd(&id, 4), rd(&e.a, 8), rd(&e.b, 8);
            e.id = id;
        }
        rd(after.data(), kRegion);
        counts[kind & 1]++;
        bool same = true;
        if (kind == 0) {
            uint8_t* r = tera_descriptor_get_or_add((TeraDescriptorList*)kData, qkind);
            same = (uint64_t)(uintptr_t)r == x0;
        } else {
            Hooks h;
            h.engine = &elog;
            tera_node_resources_set((TeraNodeResourceSlots*)kData, records, (const TeraDescriptorList*)(kData + 0x40), h);
            same = h.log == elog;
        }
        if (std::memcmp(data, after.data(), kRegion)) same = false;
        if (!same && bad++ < 10) {
            size_t at = 0;
            while (at < kRegion && ((uint8_t*)data)[at] == after[at]) at++;
            std::printf("case %u (kind %u) differs (first region byte %#zx)\n", c, kind, at);
        }
    }
    std::printf("%u cases (%u get or add, %u resources), %u differ\n", n, counts[0], counts[1], bad);
    return bad != 0;
}
