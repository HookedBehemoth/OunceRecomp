// Compares hr/port/terrain/texture_format.cpp with the engine (emu.py): the constant kTeraTextureFormats against the
// image's bytes at g_83f47b44 (1995 bytes, bitwise), every accessor result (format 0x00..0x5e) against the row the
// port gives, and every engine row address against g_83f47b44 + tera_texture_format_offset(format). Then plants
// mutations of the port (row index, width, field offsets, table bytes) and counts the ones the cases catch.
// Build: hr/port/tests/run.sh terrain_texture_format (tests.tsv). Run: host <cases.bin>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <vector>

#include "port/terrain/texture_format.h"

using namespace hr::port::terrain;

namespace {
constexpr uint64_t kTable = 0x83f47b44;
// the byte each accessor reads (f_8353e2b0: w1)
constexpr int kAccOffset[10] = {0x8, -1, 0xa, 0xb, 0xd, 0xe, 0x12, 0x10, 0x11, 0x13};

struct ByteCase { uint32_t fn, format; int32_t w1; uint8_t value; };
struct AddrCase { uint32_t site, format; uint64_t address; };

uint8_t field(const TeraTextureFormatInfo* e, int off) {
    switch (off) {          // the named fields through their names, the rest by offset
    case 0x08: return e->texel_bytes;
    case 0x0a: return e->block_compressed;
    case 0x0d: return e->float_texels;
    default: return reinterpret_cast<const uint8_t*>(e)[off];
    }
}

using OffsetFn = std::function<uint64_t(uint32_t)>;
using ByteFn = std::function<uint8_t(uint32_t, int)>;

uint32_t check(const std::vector<ByteCase>& bc, const std::vector<AddrCase>& ac, const OffsetFn& off,
               const ByteFn& byte, bool print) {
    uint32_t bad = 0;
    for (const ByteCase& c : bc) {
        const int o = c.fn == 1 ? c.w1 : kAccOffset[c.fn];
        const uint8_t v = byte(c.format, o);
        if (v != c.value && bad++ < 10 && print)
            std::printf("case byte fn %u format %#x off %#x: port %#x engine %#x\n", c.fn, c.format, o, v, c.value);
    }
    for (const AddrCase& c : ac) {
        const uint64_t a = kTable + off(c.format);
        if (a != c.address && bad++ < 10 && print)
            std::printf("case addr site %u format %#x: port %#llx engine %#llx\n", c.site, c.format,
                        (unsigned long long)a, (unsigned long long)c.address);
    }
    return bad;
}
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    FILE* img = std::fopen("work/re/oot/export/image.bin", "rb");
    std::vector<uint8_t> image(21 * kTeraTextureFormatCount + 1);
    if (!img || std::fseek(img, (long)(kTable - 0x80000000u), SEEK_SET) ||
        std::fread(image.data(), image.size(), 1, img) != 1)
        return 2;
    std::fclose(img);
    const bool table_same = std::memcmp(image.data(), kTeraTextureFormats, 21 * kTeraTextureFormatCount) == 0;
    std::printf("table: %u rows, %s the image\n", kTeraTextureFormatCount, table_same ? "equal to" : "DIFFERENT from");

    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    auto rd = [&](void* p, size_t n) { if (std::fread(p, n, 1, f) != 1) std::exit(2); };
    uint32_t nb, na;
    rd(&nb, 4);
    std::vector<ByteCase> bc(nb);
    for (ByteCase& c : bc) rd(&c.fn, 4), rd(&c.format, 4), rd(&c.w1, 4), rd(&c.value, 1);
    rd(&na, 4);
    std::vector<AddrCase> ac(na);
    for (AddrCase& c : ac) rd(&c.site, 4), rd(&c.format, 4), rd(&c.address, 8);

    const OffsetFn port_off = tera_texture_format_offset;
    const ByteFn port_byte = [](uint32_t fmt, int o) { return field(tera_texture_format_entry(fmt), o); };
    // the address the port forms: its row pointer minus the constant's base
    for (AddrCase& c : ac) {
        const uint64_t p = reinterpret_cast<uintptr_t>(tera_texture_format_entry(c.format)) -
                           reinterpret_cast<uintptr_t>(kTeraTextureFormats);
        if (p != tera_texture_format_offset(c.format)) std::printf("case entry/offset mismatch %#x\n", c.format);
    }
    const uint32_t bad = check(bc, ac, port_off, port_byte, true) + (table_same ? 0 : 1);
    std::printf("%u cases (%u byte, %u address), %u differ\n", nb + na, nb, na, bad);

    // mutations
    const auto raw = [](uint32_t fmt, int o) { return reinterpret_cast<const uint8_t*>(kTeraTextureFormats)[21 * fmt + o]; };
    std::vector<std::pair<OffsetFn, ByteFn>> m;
    m.push_back({[](uint32_t x) { return 20ull * x; }, port_byte});                                  // row stride 20
    m.push_back({[](uint32_t x) { return 22ull * x; }, port_byte});                                  // row stride 22
    m.push_back({[](uint32_t x) { return (uint64_t)(uint32_t)(21u * x); }, port_byte});              // 32-bit product
    m.push_back({[](uint32_t x) { return (uint64_t)(int64_t)(21ll * (int32_t)x); }, port_byte});     // sxtw
    m.push_back({[](uint32_t x) { return 21ull * (x & 0xffff); }, port_byte});                       // u16 format
    m.push_back({port_off, [&](uint32_t fmt, int o) { return raw(fmt, o == 8 ? 9 : o); }});         // texel_bytes +9
    m.push_back({port_off, [&](uint32_t fmt, int o) { return raw(fmt, o == 0xa ? 0xb : o); }});     // compressed +0xb
    m.push_back({port_off, [&](uint32_t fmt, int o) { return raw(fmt, o == 0xd ? 0xc : o); }});     // float +0xc
    m.push_back({port_off, [&](uint32_t fmt, int o) { return raw(fmt, o == 0xd ? 0xe : o); }});     // float +0xe
    m.push_back({port_off, [&](uint32_t fmt, int o) {                                               // 0x14's float bit
                     return (uint8_t)(raw(fmt, o) ^ (fmt == 0x14 && o == 0xd)); }});
    m.push_back({port_off, [&](uint32_t fmt, int o) {                                               // last row's +0x14
                     return (uint8_t)(raw(fmt, o) ^ (fmt == 0x5e && o == 0x14)); }});
    m.push_back({port_off, [&](uint32_t fmt, int o) { return raw(fmt == 0 ? 0 : fmt - 1, o); }});   // off by one row
    uint32_t caught = 0;
    for (const auto& [o, b] : m) caught += check(bc, ac, o, b, false) != 0;
    std::printf("mutations: %u / %zu\n", caught, m.size());
    return bad != 0;
}
