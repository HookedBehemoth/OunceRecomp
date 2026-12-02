// Runs tera::UploadTexels and TextureSlots::Release (libs/src/tera/tera_TileUpload.cpp) on emu.py's cases, in place at the
// emulator's address: every call with its bytes, and the region after.
// Build and run: LIBS=1 hr/port/tests/run.sh terrain_tile_upload [seed]
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "tera/tera_TileUpload.h"

namespace {
constexpr uint64_t kD = 0x10000000, kRSize = 0x2000;
using Bytes = std::vector<uint8_t>;
struct Entry { uint32_t id; Bytes data, out; };
std::vector<Entry> g_log;
size_t g_at;
bool g_bad;
void hook(uint32_t id, const Bytes& data, void* out = nullptr) {
    if (g_bad) return;
    if (g_at >= g_log.size()) { g_bad = true; return; }
    const Entry& e = g_log[g_at++];
    if (e.id != id || e.data != data) {
        g_bad = true;
        std::printf("  call %zu: %u, engine %u\n", g_at, id, e.id);
        for (size_t i = 0; i < data.size() && i < e.data.size(); i++) if (data[i] != e.data[i]) { std::printf("  +%#zx %02x engine %02x\n", i, data[i], e.data[i]); break; }
        return;
    }
    if (out != nullptr) std::memcpy(out, e.out.data(), e.out.size());
}
Bytes bytes(const void* p, size_t n) { return Bytes(static_cast<const uint8_t*>(p), static_cast<const uint8_t*>(p) + n); }
template <class T> Bytes value(T v) { return bytes(&v, sizeof v); }
Bytes operator+(Bytes a, const Bytes& b) { a.insert(a.end(), b.begin(), b.end()); return a; }
Bytes hole(Bytes v, size_t o, size_t n) { std::memset(v.data() + o, 0, n); return v; }
}  // namespace
namespace nn::os {
void LockMutex(MutexType* p) { hook(1, value(p)); }
void UnlockMutex(MutexType* p) { hook(2, value(p)); }
}  // namespace nn::os
namespace tera {
void GpuTextureLayout::FindMemorySize() { hook(3, bytes(reinterpret_cast<u8*>(this) - 0x40, 0xc0), &size); }
void GpuTexture::Make(const StreamGpuMemory& place, u32 a) { hook(4, bytes(this, 0xc0) + hole(bytes(&place, 0x20), 0xc, 4) + value(a), &slot); }
void GpuTexture::WriteTexels(const TexelBox& box, const u8* texels) { hook(5, bytes(this, 0xc0) + bytes(&box, 0x1c) + value(texels) + value(u32(0))); }
}  // namespace tera

int main(int, char** argv) {
    auto* mem = static_cast<uint8_t*>(mmap(reinterpret_cast<void*>(kD), kRSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0));
    if (mem != reinterpret_cast<uint8_t*>(kD)) return 2;
    tera::TextureSlots::s_pInstance = reinterpret_cast<tera::TextureSlots*>(mem + 0x800);
    FILE* f = std::fopen(argv[1], "rb");
    auto rd = [&](void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); };
    uint32_t n, bad = 0, nl;
    rd(&n, 4);
    Bytes after(kRSize);
    for (uint32_t i = 0; i < n; i++) {
        rd(mem, kRSize), rd(&nl, 4);
        g_log.resize(nl);
        for (Entry& e : g_log) {
            uint32_t dn;
            rd(&e.id, 4);
            for (Bytes* b : {&e.data, &e.out}) rd(&dn, 4), b->resize(dn), rd(b->data(), dn);
        }
        g_at = 0, g_bad = false;
        tera::UploadTexels(*reinterpret_cast<tera::StreamLoad*>(mem + 0x200), *reinterpret_cast<tera::Descriptor*>(mem), reinterpret_cast<const u8*>(0x123456789a));
        rd(after.data(), kRSize);
        bool ok = !g_bad && g_at == nl;
        if (!ok && bad < 8) std::printf("case %u format %u: calls %zu of %u\n", i, mem[5], g_at, nl);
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
