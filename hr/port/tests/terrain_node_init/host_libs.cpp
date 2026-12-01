// The libs/ variant of host.cpp: compares tera::NodeInit and tera::NodeAttach (libs/src/tera/tera_Node.cpp) with the
// engine's f_80a36ff0 and f_83a6a4e0 from emu.py: the region is rebuilt at the emulator's address per case (tera::Node
// and tera::NodeInitArgs have the engine's layouts); NameBuffer::Format (the engine's f_80062b70) checks the format
// string and the three words against the engine's call and writes the bytes the stub wrote; the result and the region
// after are compared bitwise.
// Build and run: LIBS=1 hr/port/tests/run.sh terrain_node_init [seed]
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "tera/tera_Node.h"

namespace {
struct Fmt { char format[16]; uint32_t w2, w3, w4; std::vector<uint8_t> data; uint64_t ptr; int32_t size; };
const std::vector<Fmt>* g_fmt;
size_t g_at;
bool g_bad;
constexpr uint64_t kD = 0x10000000, kRSize = 0x4000;
}  // namespace

namespace tera {
void NameBuffer::Format(const char* format, u32 lz, u32 depth, u32 path) {
    if (g_at >= g_fmt->size()) { g_bad = true; return; }
    const Fmt& f = (*g_fmt)[g_at++];
    if (std::strcmp(format, f.format) != 0 || f.w2 != lz || f.w3 != depth || f.w4 != path) g_bad = true;
    std::memcpy(data, f.data.data(), f.data.size());
    if (f.ptr) data = reinterpret_cast<char*>(f.ptr);   // the stub's {pointer, size} rewrites
    if (f.size) size = f.size;
}
}  // namespace tera

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    setvbuf(stdout, nullptr, _IOLBF, 0);
    if (mmap(reinterpret_cast<void*>(kD), kRSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE,
             -1, 0) != reinterpret_cast<void*>(kD)) {
        std::perror("mmap");
        return 2;
    }
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    auto rd = [&](void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); };
    uint32_t n, kinds[2] = {}, bad = 0;
    rd(&n, 4);
    std::vector<uint8_t> before(kRSize), after(kRSize);
    std::vector<Fmt> fmt;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t kind, w0, len, nf;
        uint64_t x0, x1, x2;
        rd(&kind, 4), rd(&x0, 8), rd(&x1, 8), rd(&x2, 8), rd(&w0, 4), rd(&len, 4);
        if (len != kRSize) return 2;
        rd(before.data(), len), rd(after.data(), len);
        rd(&nf, 4);
        fmt.assign(nf, {});
        for (Fmt& e : fmt) {
            uint32_t m;
            rd(e.format, 16), rd(&e.w2, 4), rd(&e.w3, 4), rd(&e.w4, 4), rd(&m, 4);
            e.format[15] = 0;
            e.data.resize(m);
            rd(e.data.data(), m);
            rd(&e.ptr, 8), rd(&e.size, 4);
        }
        kinds[kind & 1]++;

        std::memcpy(reinterpret_cast<void*>(kD), before.data(), kRSize);
        g_fmt = &fmt;
        g_at = 0;
        g_bad = false;
        uint32_t r;
        if (kind == 0)
            r = tera::NodeInit(reinterpret_cast<tera::Node*>(x0), reinterpret_cast<const tera::NodeInitArgs*>(x1));
        else
            r = tera::NodeAttach(reinterpret_cast<tera::Node*>(x0), static_cast<int32_t>(x1), reinterpret_cast<tera::Node*>(x2));
        bool ok = !g_bad && g_at == fmt.size() && r == w0;
        if (!ok && bad < 10) std::printf("case %u kind %u: result %u / %u, format log %d\n", i, kind, r, w0, g_bad);
        const uint8_t* now = reinterpret_cast<const uint8_t*>(kD);
        if (std::memcmp(now, after.data(), kRSize) != 0) {
            if (bad < 10 && ok) {
                uint32_t b = 0;
                while (now[b] == after[b]) b++;
                std::printf("case %u kind %u: region +%#x: libs %02x engine %02x\n", i, kind, b, now[b], after[b]);
            }
            ok = false;
        }
        bad += !ok;
    }
    std::printf("%u cases (%u init, %u attach), %u differ\n", n, kinds[0], kinds[1], bad);
    return bad != 0;
}
