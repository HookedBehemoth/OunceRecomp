/* NVN texture storage: size, alignment and level offsets of the Tegra X1 block-linear layout. */
#include "rx_nvn.h"
#include "nn/util/util_BitUtil.h"

#include <cstdlib>
#include <cstring>

namespace {

struct FmtInfo {
    uint8_t bpb, bw, bh;
};

FmtInfo FmtOf(int f) {
    static const uint8_t astc[14][2] = {{4, 4}, {5, 4}, {5, 5}, {6, 5}, {6, 6}, {8, 5}, {8, 6},
                                        {8, 8}, {10, 5}, {10, 6}, {10, 8}, {10, 10}, {12, 10}, {12, 12}};
    if (f >= 0x79 && f <= 0x94) {
        const int k = (f - 0x79) % 14;
        return {16, astc[k][0], astc[k][1]};
    }
    if (f >= 0x41 && f <= 0x50) {
        const int b8 = (f <= 0x42) || (f == 0x45 || f == 0x46) || (f == 0x49 || f == 0x4A);
        return {static_cast<uint8_t>(b8 ? 8 : 16), 4, 4};
    }
    static const struct {
        uint8_t lo, hi, bpb;
    } r[] = {
        {0x01, 0x04, 1}, {0x05, 0x09, 2}, {0x0A, 0x0C, 4}, {0x0D, 0x10, 2}, {0x11, 0x15, 4}, {0x16, 0x18, 8},
        {0x19, 0x1C, 3}, {0x1D, 0x21, 6}, {0x22, 0x24, 12}, {0x25, 0x28, 4}, {0x29, 0x2D, 8}, {0x2E, 0x30, 16},
        {0x31, 0x31, 1}, {0x32, 0x32, 2}, {0x33, 0x35, 4}, {0x36, 0x36, 8}, {0x37, 0x38, 4}, {0x39, 0x3C, 2},
        {0x3D, 0x40, 4}, {0x51, 0x52, 1}, {0x53, 0x54, 2}, {0x55, 0x56, 4}, {0x57, 0x58, 2}, {0x59, 0x5A, 4},
        {0x5B, 0x5C, 8}, {0x5D, 0x5E, 3}, {0x5F, 0x60, 6}, {0x61, 0x62, 12}, {0x63, 0x64, 4}, {0x65, 0x66, 8},
        {0x67, 0x68, 16}, {0x69, 0x6C, 4}, {0x6D, 0x70, 4}, {0x71, 0x75, 8}, {0x76, 0x78, 16}, {0x95, 0x98, 2},
        {0x99, 0x9C, 4},
    };
    for (const auto& e : r) {
        if (f >= e.lo && f <= e.hi) return {e.bpb, 1, 1};
    }
    return {0, 1, 1};
}

uint64_t Mip(uint64_t s, unsigned l) {
    s = l < 64 ? s >> l : 0;
    return s ? s : 1;
}

uint64_t Blk(uint64_t s, uint32_t b) { return (s + b - 1) / b; }

unsigned PickTile(uint32_t gobs) { return gobs >= 16 ? 4 : gobs >= 8 ? 3 : gobs >= 4 ? 2 : gobs >= 2 ? 1 : 0; }

unsigned AdjTile(unsigned shift, uint32_t unit, uint32_t dim) {
    if (!shift) return 0;
    uint32_t x = unit << (shift - 1);
    if (x >= dim) {
        while (--shift) {
            x >>= 1;
            if (x < dim) break;
        }
    }
    return shift;
}

void Shape(const nvn_texdesc* d, unsigned* dpl, int* layered, uint32_t* w, uint32_t* h, uint32_t* z) {
    *w = d->width;
    *h = d->height;
    *z = d->depth;
    *layered = 0;
    switch (d->target) {
        case 0: *dpl = 1; *h = 1; *z = 1; break;
        case 3: *dpl = 1; *z = d->height; *h = 1; *layered = 1; break;
        case 2: *dpl = 3; break;
        case 4:
        case 6: *dpl = 2; *layered = 1; break;
        case 8: *dpl = 2; *z = 6; *layered = 1; break;
        case 9: *dpl = 2; *layered = 1; break;
        default: *dpl = 2; *z = 1; break;
    }
    if (*z == 0) *z = 1;
}

void SamplesXY(int s, uint32_t* sx, uint32_t* sy) {
    *sx = *sy = 1;
    if (s == 2) *sx = 2;
    else if (s == 4) *sx = *sy = 2;
    else if (s == 8) {
        *sx = 4;
        *sy = 2;
    }
}

uint64_t LevelOffset(const nvn_texdesc* d, unsigned level, unsigned dpl, uint32_t w, uint32_t h, uint32_t z,
                     unsigned tileH, unsigned tileD, FmtInfo t) {
    uint32_t sx, sy;
    SamplesXY(d->samples, &sx, &sy);
    uint64_t off = 0;
    if (level > 32) level = 32;
    for (unsigned i = 0; i < level; ++i) {
        const uint64_t lw = Blk(Mip(static_cast<uint64_t>(w) * sx, i), t.bw);
        const uint64_t lh = dpl >= 2 ? Blk(Mip(static_cast<uint64_t>(h) * sy, i), t.bh) : 1;
        const uint64_t ld = dpl >= 3 ? Mip(z, i) : 1;
        const uint64_t lwb = lw * t.bpb;
        const unsigned th = AdjTile(tileH, 8, lh > 0xFFFFFFFFu ? 0xFFFFFFFFu : static_cast<uint32_t>(lh));
        const unsigned td = AdjTile(tileD, 1, ld > 0xFFFFFFFFu ? 0xFFFFFFFFu : static_cast<uint32_t>(ld));
        const uint64_t wg = (lwb + 63) / 64;
        const uint64_t hg = (lh + 7) / 8;
        const uint64_t wt = wg;
        const uint64_t ht = (hg + (1u << th) - 1) >> th;
        const uint64_t dt = (ld + (1u << td) - 1) >> td;
        off += wt * ht * dt << (9 + th + td);
    }
    return off;
}

uint64_t LayerBytes(const nvn_texdesc* d, unsigned dpl, int layered, uint32_t w, uint32_t h, uint32_t z,
                    unsigned tileH, unsigned tileD, FmtInfo t) {
    uint64_t ls = LevelOffset(d, d->levels ? d->levels : 1, dpl, w, h, z, tileH, tileD, t);
    if (layered) {
        const uint32_t hh = Blk(h, t.bh);
        unsigned th = tileH;
        unsigned td = tileD;
        while (th && hh <= (8u << (th - 1))) --th;
        while (td && z <= (1u << (td - 1))) --td;
        const uint64_t align = 1ull << (th + td + 9);
        ls = nn::util::AlignUp(ls, align);
    }
    return ls;
}

}  // namespace

extern "C" {

int nvn_fmt_bpb(int f, int* bw, int* bh) {
    const FmtInfo t = FmtOf(f);
    if (bw) *bw = t.bw;
    if (bh) *bh = t.bh;
    return t.bpb;
}

void nvn_tex_layout(const nvn_texdesc* d, nvn_texlayout* o) {
    const FmtInfo t = FmtOf(d->format);
    unsigned dpl;
    int layered;
    uint32_t w, h, z;
    Shape(d, &dpl, &layered, &w, &h, &z);
    uint32_t sx, sy;
    SamplesXY(d->samples, &sx, &sy);
    o->bpb = t.bpb;
    o->tileH = o->tileD = 0;
    o->layers = layered ? z : 1;
    if (!t.bpb) {
        o->size = 0;
        o->align = 512;
        o->layer_size = 0;
        return;
    }
    if (d->target == 10) {
        o->layer_size = o->size = static_cast<uint64_t>(t.bpb) * d->width;
        o->align = t.bpb == 12 ? 4 : t.bpb;
        return;
    }
    if (nvn_tex_is_linear(d)) {
        o->align = (d->flags & 0x40) ? 128 : 32;
        const uint32_t stride = nvn_tex_linear_stride(d);
        o->layer_size = o->size = static_cast<uint64_t>(stride) * h;
        return;
    }
    unsigned tileH = 0;
    unsigned tileD = 0;
    if (d->pkg_block_h) {
        const unsigned pl = static_cast<unsigned>(d->pkg_block_h - 1) & 0xFF;
        if (dpl >= 2) tileH = (pl & 0xF) > 5 ? 5 : pl & 0xF;
        if (dpl == 3) tileD = (pl >> 4) > 5 ? 5 : pl >> 4;
    } else if (dpl == 2) {
        const uint64_t ah = Blk(static_cast<uint64_t>(h) * sy, t.bh);
        const uint64_t gobs = (ah + ah / 2) / 8;
        tileH = PickTile(gobs > 0xFFFFFFFFu ? 0xFFFFFFFFu : static_cast<uint32_t>(gobs));
    } else if (dpl == 3) {
        tileD = PickTile(z + z / 2);
    }
    uint64_t ls = LayerBytes(d, dpl, layered, w, h, z, tileH, tileD, t);
    if ((d->flags & 0x200) && !d->pkg_block_h) {
        const uint64_t minimal = LayerBytes(d, dpl, layered, w, h, z, 0, 0, t);
        if (minimal != ls) {
            tileH = tileD = 0;
            ls = minimal;
        }
    }
    o->tileH = tileH;
    o->tileD = tileD;
    o->layer_size = ls;
    o->size = layered ? ls * z : ls;
    o->align = 512;
}

uint64_t nvn_tex_level_offset(const nvn_texdesc* d, unsigned level) {
    const FmtInfo t = FmtOf(d->format);
    unsigned dpl;
    int layered;
    uint32_t w, h, z;
    Shape(d, &dpl, &layered, &w, &h, &z);
    if (!t.bpb || nvn_tex_is_linear(d) || d->target == 10) return 0;
    nvn_texlayout L;
    nvn_tex_layout(d, &L);
    return LevelOffset(d, level, dpl, w, h, z, L.tileH, L.tileD, t);
}

void nvn_tex_level_tiles(const nvn_texdesc* d, unsigned level, unsigned* tileH, unsigned* tileD) {
    const FmtInfo t = FmtOf(d->format);
    unsigned dpl;
    int layered;
    uint32_t w, h, z;
    Shape(d, &dpl, &layered, &w, &h, &z);
    uint32_t sx, sy;
    SamplesXY(d->samples, &sx, &sy);
    nvn_texlayout L;
    nvn_tex_layout(d, &L);
    const uint64_t lh = dpl >= 2 ? Blk(Mip(static_cast<uint64_t>(h) * sy, level), t.bh) : 1;
    const uint64_t ld = dpl >= 3 ? Mip(z, level) : 1;
    *tileH = AdjTile(L.tileH, 8, lh > 0xFFFFFFFFu ? 0xFFFFFFFFu : static_cast<uint32_t>(lh));
    *tileD = AdjTile(L.tileD, 1, ld > 0xFFFFFFFFu ? 0xFFFFFFFFu : static_cast<uint32_t>(ld));
}

uint32_t nvn_tex_linear_stride(const nvn_texdesc* d) {
    if (d->stride) return d->stride;
    int bw, bh;
    const int bpb = nvn_fmt_bpb(d->format, &bw, &bh);
    const uint32_t align = (d->flags & 0x40) ? 128 : 32;
    const uint64_t s = nn::util::AlignUp((static_cast<uint64_t>(d->width) + bw - 1) / bw * bpb, align);
    return s > 0xFFFFFFFFu ? nn::util::AlignDown(0xFFFFFFFFu, align) : static_cast<uint32_t>(s);
}

uint64_t nvn_tex_level0_linear(const nvn_texdesc* d, const uint8_t* src, uint64_t n, uint8_t* dst) {
    const FmtInfo t = FmtOf(d->format);
    unsigned dpl;
    int layered;
    uint32_t w, h, z;
    Shape(d, &dpl, &layered, &w, &h, &z);
    if (!t.bpb || nvn_tex_is_linear(d) || d->target == 10 || d->samples > 1) return 0;
    nvn_texlayout L;
    nvn_tex_layout(d, &L);
    unsigned th, td;
    nvn_tex_level_tiles(d, 0, &th, &td);
    const uint64_t wb = Blk(w, t.bw) * t.bpb;
    const uint64_t rows = dpl >= 2 ? Blk(h, t.bh) : 1;
    const uint64_t slices = dpl == 3 ? z : 1;
    const uint64_t gx = (wb + 63) / 64;
    const uint64_t by = ((rows + 7) / 8 + (1u << th) - 1) >> th;
    const uint64_t block = 512ull << (th + td);
    const uint64_t level0 = gx * by * ((slices + (1u << td) - 1) >> td) * block;
    if (static_cast<uint64_t>(L.layers - 1) * L.layer_size + level0 > n) return 0;
    uint8_t* o = dst;
    for (uint32_t l = 0; l < L.layers; ++l) {
        for (uint64_t s = 0; s < slices; ++s) {
            const uint8_t* slice =
                src + l * L.layer_size + (s >> td) * by * gx * block + (s & ((1u << td) - 1)) * (512ull << th);
            for (uint64_t y = 0; y < rows; ++y, o += wb) {
                const uint8_t* row = slice + (y >> (3 + th)) * gx * block + ((y >> 3) & ((1u << th) - 1)) * 512 +
                                     ((y & 7) >> 2) * 128 + ((y & 3) >> 1) * 32 + (y & 1) * 16;
                uint64_t x = 0;
                for (; x + 64 <= wb; x += 64) {
                    const uint8_t* g = row + (x >> 6) * block;
                    std::memcpy(o + x, g, 16);
                    std::memcpy(o + x + 16, g + 64, 16);
                    std::memcpy(o + x + 32, g + 256, 16);
                    std::memcpy(o + x + 48, g + 320, 16);
                }
                for (; x < wb; x += 16) {
                    static const uint16_t piece[4] = {0, 64, 256, 320};
                    std::memcpy(o + x, row + (x >> 6) * block + piece[(x & 63) >> 4], wb - x < 16 ? wb - x : 16);
                }
            }
        }
    }
    return static_cast<uint64_t>(o - dst);
}

}  // extern "C"
