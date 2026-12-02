// Runs tera::StreamManager::LoadTile (libs/src/tera/tera_TileLoad.cpp) on emu.py's cases, in place at the emulator's
// address: the result, the calls in order with their arguments, and the region after, all exactly.
// Build and run: LIBS=1 hr/port/tests/run.sh terrain_tile_load [seed]
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "tera/tera_System.h"

namespace {
constexpr uint64_t kD = 0x10000000, kRSize = 0x14000;
struct Entry { uint32_t id; uint64_t a[4], r; };
std::vector<Entry> g_log;
size_t g_at;
bool g_bad;
uint64_t at(const void* p) { return reinterpret_cast<uint64_t>(p); }
uint64_t hook(uint32_t id, uint64_t a = 0, uint64_t b = 0, uint64_t c = 0, uint64_t d = 0) {
    if (g_bad || g_at >= g_log.size()) { g_bad = true; return 0; }
    const Entry& e = g_log[g_at++];
    if (e.id != id || e.a[0] != a || e.a[1] != b || (id != 4 && e.a[2] != c) || e.a[3] != d) {
        g_bad = true;
        std::printf("  call %zu: %u (%llx %llx %llx %llx), engine %u (%llx %llx %llx %llx)\n", g_at, id, (unsigned long long)a, (unsigned long long)b, (unsigned long long)c,
                    (unsigned long long)d, e.id, (unsigned long long)e.a[0], (unsigned long long)e.a[1], (unsigned long long)e.a[2], (unsigned long long)e.a[3]);
    }
    return e.r;
}
#define U(n) void unk_##n() override {}
struct Type : tera::ResourceType {
    void* Cast(const void*) override { return nullptr; }
    void Destroy() override { hook(10); }
    ResourceType* Clone(void*, u32) override { return nullptr; }
    void GetExtraSize(u32*, tera::Descriptor*) override {}
    void ReadRecord(tera::Resource*, const void*) override {}
    void MakeExtra(void* out, u32 size, const void* texels, u32 texelSize, const tera::Descriptor*) override { hook(9, at(out), size, at(texels), texelSize); }
    u8 GetExtraVersion() override { return static_cast<u8>(hook(8)); }
    bool DecodeTexels(void* out, const void* file, u32 a, u32 b, const tera::Descriptor*) override { return hook(7, at(out), at(file), a, b) & 1; }
    U(08) U(18) U(20) U(30) U(38) U(40) U(68) U(70) U(78) U(80) U(88) U(90) U(98)
};
}  // namespace
namespace nn::os {
void LockMutex(MutexType* p) { hook(1, at(p)); }
void UnlockMutex(MutexType* p) { hook(2, at(p)); }
}  // namespace nn::os
namespace tera {
void Descriptor::CopyFrom(const Descriptor& other) {
    hook(3, at(&other));
    const u8 keptSlot = slot;
    std::memcpy(this, &other, 0x40);
    slot = keptSlot;
}
Node* Scene::FindNodeBySerial(u32 value) { return reinterpret_cast<Node*>(hook(4, at(this), value)); }
u64 DecompressFrames(void*, void* out, u64 outSize, const void* in, u64 inSize) {
    std::memcpy(out, reinterpret_cast<const void*>(kD + 0x11000), 0x800);
    return hook(5, at(out), outSize, at(in), inSize);
}
bool DecodeTexels(u8* out, const u8* file, const Descriptor&) { return hook(6, at(out), at(file)) & 1; }
void UploadTexels(const StreamLoad&, const Descriptor&, const u8* texels) { hook(11, at(texels)); }
}  // namespace tera

int main(int, char** argv) {
    auto* mem = reinterpret_cast<uint8_t*>(kD);
    if (mmap(mem, kRSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != mem) return 2;
    static Type type;
    tera::System::s_pInstance = reinterpret_cast<tera::System*>(mem + 0x10000);
    FILE* f = std::fopen(argv[1], "rb");
    auto rd = [&](void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); };
    uint32_t n, bad = 0;
    rd(&n, 4);
    std::vector<uint8_t> after(kRSize);
    for (uint32_t i = 0; i < n; i++) {
        uint64_t want, saved;
        uint32_t count;
        rd(mem, kRSize), rd(&want, 8), rd(&count, 4);
        g_log.resize(count);
        for (Entry& e : g_log) rd(&e.id, 4), rd(e.a, 32), rd(&e.r, 8);
        rd(after.data(), kRSize);
        g_at = 0, g_bad = false;
        std::memcpy(&saved, mem + 0x10c00, 8), std::memcpy(mem + 0x10c00, static_cast<void*>(&type), 8);
        const bool got = reinterpret_cast<tera::StreamManager*>(mem)->LoadTile(*reinterpret_cast<tera::StreamLoad*>(mem + 0xb900), mem + 0xc000);
        std::memcpy(mem + 0x10c00, &saved, 8);
        bool ok = !g_bad && g_at == count && got == (want != 0);
        if (!ok && bad < 8) std::printf("case %u: result %d engine %d, calls %zu of %u\n", i, got, (int)want, g_at, count);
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
