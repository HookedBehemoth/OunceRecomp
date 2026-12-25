#include "vk_TextureLayout.h"

#include "nn/util/util_BitUtil.h"

#include <cstdlib>
#include <cstring>

namespace vk {
namespace {

struct FmtInfo {
    u8 bpb, bw, bh;
};

FmtInfo FmtOf(nvn::Format format) {
    const int f = static_cast<int>(format);
    static const u8 astc[14][2] = {{4, 4}, {5, 4}, {5, 5}, {6, 5}, {6, 6}, {8, 5}, {8, 6},
                                        {8, 8}, {10, 5}, {10, 6}, {10, 8}, {10, 10}, {12, 10}, {12, 12}};
    if (f >= 0x79 && f <= 0x94) {
        const int k = (f - 0x79) % 14;
        return {16, astc[k][0], astc[k][1]};
    }
    if (f >= 0x41 && f <= 0x50) {
        const int b8 = (f <= 0x42) || (f == 0x45 || f == 0x46) || (f == 0x49 || f == 0x4A);
        return {static_cast<u8>(b8 ? 8 : 16), 4, 4};
    }
    static const struct {
        u8 lo, hi, bpb;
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

u64 Mip(u64 s, unsigned l) {
    s = l < 64 ? s >> l : 0;
    return s ? s : 1;
}

u64 Blk(u64 s, u32 b) { return (s + b - 1) / b; }

unsigned PickTile(u32 gobs) { return gobs >= 16 ? 4 : gobs >= 8 ? 3 : gobs >= 4 ? 2 : gobs >= 2 ? 1 : 0; }

unsigned AdjTile(unsigned shift, u32 unit, u32 dim) {
    if (!shift) return 0;
    u32 x = unit << (shift - 1);
    if (x >= dim) {
        while (--shift) {
            x >>= 1;
            if (x < dim) break;
        }
    }
    return shift;
}

void Shape(const TextureShape& d, unsigned* dpl, int* layered, u32* w, u32* h, u32* z) {
    *w = d.width;
    *h = d.height;
    *z = d.depth;
    *layered = 0;
    switch (static_cast<int>(d.target)) {
        case 0: *dpl = 1; *h = 1; *z = 1; break;
        case 3: *dpl = 1; *z = d.height; *h = 1; *layered = 1; break;
        case 2: *dpl = 3; break;
        case 4:
        case 6: *dpl = 2; *layered = 1; break;
        case 8: *dpl = 2; *z = 6; *layered = 1; break;
        case 9: *dpl = 2; *layered = 1; break;
        default: *dpl = 2; *z = 1; break;
    }
    if (*z == 0) *z = 1;
}

void SamplesXY(int s, u32* sx, u32* sy) {
    *sx = *sy = 1;
    if (s == 2) *sx = 2;
    else if (s == 4) *sx = *sy = 2;
    else if (s == 8) {
        *sx = 4;
        *sy = 2;
    }
}

u64 LevelOffset(const TextureShape& d, unsigned level, unsigned dpl, u32 w, u32 h, u32 z,
                     unsigned tileH, unsigned tileD, FmtInfo t) {
    u32 sx, sy;
    SamplesXY(d.samples, &sx, &sy);
    u64 off = 0;
    if (level > 32) level = 32;
    for (unsigned i = 0; i < level; ++i) {
        const u64 lw = Blk(Mip(static_cast<u64>(w) * sx, i), t.bw);
        const u64 lh = dpl >= 2 ? Blk(Mip(static_cast<u64>(h) * sy, i), t.bh) : 1;
        const u64 ld = dpl >= 3 ? Mip(z, i) : 1;
        const u64 lwb = lw * t.bpb;
        const unsigned th = AdjTile(tileH, 8, lh > 0xFFFFFFFFu ? 0xFFFFFFFFu : static_cast<u32>(lh));
        const unsigned td = AdjTile(tileD, 1, ld > 0xFFFFFFFFu ? 0xFFFFFFFFu : static_cast<u32>(ld));
        const u64 wg = (lwb + 63) / 64;
        const u64 hg = (lh + 7) / 8;
        const u64 wt = wg;
        const u64 ht = (hg + (1u << th) - 1) >> th;
        const u64 dt = (ld + (1u << td) - 1) >> td;
        off += wt * ht * dt << (9 + th + td);
    }
    return off;
}

u64 LayerBytes(const TextureShape& d, unsigned dpl, int layered, u32 w, u32 h, u32 z,
                    unsigned tileH, unsigned tileD, FmtInfo t) {
    u64 ls = LevelOffset(d, d.levels ? d.levels : 1, dpl, w, h, z, tileH, tileD, t);
    if (layered) {
        const u32 hh = Blk(h, t.bh);
        unsigned th = tileH;
        unsigned td = tileD;
        while (th && hh <= (8u << (th - 1))) --th;
        while (td && z <= (1u << (td - 1))) --td;
        const u64 align = 1ull << (th + td + 9);
        ls = nn::util::AlignUp(ls, align);
    }
    return ls;
}

constexpr nvn::TextureFlags kLinearFlags = nvn::TextureFlags::Linear | nvn::TextureFlags::LinearRenderTarget;

/// (a linear render target's rows start at every 128 bytes)
u32 GetRowAlignment(const TextureShape& d) { return NN_UTIL_HAS_ANY(d.flags, nvn::TextureFlags::LinearRenderTarget) ? 128 : 32; }

}  // namespace

bool IsLinear(const TextureShape& shape) { return NN_UTIL_HAS_ANY(shape.flags, kLinearFlags); }

FormatBlock GetFormatBlock(nvn::Format format) {
    const FmtInfo t = FmtOf(format);
    return {t.bpb, t.bw, t.bh};
}

TextureLayout GetTextureLayout(const TextureShape& d) {
    TextureLayout o = {};
    const FmtInfo t = FmtOf(d.format);
    unsigned dpl;
    int layered;
    u32 w, h, z;
    Shape(d, &dpl, &layered, &w, &h, &z);
    u32 sx, sy;
    SamplesXY(d.samples, &sx, &sy);
    o.blockBytes = t.bpb;
    o.layers = layered ? z : 1;
    if (!t.bpb) {
        o.size = 0;
        o.alignment = 512;
        return o;
    }
    if (d.target == nvn::TextureTarget::TargetBuffer) {
        o.layerSize = o.size = static_cast<u64>(t.bpb) * d.width;
        o.alignment = t.bpb == 12 ? 4 : t.bpb;
        return o;
    }
    if (IsLinear(d)) {
        o.alignment = GetRowAlignment(d);
        const u32 stride = GetLinearStride(d);
        o.layerSize = o.size = static_cast<u64>(stride) * h;
        return o;
    }
    unsigned tileH = 0;
    unsigned tileD = 0;
    if (d.packagedLayout) {
        const unsigned pl = static_cast<unsigned>(d.packagedLayout - 1) & 0xFF;
        if (dpl >= 2) tileH = (pl & 0xF) > 5 ? 5 : pl & 0xF;
        if (dpl == 3) tileD = (pl >> 4) > 5 ? 5 : pl >> 4;
    } else if (dpl == 2) {
        const u64 ah = Blk(static_cast<u64>(h) * sy, t.bh);
        const u64 gobs = (ah + ah / 2) / 8;
        tileH = PickTile(gobs > 0xFFFFFFFFu ? 0xFFFFFFFFu : static_cast<u32>(gobs));
    } else if (dpl == 3) {
        tileD = PickTile(z + z / 2);
    }
    u64 ls = LayerBytes(d, dpl, layered, w, h, z, tileH, tileD, t);
    if (NN_UTIL_HAS_ANY(d.flags, nvn::TextureFlags::MinimalLayout) && !d.packagedLayout) {
        const u64 minimal = LayerBytes(d, dpl, layered, w, h, z, 0, 0, t);
        if (minimal != ls) {
            tileH = tileD = 0;
            ls = minimal;
        }
    }
    o.blockHeight = tileH;
    o.blockDepth = tileD;
    o.layerSize = ls;
    o.size = layered ? ls * z : ls;
    o.alignment = 512;
    return o;
}

LevelBlock GetLevelBlock(const TextureShape& d, u32 level) {
    const FmtInfo t = FmtOf(d.format);
    unsigned dpl;
    int layered;
    u32 w, h, z;
    Shape(d, &dpl, &layered, &w, &h, &z);
    u32 sx, sy;
    SamplesXY(d.samples, &sx, &sy);
    const TextureLayout L = GetTextureLayout(d);
    const u64 lh = dpl >= 2 ? Blk(Mip(static_cast<u64>(h) * sy, level), t.bh) : 1;
    const u64 ld = dpl >= 3 ? Mip(z, level) : 1;
    return {AdjTile(L.blockHeight, 8, lh > 0xFFFFFFFFu ? 0xFFFFFFFFu : static_cast<u32>(lh)),
            AdjTile(L.blockDepth, 1, ld > 0xFFFFFFFFu ? 0xFFFFFFFFu : static_cast<u32>(ld))};
}

u32 GetLinearStride(const TextureShape& d) {
    if (d.stride) return d.stride;
    const FmtInfo t = FmtOf(d.format);
    const u32 align = GetRowAlignment(d);
    const u64 s = nn::util::AlignUp((static_cast<u64>(d.width) + t.bw - 1) / t.bw * t.bpb, align);
    return s > 0xFFFFFFFFu ? nn::util::AlignDown(0xFFFFFFFFu, align) : static_cast<u32>(s);
}

u64 CopyLevelToRows(const TextureShape& d, const u8* src, u64 n, u8* dst) {
    const FmtInfo t = FmtOf(d.format);
    unsigned dpl;
    int layered;
    u32 w, h, z;
    Shape(d, &dpl, &layered, &w, &h, &z);
    if (!t.bpb || IsLinear(d) || d.target == nvn::TextureTarget::TargetBuffer || d.samples > 1) return 0;
    const TextureLayout L = GetTextureLayout(d);
    const auto [th, td] = GetLevelBlock(d, 0);
    const u64 wb = Blk(w, t.bw) * t.bpb;
    const u64 rows = dpl >= 2 ? Blk(h, t.bh) : 1;
    const u64 slices = dpl == 3 ? z : 1;
    const u64 gx = (wb + 63) / 64;
    const u64 by = ((rows + 7) / 8 + (1u << th) - 1) >> th;
    const u64 block = 512ull << (th + td);
    const u64 level0 = gx * by * ((slices + (1u << td) - 1) >> td) * block;
    if (static_cast<u64>(L.layers - 1) * L.layerSize + level0 > n) return 0;
    u8* o = dst;
    for (u32 l = 0; l < L.layers; ++l) {
        for (u64 s = 0; s < slices; ++s) {
            const u8* slice =
                src + l * L.layerSize + (s >> td) * by * gx * block + (s & ((1u << td) - 1)) * (512ull << th);
            for (u64 y = 0; y < rows; ++y, o += wb) {
                const u8* row = slice + (y >> (3 + th)) * gx * block + ((y >> 3) & ((1u << th) - 1)) * 512 +
                                     ((y & 7) >> 2) * 128 + ((y & 3) >> 1) * 32 + (y & 1) * 16;
                u64 x = 0;
                for (; x + 64 <= wb; x += 64) {
                    const u8* g = row + (x >> 6) * block;
                    std::memcpy(o + x, g, 16);
                    std::memcpy(o + x + 16, g + 64, 16);
                    std::memcpy(o + x + 32, g + 256, 16);
                    std::memcpy(o + x + 48, g + 320, 16);
                }
                for (; x < wb; x += 16) {
                    static const u16 piece[4] = {0, 64, 256, 320};
                    std::memcpy(o + x, row + (x >> 6) * block + piece[(x & 63) >> 4], wb - x < 16 ? wb - x : 16);
                }
            }
        }
    }
    return static_cast<u64>(o - dst);
}

}  // namespace vk
