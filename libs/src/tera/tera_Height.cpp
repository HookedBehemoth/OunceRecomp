#include "tera/tera_Height.h"

#include "nn/util/util_Arithmetic.h"
#include "nn/util/util_Memory.h"

namespace tera {
namespace {

template <typename T>
T ReadAt(const u8* p, u64 off) {
    T v;
    nn::util::CopyMemory(&v, p + off, sizeof(T));
    return v;
}

template <typename T>
void WriteAt(u8* p, u64 off, T v) {
    nn::util::CopyMemory(p + off, &v, sizeof(T));
}

s32 FloatToS32Trunc(f32 x) {
    if (x != x) return 0;
    if (x >= 2147483648.0f) return 0x7fffffff;
    if (x <= -2147483648.0f) return static_cast<s32>(0x80000000u);
    return static_cast<s32>(x);
}

f32 DivDefaultNaN(f32 a, f32 b) {
    const f32 r = a / b;
    return (r != r) ? __builtin_bit_cast(f32, 0x7fc00000u) : r;
}

f32 MinF32(f32 a, f32 b) {
    if (a != a) return b;
    if (b != b) return a;
    return a < b ? a : b;
}

f32 MaxF32(f32 a, f32 b) {
    if (a != a) return b;
    if (b != b) return a;
    return a > b ? a : b;
}

u32 BelowBitCount(u32 mask, u32 slot) {
    u32 v = mask & ~(0xffffffffu << (slot & 31));
    v = v - ((v >> 1) & 0x55555555u);
    v = (v & 0x33333333u) + ((v >> 2) & 0x33333333u);
    v = (v + (v >> 4)) & 0x0f0f0f0fu;
    return (v * 0x01010101u) >> 24;
}

// ---- Height Sample Helpers ----

constexpr f32 kBoundsScale = 65535.0f;
constexpr u32 kLevelStride = 0x20;
constexpr u32 kTexelInfoFloat = 1;

void SplitAxis(f32 c, f32 n, bool clamp, s32* cell, f32* frac) {
    if (c < 0.0f) {
        const bool below = c < -n;
        const f32 wrapped = c + n;
        c = (below || clamp) ? 0.0f : wrapped;
    } else if (c + 1.0f > n) {
        if (clamp) {
            c = n - 1.0f;
        } else if (!(c > n + n)) {
            c = c - n;
        } else {
            c = n - 1.0f;
        }
    }
    const s32 t = FloatToS32Trunc(c);
    const f32 tf = static_cast<f32>(t);
    const bool ne = !(c == tf);
    const bool lt = ne && !(c >= 0.0f);
    const s32 i = static_cast<s32>(static_cast<u32>(t) - (lt ? 1u : 0u));
    *cell = i;
    *frac = c - static_cast<f32>(i);
}

struct BoundsLevelView {
    const u8* texels;
    u8 stride;
    u16 dim_x;
    u16 dim_z;
    u16 scale_x;
    u16 scale_z;
    f32 offset_x;
    f32 offset_z;
};

BoundsLevelView LevelAt(const u8* s, u32 index) {
    const u8* l = s + static_cast<u64>(index) * kLevelStride;
    BoundsLevelView r;
    nn::util::CopyMemory(&r.texels, l + 0x08, 8);
    r.stride = l[0x16];
    nn::util::CopyMemory(&r.dim_x, l + 0x18, 2);
    nn::util::CopyMemory(&r.dim_z, l + 0x1a, 2);
    nn::util::CopyMemory(&r.scale_x, l + 0x1c, 2);
    nn::util::CopyMemory(&r.scale_z, l + 0x1e, 2);
    nn::util::CopyMemory(&r.offset_x, l + 0x20, 4);
    nn::util::CopyMemory(&r.offset_z, l + 0x24, 4);
    return r;
}

u32 NegBias(const u8* s) {
    u32 base;
    nn::util::CopyMemory(&base, s + 0x10, 4);
    return 0u - (s[0] == 0 ? base : 0u);
}

Cell LevelCell(const BoundsLevelView& lv, f32 u, f32 v) {
    const f32 su = (u + lv.offset_x) * static_cast<f32>(lv.scale_x);
    const f32 sv = (v + lv.offset_z) * static_cast<f32>(lv.scale_z);
    Cell c;
    CellSplit(&c, true, su, sv, static_cast<f32>(lv.dim_x), static_cast<f32>(lv.dim_z));
    return c;
}

s32 ClampLow(s32 c, u32 dim) {
    const s32 top = static_cast<s32>(dim - 1u);
    const s32 r = c < top ? c : top;
    return c < 0 ? 0 : r;
}

s32 ClampNext(s32 c, u32 dim) {
    const s32 top = static_cast<s32>(dim - 1u);
    const s32 next = static_cast<s32>(static_cast<u32>(c) + 1u);
    const s32 r = next >= top ? top : next;
    return c < -1 ? 0 : r;
}

f32 ViewHeight(const ViewParams* view, f32 t) {
    return (view->height_hi - view->height_lo) * t + view->height_lo;
}

// ---- Height Bounds Helpers ----

constexpr u32 kDTexels = 0x02;
constexpr u32 kDBorder = 0x04;
constexpr u32 kDFormat = 0x05;
constexpr u32 kDFlags = 0x06;
constexpr u32 kDSlot = 0x01;
constexpr u32 kDataTexels = 0x4c0;
constexpr u32 kDataBounds = 0x4c8;
constexpr u32 kTypeOffsets = 0x08;
constexpr u32 kTypeTotal = 0x40;

constexpr u32 kHeaderFormatMap[42] = {
    0x1e, 0x22, 0x1e, 0x22, 0x1e, 0x22, 0x01, 0x03, 0x0a, 0x0c, 0x2c, 0x2f, 0x1e, 0x22,
    0x1e, 0x22, 0x1e, 0x22, 0x1e, 0x22, 0x1e, 0x22, 0x1e, 0x22, 0x1e, 0x22, 0x1e, 0x22,
    0x1e, 0x22, 0x1e, 0x22, 0x1e, 0x22, 0x1e, 0x22, 0x1e, 0x22, 0x1e, 0x22, 0x1e, 0x22,
};

constexpr u8 kBuildFormatMap[42] = {
    0x1e, 0x22, 0x1e, 0x22, 0x1e, 0x22, 0x01, 0x03, 0x0a, 0x0c, 0x2c, 0x2f, 0x1e, 0x22,
    0x1e, 0x22, 0x1e, 0x22, 0x1e, 0x22, 0x1e, 0x22, 0x1e, 0x22, 0x1e, 0x22, 0x1e, 0x22,
    0x1e, 0x22, 0x1e, 0x22, 0x1e, 0x22, 0x1e, 0x22, 0x1e, 0x22, 0x1e, 0x22, 0x1e, 0x22,
};

constexpr s32 kBuildTexelBytes[57] = {
    1, 0, 1, 0, 2, 0, 2, 0, 2, 2, 0, 2, 0, 2, 2, 2, 2, 0, 0, 4, 4, 0, 4, 0, 4, 4, 0, 0, 0,
    4, 0, 4, 0, 4, 4, 0, 0, 0, 8, 8, 0, 8, 0, 8, 0, 0, 16, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1,
};

s32 Q14Saturate(u32 u) {
    s32 w = static_cast<s32>(u);
    w = w > -0x8000 ? w : -0x8000;
    return w < 0x7fff ? w : 0x7fff;
}

s32 Q14Low(f32 v) {
    const f32 s = v * 16384.0f;
    const f32 t = static_cast<f32>(FloatToS32Trunc(s));
    const u32 belowZero = (s != t) ? static_cast<u32>(!(s >= 0.0f)) : 0u;
    return Q14Saturate(static_cast<u32>(FloatToS32Trunc(s)) - belowZero);
}

s32 Q14High(f32 v) {
    const f32 s = v * 16384.0f;
    const f32 t = static_cast<f32>(FloatToS32Trunc(s));
    const u32 atOrAbove = (s != t) ? static_cast<u32>(s >= 0.0f) : 0u;
    return Q14Saturate(static_cast<u32>(FloatToS32Trunc(s)) + atOrAbove);
}

u16 UnitU16(f32 v) {
    f32 s = 1.0f;
    if (!(v > 1.0f)) s = v;
    if (v < 0.0f) {
        s = 0.0f;
    } else {
        s = s * 65535.0f;
    }
    return static_cast<u16>(FloatToS32Trunc(s));
}

// ---- View Mask Helpers ----

f32 CameraPlaneDistance(const MaskPlane& pl, const f32 p[3]) {
    return p[2] * pl.normal[2] + (p[0] * pl.normal[0] + p[1] * pl.normal[1]);
}

void PutPlane(MaskVolume& q, const MaskCamera& c, s32 from, const f32 p[3]) {
    MaskPlane& pl = q.planes[q.plane_count];
    nn::util::CopyMemory(&pl, &c.planes[from], sizeof(pl));
    pl.distance = CameraPlaneDistance(pl, p);
    q.plane_count++;
}

f32 BoxPlaneDot(const MaskPlane& pl, const f32 lo[3], const f32 hi[3]) {
    const f32 px = pl.normal[0] > 0.0f ? lo[0] : hi[0];
    const f32 py = pl.normal[1] > 0.0f ? lo[1] : hi[1];
    const f32 pz = pl.normal[2] > 0.0f ? lo[2] : hi[2];
    return pz * pl.normal[2] + (py * pl.normal[1] + px * pl.normal[0]);
}

const Cascade& CascadeAt(const CascadeView& v, u32 c) {
    return v.cascades[v.cascade_count > c ? c : 0];
}

u32 InlineBoxTest(const MaskOccluder& mo, f32 vx, f32 vy, f32 depth, f32 r, f32 h, f32 hy, f32 near) {
    const Occluder& o = *mo.grid;
    const f32 (*m)[4] = mo.to_view;
    const f32 t = (-depth) - r;
    const f32 nearest = o.depth_floor > t ? o.depth_floor : t;
    const f32 rx = (nn::util::Abs(m[0][1] * hy) + nn::util::Abs(m[0][0] * h)) + nn::util::Abs(m[0][2] * h);
    const f32 ry = (nn::util::Abs(m[1][1] * hy) + nn::util::Abs(m[1][0] * h)) + nn::util::Abs(m[1][2] * h);
    const f32 rec[2] = {1.0f / (r - depth), 1.0f / nearest};
    auto minp = [&](f32 v) { return MinF32(rec[0] * v, rec[1] * v); };
    auto maxp = [&](f32 v) { return MaxF32(rec[0] * v, rec[1] * v); };
    const f32 xmin = minp(vx - rx);
    const f32 ymin = minp(vy - ry);
    const f32 ymax = maxp(vy + ry);
    const f32 xmax = maxp(vx + rx);
    const s32 X0 = FloatToS32Trunc(xmin * o.projection_scale[0] + o.projection_offset[0]);
    const s32 Y0 = FloatToS32Trunc(ymin * o.projection_scale[1] + o.projection_offset[1]);
    const s32 X1 = FloatToS32Trunc(xmax * o.projection_scale[0] + o.projection_offset[0]);
    const s32 Y1 = FloatToS32Trunc(ymax * o.projection_scale[1] + o.projection_offset[1]);
    const s32 W = o.grid_nx_minus_1;
    const s32 H = o.grid_ny_minus_1;
    const s32 x0 = X0 < 0 ? 0 : X0;
    const s32 hy1 = static_cast<s32>(static_cast<u32>(H) - static_cast<u32>(Y1));
    const s32 row0 = hy1 < 0 ? 0 : hy1;
    const s32 x1 = X1 < W ? X1 : W;
    const s32 hy0 = static_cast<s32>(static_cast<u32>(H) - static_cast<u32>(Y0));
    const s32 row1 = hy0 < H ? hy0 : H;
    u32 result = 1u & ~(o.flags >> 1);
    s32 L = static_cast<s8>(o.top_level);
    if (L >= 0) {
        for (;;) {
            const s32 s = L + 1;
            s32 r0 = static_cast<s32>(static_cast<u32>(row0) >> s);
            const s32 r1 = row1 >> s;
            if (r0 > r1) return result;
            const s32 c0 = static_cast<s32>(static_cast<u32>(x0) >> s);
            const s32 c1 = x1 >> s;
            const u32 li = static_cast<u32>(L) < o.level_count ? static_cast<u32>(L) : 0u;
            if (c0 > c1) return result;
            const OccluderLevel& lv = o.levels[li];
            const s32 stride = lv.row_stride;
            s32 start = r0 * stride + c0 + lv.first_cell;
            const s32 cols = c1 - c0 + 1;
            bool nextLevel = false;
            for (;;) {
                s32 idx = start;
                for (s32 k = cols; k != 0; k--, idx++) {
                    const u32 ci = static_cast<u32>(idx) < o.pyramid_cell_count ? static_cast<u32>(idx) : 0u;
                    const OccluderPyramidCell& cell = o.pyramid_cells[static_cast<s32>(ci)];
                    if (cell.far_depth > near) return 0;
                    if ((cell.undecided & 3) != 0 || !(cell.near_depth < near)) {
                        nextLevel = true;
                        break;
                    }
                }
                if (nextLevel) break;
                start += stride;
                const bool last = r0 == r1;
                r0++;
                if (last) return result;
            }
            const bool more = L > 0;
            L--;
            if (!more) break;
        }
    }
    u32 bits = 0;
    if (row0 <= row1 && x0 <= x1) {
        const s64 stride = o.depth_row_stride;
        const OccluderDepthCell* rowp = o.depth_cells + stride * static_cast<s64>(static_cast<u32>(row0)) +
                                        static_cast<u32>(x0);
        for (s32 row = row0;;) {
            const OccluderDepthCell* p = rowp;
            for (s32 k = x1 - x0 + 1; k != 0; k--, p++) {
                if (p->far_depth > near) return 0;
                bits |= p->bits;
            }
            row++;
            rowp += stride;
            if (row1 + 1 == row) break;
        }
        bits = (bits & 3u) << 1;
    }
    return result | bits;
}

// ---- View Ranges Helpers ----

constexpr u32 kViewResolution = 0x0c;
constexpr u32 kViewSplit = 0x3c;
constexpr u32 kViewRanges = 0x44;
constexpr u32 kViewStageCount = 0xf0;
constexpr u32 kViewStages = 0xf8;
constexpr u32 kViewMeshes = 0x128;
constexpr u32 kViewStageScale = 0x55c;
constexpr u32 kViewFlags = 0x5a0;

constexpr u32 kViewMeshResolution[5] = {4, 8, 16, 32, 64};

u64 StageIterations(const u8* view) {
    return (static_cast<u64>(static_cast<s64>(ReadAt<s32>(view, kViewStageCount))) << 3) >> 3;
}

void* const* Stages(const u8* view) {
    return ReadAt<void* const*>(view, kViewStages);
}

void RangesTail(u8* view, const f32 ratios[32]) {
    if (ReadAt<s32>(view, kViewStageCount) != 0) {
        const u64 n = StageIterations(view);
        void* const* st = Stages(view);
        for (u64 i = 0; i != n; i++) {
            f32* r = GroundStage::GetStageRanges(st[i]);
            LodRangesScale(r, ratios, ReadAt<f32>(view, kViewStageScale));
        }
    }
    const u32 res = view[kViewResolution];
    DrawView::SelectMeshes(view + kViewMeshes, res <= 4 ? kViewMeshResolution[res] : 0x10);
    DrawView::StoreResolution(view[kViewResolution]);
    WriteAt<u16>(view, kViewFlags, static_cast<u16>(ReadAt<u16>(view, kViewFlags) | 0x20));
}

// ---- Precull Constants ----

constexpr u32 kReleased = 0xffffffffu;
constexpr u32 kCascadeFirst = 5;
constexpr u32 kCascadeCount = 5;
constexpr f32 kNoFarOverride = -1.0f;

}  // namespace

// ---- Height Sample ----

void CellSplit(Cell* out, bool clamp, f32 u, f32 v, f32 sizeU, f32 sizeV) {
    SplitAxis(u, sizeU, clamp, &out->x, &out->fx);
    SplitAxis(v, sizeV, clamp, &out->y, &out->fy);
}

f32 HeightSampleBounded(HeightSamplerBounded* args, f32 u, f32 v) {
    const u8* s = args->sampler->bounds;
    const BoundsLevelView lv = LevelAt(s, *args->bound_level);
    const Cell c = LevelCell(lv, u, v);
    const s32 y = ClampLow(c.y, lv.dim_z);
    const s32 x = ClampLow(c.x, lv.dim_x);
    const u32 row = static_cast<u32>(y) * lv.dim_x + static_cast<u32>(x);
    const u32 offset = row * lv.stride + NegBias(s);
    const f32 top = DivDefaultNaN(static_cast<f32>(ReadAt<u16>(lv.texels, offset)), kBoundsScale);
    const f32 bottom = DivDefaultNaN(static_cast<f32>(ReadAt<u16>(lv.texels, offset + 2u)), kBoundsScale);
    const f32 t = *args->eye_t;
    f32 r = t > top ? top : t;
    r = t < bottom ? bottom : r;
    return ViewHeight(args->view, r);
}

f32 HeightSample(ViewParams* view, HeightSampler* sampler, f32 u, f32 v) {
    const u8* s = sampler->bounds;
    const BoundsLevelView lv = LevelAt(s, 0);
    const Cell c = LevelCell(lv, u, v);
    const u32 nb = NegBias(s);
    const s32 y0 = ClampLow(c.y, lv.dim_z);
    const s32 x0 = ClampLow(c.x, lv.dim_x);
    const s32 x1 = ClampNext(c.x, lv.dim_x);
    const s32 y1 = ClampNext(c.y, lv.dim_z);
    const u32 r0 = static_cast<u32>(y0) * lv.dim_x;
    const u32 r1 = static_cast<u32>(y1) * lv.dim_x;
    const u32 o00 = (r0 + static_cast<u32>(x0)) * lv.stride + nb;
    const u32 o01 = (r0 + static_cast<u32>(x1)) * lv.stride + nb;
    const u32 o10 = (r1 + static_cast<u32>(x0)) * lv.stride + nb;
    const u32 o11 = (r1 + static_cast<u32>(x1)) * lv.stride + nb;
    f32 h00;
    f32 h01;
    f32 h10;
    f32 h11;
    if (sampler->texel_info & kTexelInfoFloat) {
        h00 = ReadAt<f32>(lv.texels, o00);
        h01 = ReadAt<f32>(lv.texels, o01);
        h10 = ReadAt<f32>(lv.texels, o10);
        h11 = ReadAt<f32>(lv.texels, o11);
    } else {
        h00 = DivDefaultNaN(static_cast<f32>(ReadAt<u16>(lv.texels, o00)), kBoundsScale);
        h01 = DivDefaultNaN(static_cast<f32>(ReadAt<u16>(lv.texels, o01)), kBoundsScale);
        h10 = DivDefaultNaN(static_cast<f32>(ReadAt<u16>(lv.texels, o10)), kBoundsScale);
        h11 = DivDefaultNaN(static_cast<f32>(ReadAt<u16>(lv.texels, o11)), kBoundsScale);
    }
    const f32 a = (h01 - h00) * c.fx + h00;
    const f32 b = (h11 - h10) * c.fx + h10;
    const f32 h = (b - a) * c.fy + a;
    return ViewHeight(view, h);
}

// ---- Height Bounds ----

void HeightBoundsLayout(u8* type, BoundsLayout* layout, const u8* desc) {
    u32 n = ReadAt<u16>(desc, kDTexels);
    layout->align = 4;
    layout->size = 0;
    u32 k = 0;
    u32 offset = 0;
    if (n >= 2) {
        bool more;
        do {
            WriteAt<u32>(type, kTypeOffsets + 4 * k, offset);
            k++;
            more = n >= 4;
            n >>= 1;
            const u32 align = layout->align;
            const u32 size = layout->size;
            offset = (size + (n * n << 2) + align - 1) & (0u - align);
            layout->size = offset;
        } while (more);
        if (k - 1 > 0xd) return;
    }
    for (; k < 15; k++) WriteAt<u32>(type, kTypeOffsets + 4 * k, offset);
}

u32 CpuImageHeader(u8* header, const u8* data, const u8* desc) {
    u32 format = desc[kDFormat];
    if (format - 0x30 < 0x2a) format = kHeaderFormatMap[(format - 0x30) & 0xff];
    const u32 n = ReadAt<u16>(desc, kDTexels);
    const u32 b = desc[kDBorder];
    const u32 stride = TextureFormatEntry(format)->texel_bytes;
    const f32 offset = DivDefaultNaN(static_cast<f32>(b), static_cast<f32>(n));
    const u32 dim = n + (b << 1);
    header[1] = 0;
    WriteAt<u16>(header, 2, 0);
    for (u32 k = 0; k < 15; k++) {
        u8* l = header + 8 + 0x20 * k;
        nn::util::FillMemory(l, 0, 0xf);
        nn::util::FillMemory(l + 0x10, 0, 0x10);
    }
    const u32 size = dim * stride * dim;
    const u32 flags = ReadAt<u32>(desc, kDFlags);
    WriteAt<u16>(header, 0x1c, static_cast<u16>(n));
    WriteAt<u16>(header, 0x1e, static_cast<u16>(n));
    WriteAt<u16>(header, 0x14, static_cast<u16>(format));
    WriteAt<u64>(header, 0x08, ReadAt<u64>(data, kDataTexels));
    WriteAt<u16>(header, 0x18, static_cast<u16>(dim));
    WriteAt<u16>(header, 0x1a, static_cast<u16>(dim));
    header[0x16] = static_cast<u8>(stride);
    WriteAt<u16>(header, 2, 1);
    header[1] = 1;
    WriteAt<u32>(header, 0x10, size);
    WriteAt<f32>(header, 0x20, offset);
    WriteAt<f32>(header, 0x24, offset);
    header[0] = static_cast<u8>(((flags >> 12) & 7) + 1);
    return size;
}

void HeightBoundsHeader(const u8* type, u8* header, const u8* data, const u8* desc) {
    CpuImageHeader(header, data, desc);
    u32 n = ReadAt<u16>(desc, kDTexels);
    if (n < 2) return;
    u32 mask = ReadAt<u16>(header, 2);
    u32 count = header[1];
    u32 level = 2;
    for (u32 k = 0;; k++) {
        u8* l = header + 0x20 * k;
        const u64 texels = ReadAt<u64>(data, kDataBounds) + static_cast<u64>(ReadAt<u32>(type, kTypeOffsets + 4 * k));
        const u32 flags = ReadAt<u32>(desc, kDFlags);
        WriteAt<u16>(l, 0x34, 0x15);
        l[0x36] = 4;
        WriteAt<u64>(l, 0x28, texels);
        const f32 half = static_cast<f32>((n >> 1) & 0xffff);
        mask |= 1u << ((level - 1) & 31);
        WriteAt<u16>(header, 2, static_cast<u16>(mask));
        const f32 offset = DivDefaultNaN(0.0f, half);
        header[0] = static_cast<u8>(((flags >> 12) & 7) + 1);
        const u32 c = level > count ? level : count;
        level++;
        count = c & 0xff;
        header[1] = static_cast<u8>(c);
        WriteAt<f32>(l, 0x40, offset);
        WriteAt<f32>(l, 0x44, offset);
        const bool more = n > 3;
        n >>= 1;
        WriteAt<u16>(l, 0x38, static_cast<u16>(n));
        WriteAt<u16>(l, 0x3a, static_cast<u16>(n));
        WriteAt<u16>(l, 0x3c, static_cast<u16>(n));
        WriteAt<u16>(l, 0x3e, static_cast<u16>(n));
        WriteAt<u32>(l, 0x30, n * n << 2);
        if (!more) break;
    }
}

u32 HeightBoundsBuild(const u8* type, u8* out, u32 size, const u8* texels, u32 cpuSize, const u8* desc) {
    u32 format = desc[kDFormat];
    if (format - 0x30 <= 0x29) format = kBuildFormatMap[(format - 0x30) & 0xff];
    const u32 n = ReadAt<u16>(desc, kDTexels);
    if (n < 2) return 1;
    if (format != 0x14) return HeightBounds::BuildFallback(type, out, size, texels, cpuSize, desc);
    u32 dim = n >> 1;
    u32 prevDim = 0;
    u64 prevOffset = 0;
    for (u64 k = 0;; k++) {
        const u32 offset = ReadAt<u32>(type, kTypeOffsets + 4 * k);
        u8* level = out + offset;
        if (k == 0) {
            const u32 texel = (format - 1) <= 0x38 ? static_cast<u32>(kBuildTexelBytes[(format - 1) & 0xff]) : 0;
            if (dim == 0) return 1;
            const u32 b = desc[kDBorder];
            const u32 row = ReadAt<u16>(desc, kDTexels) + (b << 1);
            for (u64 y = 0; y != dim; y++) {
                const u32 r = b + (static_cast<u32>(y) << 1);
                const u32 r0 = row * r;
                const u32 r1 = row + r0;
                const u32 r2 = (r + 2) * row;
                for (u64 x = 0; x != dim; x++) {
                    const u32 c = b + (static_cast<u32>(x) << 1);
                    auto at = [&](u32 i) { return ReadAt<f32>(texels, static_cast<u32>(i * texel)); };
                    const f32 s1 = at(r0 + c);
                    const f32 s10 = at(c + 1 + r0);
                    const f32 s11 = at(c + 2 + r0);
                    const f32 s12 = at(r1 + c);
                    const f32 s13 = at(c + 1 + r1);
                    const f32 s14 = at(c + 2 + r1);
                    const f32 s15 = at(r2 + c);
                    const f32 s8 = at(c + 1 + r2);
                    const f32 s0 = at(c + 2 + r2);

                    f32 a = s1 >= s10 ? s1 : s10;
                    a = a >= s11 ? a : s11;
                    f32 m = s12 >= s13 ? s12 : s13;
                    m = m >= s14 ? m : s14;
                    f32 z = s15 >= s8 ? s15 : s8;
                    z = z >= s0 ? z : s0;
                    a = a >= m ? a : m;
                    const f32 hi = a >= z ? a : z;

                    f32 lo = s1 < s10 ? s1 : s10;
                    lo = lo < s11 ? lo : s11;
                    f32 lm = s12 < s13 ? s12 : s13;
                    lm = lm < s14 ? lm : s14;
                    f32 lz = s15 < s8 ? s15 : s8;
                    lz = lz < s0 ? lz : s0;
                    lo = lo < lm ? lo : lm;
                    lo = lo < lz ? lo : lz;

                    const u64 atOut = (x + y * dim) << 2;
                    WriteAt<u16>(level, atOut, UnitU16(hi));
                    WriteAt<u16>(level + 2, atOut, UnitU16(lo));
                }
            }
        } else {
            if (dim == 0) return 1;
            const u8* src = out + prevOffset;
            for (u64 y = 0; y != dim; y++) {
                const u8* p0 = src + y * (static_cast<u64>(prevDim) << 3);
                const u8* p1 = p0 + (static_cast<u64>(prevDim) << 2);
                u8* o = level + y * (static_cast<u64>(dim) << 2);
                for (u64 x = 0; x != dim; x++) {
                    const u8* a = p0 + 8 * x;
                    const u8* c = p1 + 8 * x;
                    const u16 h0 = ReadAt<u16>(a, 0);
                    const u16 h1 = ReadAt<u16>(a, 4);
                    const u16 h2 = ReadAt<u16>(c, 0);
                    const u16 h3 = ReadAt<u16>(c, 4);
                    const u16 l0 = ReadAt<u16>(a, 2);
                    const u16 l1 = ReadAt<u16>(a, 6);
                    const u16 l2 = ReadAt<u16>(c, 2);
                    const u16 l3 = ReadAt<u16>(c, 6);
                    u16 h = h0 > h1 ? h0 : h1;
                    const u16 hc = h2 > h3 ? h2 : h3;
                    h = h > hc ? h : hc;
                    u16 l = l0 < l1 ? l0 : l1;
                    const u16 lc = l2 < l3 ? l2 : l3;
                    l = l < lc ? l : lc;
                    WriteAt<u16>(o, 4 * x, h);
                    WriteAt<u16>(o, 4 * x + 2, l);
                }
            }
        }
        prevDim = dim;
        prevOffset = offset;
        const bool more = dim > 1;
        dim >>= 1;
        if (!more) return 1;
    }
}

u32 HeightRangeFromRecord(Resource* res, const u8* record) {
    res->height_lo = static_cast<s16>(Q14Low(ReadAt<f32>(record, 0x20)));
    res->height_hi = static_cast<s16>(Q14High(ReadAt<f32>(record, 0x24)));
    return 1;
}

void HeightRangeMerge(const u8* type, Node* node, const u8* desc, u8* x3) {
    const u32 slot = desc[kDSlot];
    const u32 bit = 1u << (slot & 31);
    Resource* own = node->resources[BelowBitCount(node->resource_mask, slot)];
    const u8* top = ReadAt<const u8*>(reinterpret_cast<const u8*>(own->data), kDataBounds) +
                    static_cast<u32>(ReadAt<u32>(type, kTypeTotal) - 4);
    f32 hi = static_cast<f32>(ReadAt<u16>(top, 0)) / 65535.0f;
    f32 lo = static_cast<f32>(ReadAt<u16>(top, 2)) / 65535.0f;
    for (Node* child : node->children) {
        if (!child || !(child->resource_mask & bit)) continue;
        const Resource* r = child->resources[BelowBitCount(child->resource_mask, slot)];
        if (!r) continue;
        const f32 clo = static_cast<f32>(r->height_lo) / 16384.0f;
        const f32 chi = static_cast<f32>(r->height_hi) / 16384.0f;
        lo = clo < lo ? clo : lo;
        hi = chi > hi ? chi : hi;
    }
    const u32 packed = (static_cast<u32>(Q14Low(lo)) & 0xffffu) | (static_cast<u32>(Q14High(hi)) << 16);
    nn::util::CopyMemory(&own->height_lo, &packed, 4);
    if (ReadAt<u64>(x3, 0x10) == 0) return;
    if (Residency::IsResident(ReadAt<u64>(x3, 0) + ReadAt<u64>(ReadAt<const u8*>(x3, 0x18), 8)) & 1) return;
    u8 block[0x20] = {};
    WriteAt<u64>(block, 0, ReadAt<u64>(x3, 0));
    WriteAt<u32>(block, 8, ReadAt<u32>(x3, 8));
    nn::util::CopyMemory(block + 0x10, x3 + 0x10, 0x10);
    HeightBounds::PostRangeJob(block);
}

// ---- View Mask ----

void ViewMaskCameraPlanes(MaskVolume& q, const MaskCamera& c, f32 far) {
    q.use_planes = 1;
    q.use_box = far < 0.0f ? 1 : 0;
    nn::util::CopyMemory(q.box_min, c.box_min, sizeof(q.box_min));
    nn::util::CopyMemory(q.box_max, c.box_max, sizeof(q.box_max));
    q.plane_count = 0;
    const f32 (*a)[4] = c.to_world;
    if (c.flags & static_cast<u8>(MaskCameraFlag::kPerspective)) {
        const f32 zero = 0.0f;
        const f32 sx = a[0][0] * zero + a[0][1] * zero;
        const f32 sy = a[1][0] * zero + a[1][1] * zero;
        const f32 sz = a[2][0] * zero + a[2][1] * zero;
        const f32 p0[3] = {
            a[0][3] + (a[0][2] * zero + sx),
            a[1][3] + (a[1][2] * zero + sy),
            a[2][3] + (a[2][2] * zero + sz),
        };
        const f32 n = c.near_distance;
        const f32 pn[3] = {
            a[0][3] + (sx - a[0][2] * n),
            a[1][3] + (sy - a[1][2] * n),
            a[2][3] + (sz - a[2][2] * n),
        };
        PutPlane(q, c, 0, p0);
        PutPlane(q, c, 1, p0);
        PutPlane(q, c, 2, pn);
        if (far != 0.0f) {
            const f32 f = far > 0.0f ? far : c.far_distance;
            const f32 pf[3] = {
                a[0][3] + (sx - a[0][2] * f),
                a[1][3] + (sy - a[1][2] * f),
                a[2][3] + (sz - a[2][2] * f),
            };
            PutPlane(q, c, 3, pf);
        }
        PutPlane(q, c, 4, p0);
        PutPlane(q, c, 5, p0);
        return;
    }
    const f32 (*t)[4] = c.frustum_terms;
    const f32 s1 = ((t[0][1] - t[0][0]) - t[0][2]) + t[0][3];
    const f32 s2 = (t[0][2] + (t[0][0] - t[0][1])) + t[0][3];
    const f32 s4 = ((t[1][1] - t[1][0]) - t[1][2]) + t[1][3];
    const f32 s7 = (t[1][2] + (t[1][0] - t[1][1])) + t[1][3];
    const f32 s6 = ((t[2][1] - t[2][0]) - t[2][2]) + t[2][3];
    const f32 s16 = far > 0.0f ? -far : ((t[2][2] + (t[2][0] - t[2][1])) + t[2][3]);
    f32 p[3];
    f32 p2[3];
    for (s32 k = 0; k < 3; k++) {
        p[k] = a[k][3] + (a[k][2] * s6 + (a[k][0] * s1 + s4 * a[k][1]));
        p2[k] = a[k][3] + (a[k][2] * s16 + (a[k][0] * s2 + s7 * a[k][1]));
    }
    PutPlane(q, c, 0, p);
    PutPlane(q, c, 1, p2);
    PutPlane(q, c, 2, p);
    if (far != 0.0f) {
        PutPlane(q, c, 3, p2);
        PutPlane(q, c, 4, p);
        PutPlane(q, c, 5, p2);
    } else {
        PutPlane(q, c, 4, p);
        PutPlane(q, c, 5, p2);
    }
}

u32 OccluderRectTest(const Occluder& o, const OccluderRect& rect, f32 near) {
    const u32 result = 1u & ~(o.flags >> 1);
    s32 L = static_cast<s8>(o.top_level);
    if (L >= 0) {
        for (;;) {
            const s32 s = L + 1;
            s32 r0 = rect.y0 >> s;
            const s32 r1 = rect.y1 >> s;
            if (r0 > r1) return result;
            const u32 li = static_cast<u32>(L) < o.level_count ? static_cast<u32>(L) : 0u;
            const s32 c0 = rect.x0 >> s;
            const s32 c1 = rect.x1 >> s;
            if (c0 > c1) return result;
            const OccluderLevel& lv = o.levels[li];
            const s32 stride = lv.row_stride;
            s32 start = r0 * stride + c0 + lv.first_cell;
            const s32 cols = c1 - c0 + 1;
            bool nextLevel = false;
            for (;;) {
                s32 idx = start;
                for (s32 k = cols; k != 0; k--, idx++) {
                    const u32 ci = static_cast<u32>(idx) < o.pyramid_cell_count ? static_cast<u32>(idx) : 0u;
                    const OccluderPyramidCell& cell = o.pyramid_cells[static_cast<s32>(ci)];
                    if (near < cell.far_depth) return 0;
                    if ((cell.undecided & 3) != 0 || !(cell.near_depth < near)) {
                        nextLevel = true;
                        break;
                    }
                }
                if (nextLevel) break;
                start += stride;
                const bool last = r0 == r1;
                r0++;
                if (last) return result;
            }
            const bool more = L > 0;
            L--;
            if (!more) break;
        }
    }
    if (rect.y0 > rect.y1 || rect.x0 > rect.x1) return result;
    const s64 stride = o.depth_row_stride;
    const OccluderDepthCell* rowp = o.depth_cells + stride * static_cast<s64>(rect.y0) + static_cast<s64>(rect.x0);
    u32 bits = 0;
    for (s32 row = rect.y0;;) {
        const OccluderDepthCell* p = rowp;
        for (s32 k = rect.x1 - rect.x0 + 1; k != 0; k--, p++) {
            if (near < p->far_depth) return 0;
            bits |= p->bits;
        }
        row++;
        rowp += stride;
        if (rect.y1 + 1 == row) break;
    }
    return result | ((bits & 3u) << 1);
}

u32 OccluderBoxTest(const MaskOccluder& o, const f32 centre[3], const f32 e[3], f32 near) {
    static constexpr s32 kSigns[8][3] = {
        {-1, -1, -1}, {-1, -1, 1}, {1, -1, -1}, {1, -1, 1},
        {-1, 1, -1},  {-1, 1, 1},  {1, 1, -1},  {1, 1, 1},
    };
    f32 corners[8][3];
    for (s32 k = 0; k < 8; k++) {
        for (s32 r = 0; r < 3; r++) {
            const f32* R = o.to_view[r];
            const f32 y = e[1] * R[1];
            const f32 base = kSigns[k][0] > 0 ? y : -y;
            const f32 t = (kSigns[k][1] > 0 ? R[0] : -R[0]) * e[0] + base;
            const f32 u = (kSigns[k][2] > 0 ? R[2] : -R[2]) * e[2] + t;
            corners[k][r] = u + centre[r];
        }
    }
    OccluderRect rect;
    o.grid->ProjectPoints(rect, corners, 8);
    return OccluderRectTest(*o.grid, rect, near);
}

void ViewMaskBuild(u64* mask, const ViewMaskArgs& a) {
    nn::util::FillMemory(mask, 0, (a.mask_records * 2u + 7u) >> 3);
    const f32 fltMax = __builtin_bit_cast(f32, 0x7f7fffffu);
    MaskVolume q;
    for (MaskPlane& pl : q.planes) pl = {{1.0f, 0.0f, 0.0f}, 0.0f};
    for (s32 k = 0; k < 3; k++) {
        q.box_min[k] = fltMax;
        q.box_max[k] = -fltMax;
    }
    const u32 ci = a.cascade_pass ? a.camera_index : 0u;
    bool cascadePlanes = false;
    if (ci - 5u <= 3u) {
        const CascadeSystem& g = *a.cascades;
        const CascadeSettings& x = *g.settings;
        cascadePlanes = x.enabled_a40 == 1 && x.enabled_4e0 == 1 && !(x.flags_19f8 & 1) &&
                        (g.view_mask & (1u << (a.tera_view & 31u))) != 0;
        if (cascadePlanes) {
            const u8 c = static_cast<u8>(ci - 5u);
            q.cascade = static_cast<s8>(c);
            const CascadeView& v = g.views[static_cast<s32>(a.tera_view < g.view_count ? a.tera_view : 0u)];
            const Cascade& cs = CascadeAt(v, c);
            const u32 n = static_cast<u32>(cs.plane_count);
            if (n > 12u) {
                q.use_planes = 0;
                q.use_box = 0;
                q.cascade_view = &v;
            } else {
                q.plane_count = static_cast<u8>(n);
                q.use_planes = 1;
                q.use_box = 0;
                nn::util::CopyMemory(q.planes, cs.planes, n * sizeof(MaskPlane));
            }
        }
    }
    if (!cascadePlanes) ViewMaskCameraPlanes(q, *a.camera, a.far_override);

    f32 lo = 0.0f;
    f32 hi = 0.0f;
    const DeformableList* list = a.deformables;
    if (list->count != 0) {
        for (const ListNode* n = list->head.next; n != &list->head; n = n->next) {
            const auto* d = reinterpret_cast<const Deformable*>(reinterpret_cast<const u8*>(n) - list->node_offset);
            const u32 need = static_cast<u32>(DeformableFlag::kActive) |
                             static_cast<u32>(DeformableFlag::kAffectsGround);
            if ((d->flags & need) != need) continue;
            if (d->group != a.deformable_group) continue;
            lo = d->height_lo < lo ? d->height_lo : lo;
            hi = d->height_hi > hi ? d->height_hi : hi;
        }
    }

    mask[0] |= 3u;
    const s64 count = a.record_count;
    if (count == 0) return;
    for (s64 i = count - 1; i != -1; i--) {
        const Record* r = a.records[i];
        const u32 parent = r->parent_index;
        if (!((mask[parent >> 5] >> ((parent & 31u) * 2u)) & 1u)) continue;
        const f32 h = r->size * 0.5f;
        const f32 rlo[3] = {r->centre[0] - h, r->height_min + lo, r->centre[1] - h};
        const f32 rhi[3] = {h + r->centre[0], r->height_max + hi, h + r->centre[1]};
        if (q.use_planes == 1) {
            if (q.use_box == 1) {
                const bool overlap = rlo[0] <= q.box_max[0] && q.box_min[0] <= rhi[0] && rlo[1] <= q.box_max[1] &&
                                     q.box_min[1] <= rhi[1] && rlo[2] <= q.box_max[2] && q.box_min[2] <= rhi[2];
                if (!overlap) continue;
            }
            bool outside = false;
            for (u32 k = 0; k < q.plane_count; k++) {
                if (BoxPlaneDot(q.planes[k], rlo, rhi) > q.planes[k].distance) {
                    outside = true;
                    break;
                }
            }
            if (outside) continue;
        } else {
            const Cascade& cs = CascadeAt(*q.cascade_view, static_cast<u32>(static_cast<s32>(q.cascade)));
            const s32 n = cs.plane_count;
            bool outside = false;
            for (s32 k = 0; k < n; k++) {
                const MaskPlane& pl = cs.planes[k < 0x18 ? k : 0];
                if (BoxPlaneDot(pl, rlo, rhi) > pl.distance) {
                    outside = true;
                    break;
                }
            }
            if (outside) continue;
        }
        if (a.occluder != nullptr) {
            const MaskOccluder& mo = *a.occluder;
            const f32 (*m)[4] = mo.to_view;
            const f32 x = r->centre[0];
            const f32 z = r->centre[1];
            const f32 cy = (rhi[1] + rlo[1]) * 0.5f;
            const f32 hy = (rhi[1] - rlo[1]) * 0.5f;
            const f32 depth = m[2][2] * z + (m[2][1] * cy + (m[2][0] * x + m[2][3]));
            const f32 rad = (nn::util::Abs(m[2][1] * hy) + nn::util::Abs(m[2][0] * h)) + nn::util::Abs(m[2][2] * h);
            const f32 near = -(depth + rad);
            if (!(mo.grid->skip_depth > near)) {
                const f32 vx = m[0][2] * z + (m[0][1] * cy + (m[0][0] * x + m[0][3]));
                const f32 vy = m[1][2] * z + (m[1][1] * cy + (m[1][0] * x + m[1][3]));
                u32 res;
                if (mo.box_corners == 1) {
                    const f32 c3[3] = {vx, vy, depth};
                    const f32 e3[3] = {h, hy, h};
                    res = OccluderBoxTest(mo, c3, e3, near);
                } else {
                    res = InlineBoxTest(mo, vx, vy, depth, rad, h, hy, near);
                }
                if ((res & 7u) == 1u) continue;
            }
        }
        const u32 index = r->index;
        if (index > 0x7ffu) continue;
        mask[index >> 5] |= 1ull << ((index & 31u) * 2u);
    }
}

// ---- View Ranges ----

void LodRatios(f32 out[32], f32 m, f32 h) {
    f32 end[16];
    end[0] = 1.0f;
    end[1] = h;
    for (s32 k = 2; k < 16; k++) end[k] = h * end[k - 1];
    out[0x78 / 4] = 0.0f;
    out[1] = 1.0f;
    out[0x7c / 4] = end[15];
    f32 start = end[14] * m + 0.0f;
    out[28] = start;
    out[29] = end[14];
    for (s32 k = 13; k >= 1; k--) {
        start = (end[k] - start) * m + start;
        out[2 * k] = start;
        out[2 * k + 1] = end[k];
    }
    out[0] = (1.0f - start) * m + start;
}

void LodRangesScale(f32* r, const f32 ratios[32], f32 f) {
    const f32 s = f * r[0];
    for (s32 i = 0; i < 32; i++) r[2 + i] = s * ratios[i];
}

void ViewRangesUpdate(u8* view, u32 arg) {
    if (!(arg & 1)) {
        WriteAt<u16>(view, kViewFlags, static_cast<u16>(ReadAt<u16>(view, kViewFlags) | 0x10));
        return;
    }
    f32 ratios[32];
    LodRatios(ratios, ReadAt<f32>(view, kViewSplit), 0.5f);
    LodRangesScale(reinterpret_cast<f32*>(view + kViewRanges), ratios, 1.0f);
    RangesTail(view, ratios);
}

void ViewSetSize(u8* view, u8* drawer, f32 size) {
    const f32 w = ReadAt<f32>(drawer, 0x20) * ReadAt<f32>(drawer, 0x24);
    const f32 base = w + w;
    WriteAt<f32>(view, kViewRanges, base);
    const s32 count = ReadAt<s32>(view, kViewStageCount);
    if (size > 0.0f) {
        WriteAt<f32>(view, kViewRanges + 4, size);
        if (count != 0) {
            const u64 n = StageIterations(view);
            void* const* st = Stages(view);
            for (u64 i = 0; i != n; i++) {
                f32* r = GroundStage::GetStageRanges(st[i]);
                r[0] = base;
                r[1] = size;
            }
        }
    } else if (count != 0) {
        const u64 n = StageIterations(view);
        void* const* st = Stages(view);
        for (u64 i = 0; i != n; i++) GroundStage::GetStageRanges(st[i])[0] = base;
    }
    f32 ratios[32];
    LodRatios(ratios, ReadAt<f32>(view, kViewSplit), 0.5f);
    LodRangesScale(reinterpret_cast<f32*>(view + kViewRanges), ratios, 1.0f);
    RangesTail(view, ratios);
}

// ---- Precull ----

void DrawablePrecull(Drawable* d, const PrecullArgs& a) {
    MaskCache& cache = d->cache;
    const u32 count = cache.count;
    if (a.camera == nullptr) {
        for (u32 i = 0; i < count; ++i) cache.entries[i].key = kReleased;
        return;
    }
    MaskCacheEntry* entry = nullptr;
    for (u32 i = 0; i < count; ++i) {
        if (cache.entries[i].key == kReleased) {
            entry = &cache.entries[i];
            break;
        }
    }
    if (entry == nullptr) return;

    const Drawer* s = d->drawer;
    const u32 view = a.drawer_view < s->view_count ? a.drawer_view : 0u;
    const DrawViewEntry& ve = s->views[static_cast<s32>(view)];
    const DrawView* tv = ve.view;
    void* stage = nullptr;
    for (s32 i = 0; i < tv->stage_count; ++i) {
        void* st = tv->stages[i];
        u32 type;
        nn::util::CopyMemory(&type, static_cast<const u8*>(st) + 0x10, 4);
        if (type == kGroundStageType) {
            stage = st;
            break;
        }
    }
    if (stage == nullptr) return;

    u64 castFn;
    nn::util::CopyMemory(&castFn, *static_cast<u8* const*>(stage), 8);
    GroundStage* g = nullptr;
    if (a.ground_stage_cast_fn == 0 || castFn != a.ground_stage_cast_fn) {
        g = GroundStage::CastFrom(stage);
        if (g == nullptr) return;
    } else {
        g = static_cast<GroundStage*>(stage);
    }

    const MaskOccluder* occluder = nullptr;
    if (a.camera_index == 0) {
        nn::util::CopyMemory(&occluder, reinterpret_cast<const u8*>(&s->views[static_cast<s32>(view)]) + 0xd0, 8);
    }

    entry->key = (a.tera_view << 8) | (a.drawer_view << 16) | a.camera_index;
    entry->stamp = *a.stamp;
    ViewMaskArgs m;
    m.deformables = reinterpret_cast<const DeformableList*>(s);
    m.tera_view = a.tera_view;
    m.camera_index = a.camera_index;
    m.camera = a.camera;
    m.occluder = occluder;
    m.record_count = g->record_count;
    m.records = g->records;
    m.mask_records = static_cast<u32>(g->record_count);
    m.far_override = kNoFarOverride;
    m.cascade_pass = a.camera_index - kCascadeFirst < kCascadeCount;
    m.deformable_group = 0;
    m.cascades = a.cascades;
    ViewMaskBuild(entry->mask, m);
}

void ScenePrecull(PrecullScene* scene, const PrecullArgs& a) {
    DrawableLink* const end = &scene->head;
    const s64 offset = scene->link_offset;
    for (DrawableLink* link = end->next; link != end; link = link->next) {
        auto* d = reinterpret_cast<Drawable*>(reinterpret_cast<u8*>(link) - offset);
        if (a.drawable_precull_fn != 0 && d->vtable[0x38 / 8] == a.drawable_precull_fn) {
            DrawablePrecull(d, a);
        } else {
            d->PrecullVirtual(a);
        }
    }
}

}  // namespace tera
