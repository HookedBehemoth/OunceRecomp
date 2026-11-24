// RGBA8 PNG files (png.h).
#include "png.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <zlib.h>

namespace zoo {

namespace {
void be32(std::vector<uint8_t>& o, uint32_t v) {
    for (int i = 3; i >= 0; i--) o.push_back((uint8_t)(v >> (8 * i)));
}
uint32_t get_be32(const uint8_t* p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
void chunk(std::vector<uint8_t>& o, const char* type, const std::vector<uint8_t>& data) {
    be32(o, (uint32_t)data.size());
    const size_t at = o.size();
    o.insert(o.end(), type, type + 4);
    o.insert(o.end(), data.begin(), data.end());
    be32(o, (uint32_t)crc32(0, o.data() + at, (uInt)(o.size() - at)));
}
uint8_t paeth(int a, int b, int c) {
    const int p = a + b - c, pa = std::abs(p - a), pb = std::abs(p - b), pc = std::abs(p - c);
    return (uint8_t)(pa <= pb && pa <= pc ? a : pb <= pc ? b : c);
}
}  // namespace

bool png_write(const std::string& path, uint32_t w, uint32_t h, const std::vector<uint8_t>& rgba) {
    std::vector<uint8_t> raw;
    raw.reserve((size_t)(w * 4 + 1) * h);
    for (uint32_t y = 0; y < h; y++) {
        raw.push_back(0);
        raw.insert(raw.end(), rgba.begin() + (size_t)y * w * 4, rgba.begin() + (size_t)(y + 1) * w * 4);
    }
    uLongf zn = compressBound((uLong)raw.size());
    std::vector<uint8_t> z(zn);
    if (compress2(z.data(), &zn, raw.data(), (uLong)raw.size(), 6) != Z_OK) return false;
    z.resize(zn);
    std::vector<uint8_t> o = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
    std::vector<uint8_t> ihdr;
    be32(ihdr, w), be32(ihdr, h);
    ihdr.insert(ihdr.end(), {8, 6, 0, 0, 0});   // (8-bit RGBA, deflate, adaptive filters, no interlace)
    chunk(o, "IHDR", ihdr), chunk(o, "IDAT", z), chunk(o, "IEND", {});
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    const bool ok = std::fwrite(o.data(), 1, o.size(), f) == o.size();
    return std::fclose(f) == 0 && ok;
}

bool png_read(const std::string& path, uint32_t& w, uint32_t& h, std::vector<uint8_t>& rgba) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    std::vector<uint8_t> b;
    uint8_t t[65536];
    for (size_t n; (n = std::fread(t, 1, sizeof t, f)) > 0;) b.insert(b.end(), t, t + n);
    std::fclose(f);
    if (b.size() < 8 + 25 || std::memcmp(b.data() + 1, "PNG", 3)) return false;
    std::vector<uint8_t> z;
    for (size_t p = 8; p + 12 <= b.size();) {
        const uint32_t n = get_be32(b.data() + p);
        if (p + 12 + n > b.size()) return false;
        const uint8_t* d = b.data() + p + 8;
        if (!std::memcmp(b.data() + p + 4, "IHDR", 4)) {
            w = get_be32(d), h = get_be32(d + 4);
            if (d[8] != 8 || d[9] != 6 || d[12] != 0) return false;
        } else if (!std::memcmp(b.data() + p + 4, "IDAT", 4)) {
            z.insert(z.end(), d, d + n);
        }
        p += 12 + n;
    }
    const size_t stride = (size_t)w * 4;
    std::vector<uint8_t> raw((stride + 1) * h);
    uLongf rn = (uLongf)raw.size();
    if (uncompress(raw.data(), &rn, z.data(), (uLong)z.size()) != Z_OK || rn != raw.size()) return false;
    rgba.assign(stride * h, 0);
    for (uint32_t y = 0; y < h; y++) {
        const uint8_t ft = raw[y * (stride + 1)];
        const uint8_t* s = raw.data() + y * (stride + 1) + 1;
        uint8_t* o = rgba.data() + y * stride;
        const uint8_t* up = y ? o - stride : nullptr;
        for (size_t x = 0; x < stride; x++) {
            const int a = x >= 4 ? o[x - 4] : 0, u = up ? up[x] : 0, c = x >= 4 && up ? up[x - 4] : 0;
            uint8_t v = s[x];
            switch (ft) {
            case 0: break;
            case 1: v += a; break;
            case 2: v += u; break;
            case 3: v += (uint8_t)((a + u) / 2); break;
            case 4: v += paeth(a, u, c); break;
            default: return false;
            }
            o[x] = v;
        }
    }
    return true;
}

}  // namespace zoo
