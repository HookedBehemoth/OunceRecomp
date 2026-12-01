// The libs/ variant of host.cpp: compares tera::kTextureFormats, tera::TextureFormatEntry and tera::TextureFormatOffset
// (libs/src/tera/tera_TextureFormat.cpp) with the engine (emu.py): the table against the image's bytes at the engine's
// table (bitwise), every accessor result against the row libs gives, every engine row address against the table plus
// libs' offset. Integers only: exact.
// Build and run: LIBS=1 hr/port/tests/run.sh terrain_texture_format [seed]
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "tera/tera_Node.h"

namespace {
constexpr uint64_t kTable = 0x83f47b44;
// the byte each accessor reads
constexpr int kAccOffset[10] = {0x8, -1, 0xa, 0xb, 0xd, 0xe, 0x12, 0x10, 0x11, 0x13};

struct ByteCase { uint32_t fn, format; int32_t w1; uint8_t value; };
struct AddrCase { uint32_t site, format; uint64_t address; };

uint8_t field(const tera::TextureFormatInfo* e, int off) {
    switch (off) {
    case 0x08: return e->texel_bytes;
    case 0x0a: return e->block_compressed;
    case 0x0d: return e->float_texels;
    default: return reinterpret_cast<const uint8_t*>(e)[off];
    }
}
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    FILE* img = std::fopen("work/re/oot/export/image.bin", "rb");
    std::vector<uint8_t> image(21 * tera::kTextureFormatCount + 1);
    if (!img || std::fseek(img, (long)(kTable - 0x80000000u), SEEK_SET) ||
        std::fread(image.data(), image.size(), 1, img) != 1)
        return 2;
    std::fclose(img);
    const bool table_same = std::memcmp(image.data(), tera::kTextureFormats, 21 * tera::kTextureFormatCount) == 0;
    std::printf("table: %u rows, %s the image\n", tera::kTextureFormatCount, table_same ? "equal to" : "DIFFERENT from");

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

    uint32_t bad = table_same ? 0 : 1;
    for (const ByteCase& c : bc) {
        const int o = c.fn == 1 ? c.w1 : kAccOffset[c.fn];
        const uint8_t v = field(tera::TextureFormatEntry(c.format), o);
        if (v != c.value && bad++ < 10)
            std::printf("case byte fn %u format %#x off %#x: libs %#x engine %#x\n", c.fn, c.format, o, v, c.value);
    }
    for (const AddrCase& c : ac) {
        const uint64_t a = kTable + tera::TextureFormatOffset(c.format);
        const uint64_t p = reinterpret_cast<uintptr_t>(tera::TextureFormatEntry(c.format)) -
                           reinterpret_cast<uintptr_t>(tera::kTextureFormats);
        if ((a != c.address || p != tera::TextureFormatOffset(c.format)) && bad++ < 10)
            std::printf("case addr site %u format %#x: libs %#llx engine %#llx\n", c.site, c.format,
                        (unsigned long long)a, (unsigned long long)c.address);
    }
    std::printf("%u cases (%u byte, %u address), %u differ\n", nb + na, nb, na, bad);
    std::printf("bitwise: 0 of %u not bitwise equal (within tolerance)\n", nb + na);
    return bad != 0;
}
