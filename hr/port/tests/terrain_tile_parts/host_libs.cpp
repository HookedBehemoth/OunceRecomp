// Runs tera::Descriptor::CopyFrom (tera_DescriptorCopy.cpp), tera::Scene::FindNodeBySerial (tera_NodeTree.cpp) and
// tera::DecodeTexels (tera_TexelDecode.cpp) on emu.py's cases, in place at the emulator's address; all exactly.
// Build and run: LIBS=1 hr/port/tests/run.sh terrain_tile_parts [seed]
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "tera/tera_System.h"

namespace {
constexpr uint64_t kD = 0x10000000, kRSize = 0x40000;
#define U(n) void unk_##n() override {}
struct Type : tera::ResourceType {
    void* Cast(const void*) override { return nullptr; }
    void Destroy() override {}
    ResourceType* Clone(void* buffer, u32 size) override {
        const uint64_t log[2] = {reinterpret_cast<uint64_t>(this), reinterpret_cast<uint64_t>(buffer)};
        std::memcpy(reinterpret_cast<void*>(kD + 0x3f00), log, 16), std::memcpy(reinterpret_cast<void*>(kD + 0x3f10), &size, 4);
        return reinterpret_cast<ResourceType*>(static_cast<u8*>(buffer) + 8);
    }
    void GetExtraSize(u32*, tera::Descriptor*) override {}
    void ReadRecord(tera::Resource*, const void*) override {}
    void MakeExtra(void*, u32, const void*, u32, const tera::Descriptor*) override {}
    u8 GetExtraVersion() override { return 0; }
    bool DecodeTexels(void*, const void*, u32, u32, const tera::Descriptor*) override { return false; }
    U(08) U(18) U(20) U(30) U(38) U(40) U(68) U(70) U(78) U(80) U(88) U(90) U(98)
};
}  // namespace

int main(int, char** argv) {
    auto* mem = reinterpret_cast<uint8_t*>(kD);
    if (mmap(mem, kRSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != mem) return 2;
    static Type type;
    FILE* f = std::fopen(argv[1], "rb");
    auto rd = [&](void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); };
    uint32_t n, bad = 0, counts[3] = {};
    rd(&n, 4);
    std::vector<uint8_t> after(kRSize);
    for (uint32_t i = 0; i < n; i++) {
        uint32_t kind, arg, size;
        uint64_t want, got = 0, saved = 0;
        rd(&kind, 4), rd(&arg, 4), rd(&size, 4), rd(mem, size), rd(&want, 8), rd(after.data(), size);
        counts[kind]++;
        if (kind == 0) {
            std::memcpy(&saved, mem + 0x1800, 8), std::memcpy(mem + 0x1800, static_cast<void*>(&type), 8);
            reinterpret_cast<tera::Descriptor*>(mem)->CopyFrom(*reinterpret_cast<tera::Descriptor*>(mem + 0x400));
            std::memcpy(mem + 0x1800, &saved, 8);
        }
        if (kind == 1) got = reinterpret_cast<uint64_t>(reinterpret_cast<tera::Scene*>(mem)->FindNodeBySerial(arg));
        if (kind == 2) got = tera::DecodeTexels(mem + 0x1000, mem + 0x20000, *reinterpret_cast<tera::Descriptor*>(mem));
        bool ok = got == want;
        if (!ok && bad < 8) std::printf("case %u kind %u: result %llx engine %llx\n", i, kind, (unsigned long long)got, (unsigned long long)want);
        for (uint32_t o = 0; o < size && ok; o++) {
            if (mem[o] == after[o]) continue;
            if (bad < 8) std::printf("case %u kind %u: region +%#x: libs %02x engine %02x\n", i, kind, o, mem[o], after[o]);
            ok = false;
        }
        bad += !ok;
    }
    std::printf("%u cases (copy %u, search %u, decode %u), %u differ\n", n, counts[0], counts[1], counts[2], bad);
    return bad != 0;
}
