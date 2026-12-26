#include "agl/agl_GameLayer.h"
#include "agl/agl_GPUMemBlock.h"
#include "nn/util/util_Math.h"
#include "nn/util/util_MinMax.h"
#include "tera/tera_GroundDraw.h"
#include "tera/tera_Height.h"
#include "tera/tera_System.h"

#include <bit>

#include "nn/util/util_Arithmetic.h"
#include "nn/util/util_Memory.h"
#include "nn/util/util_BitUtil.h"

namespace tera {
namespace {

// A float to s32, saturated: projected coordinates of boxes near the camera plane leave the s32 range.
s32 ClampToS32(f32 x) {
    if (!(x > -2147483648.0f)) return x != x ? 0 : static_cast<s32>(0x80000000u);
    if (x >= 2147483648.0f) return 0x7fffffff;
    return static_cast<s32>(x);
}

// The resources of a node are packed: a slot's resource is at the count of the mask's bits below it.
u32 ResourceIndex(u32 mask, u32 slot) {
    return static_cast<u32>(std::popcount(mask & ~(0xffffffffu << (slot & 31u))));
}

// ---- Height Sample Helpers ----

constexpr f32 kBoundsScale = 65535.0f;
constexpr u32 kTexelInfoFloat = 1;

void SplitAxis(f32 c, f32 n, bool clamp, s32* cell, f32* frac) {
    if (c < 0.0f) {
        c = (c < -n || clamp) ? 0.0f : c + n;
    } else if (c + 1.0f > n) {
        if (clamp || c > n + n) {
            c = n - 1.0f;
        } else {
            c = c - n;
        }
    }
    const f32 whole = nn::util::math::floor(c);
    *cell = static_cast<s32>(whole);
    *frac = c - whole;
}

// The texel offset bias of a single-layer image: none; else the first level's size back.
u32 TexelBias(const CpuImage& image) {
    return image.layer_count == 0 ? 0u - image.levels[0].size : 0u;
}

Cell LevelCell(const HeightBoundsLevel& level, f32 u, f32 v) {
    const f32 su = (u + level.offset_x) * static_cast<f32>(level.scale_x);
    const f32 sv = (v + level.offset_z) * static_cast<f32>(level.scale_z);
    Cell c;
    CellSplit(&c, true, su, sv, static_cast<f32>(level.dim_x), static_cast<f32>(level.dim_z));
    return c;
}

s32 ClampLow(s32 c, u32 dim) {
    return nn::util::Clamp(c, 0, static_cast<s32>(dim - 1u));
}

s32 ClampNext(s32 c, u32 dim) {
    if (c < -1) return 0;
    return nn::util::Min(c + 1, static_cast<s32>(dim - 1u));
}

template <typename T>
T TexelAt(const HeightBoundsLevel& level, u32 offset) {
    T value;
    nn::util::CopyMemory(&value, level.texels + offset, sizeof(T));
    return value;
}

f32 ViewHeight(const ViewParams* view, f32 t) {
    return nn::util::math::fma(view->height_hi - view->height_lo, t, view->height_lo);
}

// ---- Height Bounds Helpers ----

constexpr u32 kFormatR32Float = 0x14;
constexpr u32 kFormatBounds = 0x15;
constexpr u32 kMaxLevels = 15;

u8 LayerCount(const Descriptor* desc) {
    return static_cast<u8>(((desc->flags >> 12) & 7u) + 1u);
}

s16 HeightToQ14Floor(f32 v) {
    return static_cast<s16>(nn::util::Clamp(nn::util::math::floor(v * 16384.0f), -32768.0f, 32767.0f));
}

s16 HeightToQ14Ceil(f32 v) {
    return static_cast<s16>(nn::util::Clamp(nn::util::math::ceil(v * 16384.0f), -32768.0f, 32767.0f));
}

// (a NaN gives 0, as the engine's conversion does)
u16 UnitToU16(f32 v) {
    if (!(v > 0.0f)) return 0;
    return static_cast<u16>((v > 1.0f ? 1.0f : v) * 65535.0f);
}

// ---- View Mask Helpers ----

f32 CameraPlaneDistance(const MaskPlane& pl, const f32 p[3]) {
    return nn::util::math::fma(p[2], pl.normal[2], nn::util::math::fma(p[0], pl.normal[0], p[1] * pl.normal[1]));
}

void PutPlane(MaskVolume& q, const MaskCamera& c, s32 from, const f32 p[3]) {
    MaskPlane& pl = q.planes[q.plane_count];
    pl = c.planes[from];
    pl.distance = CameraPlaneDistance(pl, p);
    q.plane_count++;
}

f32 BoxPlaneDot(const MaskPlane& pl, const f32 lo[3], const f32 hi[3]) {
    const f32 px = pl.normal[0] > 0.0f ? lo[0] : hi[0];
    const f32 py = pl.normal[1] > 0.0f ? lo[1] : hi[1];
    const f32 pz = pl.normal[2] > 0.0f ? lo[2] : hi[2];
    return nn::util::math::fma(pz, pl.normal[2], nn::util::math::fma(py, pl.normal[1], px * pl.normal[0]));
}

const Cascade& CascadeAt(const CascadeView& v, u32 c) {
    return v.cascades[static_cast<u32>(v.cascades.size()) > c ? static_cast<s32>(c) : 0];
}

/// 1 / x to 8 bits, as the console's processor estimates it (the engine does not refine it here)
f32 EstimateReciprocal(f32 x) {
    const u32 bits = std::bit_cast<u32>(x);
    const u32 exponent = (bits >> 23) & 0xffu;
    if (exponent == 0 || exponent > 252) return 1.0f / x;
    const u32 scaled = (0x100u | ((bits >> 15) & 0xffu)) * 2u + 1u;
    const u32 estimate = ((1u << 19) / scaled + 1u) / 2u;
    return std::bit_cast<f32>((bits & 0x80000000u) | ((253u - exponent) << 23) | ((estimate & 0xffu) << 15));
}

u32 InlineBoxTest(const gsys::GridOccluder& o, f32 vx, f32 vy, f32 depth, f32 r, f32 h, f32 hy, f32 near) {
    const auto& m = o.current.view.m;
    const f32 t = -depth - r;
    const f32 nearest = o.currentProj.nearZ > t ? o.currentProj.nearZ : t;
    const f32 rx = nn::util::Abs(m[0][0] * h) + nn::util::Abs(m[0][1] * hy) + nn::util::Abs(m[0][2] * h);
    const f32 ry = nn::util::Abs(m[1][0] * h) + nn::util::Abs(m[1][1] * hy) + nn::util::Abs(m[1][2] * h);
    const f32 farScale = EstimateReciprocal(r - depth);
    const f32 nearScale = EstimateReciprocal(nearest);
    const f32 xmin = nn::util::Min(farScale * (vx - rx), nearScale * (vx - rx));
    const f32 ymin = nn::util::Min(farScale * (vy - ry), nearScale * (vy - ry));
    const f32 ymax = nn::util::Max(farScale * (vy + ry), nearScale * (vy + ry));
    const f32 xmax = nn::util::Max(farScale * (vx + rx), nearScale * (vx + rx));
    const s32 x0 = ClampToS32(nn::util::math::fma(xmin, o.currentProj.scaleX, o.currentProj.offsetX));
    const s32 y0 = ClampToS32(nn::util::math::fma(ymin, o.currentProj.scaleY, o.currentProj.offsetY));
    const s32 x1 = ClampToS32(nn::util::math::fma(xmax, o.currentProj.scaleX, o.currentProj.offsetX));
    const s32 y1 = ClampToS32(nn::util::math::fma(ymax, o.currentProj.scaleY, o.currentProj.offsetY));
    const s32 w = o.currentProj.nxMinus1;
    const s32 h1 = o.currentProj.nyMinus1;
    // (rows count down from the top; the subtractions wrap as the engine's do)
    const s32 rowTop = static_cast<s32>(static_cast<u32>(h1) - static_cast<u32>(y1));
    const s32 rowBottom = static_cast<s32>(static_cast<u32>(h1) - static_cast<u32>(y0));
    const gsys::OccluderRect rect{nn::util::Max(x0, 0), nn::util::Max(rowTop, 0), nn::util::Min(x1, w), nn::util::Min(rowBottom, h1)};
    return gsys::TestOccluderRect(o, rect, near);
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
    const CpuImage& image = *args->sampler->image;
    const HeightBoundsLevel& level = image.levels[*args->bound_level];
    const Cell c = LevelCell(level, u, v);
    const s32 y = ClampLow(c.y, level.dim_z);
    const s32 x = ClampLow(c.x, level.dim_x);
    const u32 offset = (static_cast<u32>(y) * level.dim_x + static_cast<u32>(x)) * level.texel_stride + TexelBias(image);
    const HeightBoundsTexel texel = TexelAt<HeightBoundsTexel>(level, offset);
    const f32 top = static_cast<f32>(texel.hi) / kBoundsScale;
    const f32 bottom = static_cast<f32>(texel.lo) / kBoundsScale;
    const f32 t = *args->eye_t;
    return ViewHeight(args->view, t < bottom ? bottom : (t > top ? top : t));
}

f32 SampleHeightLevel(const CpuImage& image, u32 levelIndex, bool isFloat, f32 u, f32 v) {
    const HeightBoundsLevel& level = image.levels[levelIndex];
    const Cell c = LevelCell(level, u, v);
    const u32 bias = TexelBias(image);
    const s32 y0 = ClampLow(c.y, level.dim_z);
    const s32 x0 = ClampLow(c.x, level.dim_x);
    const s32 x1 = ClampNext(c.x, level.dim_x);
    const s32 y1 = ClampNext(c.y, level.dim_z);
    const u32 row0 = static_cast<u32>(y0) * level.dim_x;
    const u32 row1 = static_cast<u32>(y1) * level.dim_x;
    const auto texel = [&](u32 row, s32 x) {
        const u32 offset = (row + static_cast<u32>(x)) * level.texel_stride + bias;
        return isFloat ? TexelAt<f32>(level, offset) : static_cast<f32>(TexelAt<u16>(level, offset)) / kBoundsScale;
    };
    const f32 h00 = texel(row0, x0);
    const f32 h01 = texel(row0, x1);
    const f32 h10 = texel(row1, x0);
    const f32 h11 = texel(row1, x1);
    const f32 a = nn::util::math::fma(h01 - h00, c.fx, h00);
    const f32 b = nn::util::math::fma(h11 - h10, c.fx, h10);
    return nn::util::math::fma(b - a, c.fy, a);
}

f32 HeightSample(ViewParams* view, HeightSampler* sampler, f32 u, f32 v) {
    return ViewHeight(view, SampleHeightLevel(*sampler->image, 0, (sampler->texel_info & kTexelInfoFloat) != 0, u, v));
}

// ---- Height Bounds ----

void HeightBoundsLayout(HeightBoundsInfo* info, BoundsLayout* layout, const Descriptor* desc) {
    u32 n = desc->texels;
    layout->align = 4;
    layout->size = 0;
    u32 k = 0;
    u32 offset = 0;
    if (n >= 2) {
        bool more;
        do {
            info->level_offsets[k] = offset;
            k++;
            more = n >= 4;
            n >>= 1;
            offset = nn::util::AlignUp(layout->size + n * n * sizeof(HeightBoundsTexel), layout->align);
            layout->size = offset;
        } while (more);
        if (k - 1 > kMaxLevels - 2) return;
    }
    for (; k < kMaxLevels; k++) info->level_offsets[k] = offset;
}

u32 CpuImageHeader(CpuImage* image, const ResourceData* data, const Descriptor* desc) {
    const u32 format = BaseFormat(desc->format);
    const u32 n = desc->texels;
    const u32 border = desc->border;
    const u32 stride = TextureFormatEntry(format)->texel_bytes;
    const u32 dim = n + border * 2;
    image->level_count = 0;
    image->level_mask = 0;
    for (u32 k = 0; k < kMaxLevels; k++) {
        HeightBoundsLevel& level = image->levels[k];
        level.texels = nullptr;
        level.size = 0;
        level.format = 0;
        level.texel_stride = 0;
        level.dim_x = 0;
        level.dim_z = 0;
        level.scale_x = 0;
        level.scale_z = 0;
        level.offset_x = 0.0f;
        level.offset_z = 0.0f;
    }
    const u32 size = dim * stride * dim;
    HeightBoundsLevel& level = image->levels[0];
    level.scale_x = static_cast<u16>(n);
    level.scale_z = static_cast<u16>(n);
    level.format = static_cast<u16>(format);
    level.texels = data->height_texels;
    level.dim_x = static_cast<u16>(dim);
    level.dim_z = static_cast<u16>(dim);
    level.texel_stride = static_cast<u8>(stride);
    image->level_mask = 1;
    image->level_count = 1;
    level.size = size;
    level.offset_x = static_cast<f32>(border) / static_cast<f32>(n);
    level.offset_z = static_cast<f32>(border) / static_cast<f32>(n);
    image->layer_count = LayerCount(desc);
    return size;
}

void HeightBoundsHeader(const HeightBoundsInfo* info, CpuImage* image, const ResourceData* data, const Descriptor* desc) {
    CpuImageHeader(image, data, desc);
    u32 n = desc->texels;
    if (n < 2) return;
    for (u32 k = 0;; k++) {
        HeightBoundsLevel& level = image->levels[k + 1];
        level.format = kFormatBounds;
        level.texel_stride = sizeof(HeightBoundsTexel);
        level.texels = data->height_bounds + info->level_offsets[k];
        image->level_mask |= 1u << (k + 1);
        image->layer_count = LayerCount(desc);
        image->level_count = static_cast<u8>(nn::util::Max<u32>(k + 2, image->level_count));
        level.offset_x = 0.0f;
        level.offset_z = 0.0f;
        const bool more = n > 3;
        n >>= 1;
        level.dim_x = static_cast<u16>(n);
        level.dim_z = static_cast<u16>(n);
        level.scale_x = static_cast<u16>(n);
        level.scale_z = static_cast<u16>(n);
        level.size = n * n * sizeof(HeightBoundsTexel);
        if (!more) break;
    }
}

namespace {

// How a format's texel holds its first channel, which is the height
enum class HeightEncoding : u8 {
    kNone,   // (the heights are 0)
    kUnorm8,
    kSnorm8,
    kUnorm16,
    kSnorm16,
    kFloat16,
    kFloat32,
    kFloat11,
    kSrgb8,
    kHigh5Of16,
    kLow5Of16,
    kHigh4Of16,
    kLow10Of32,
};

struct HeightTexelFormat {
    HeightEncoding encoding;
    u8 size;   // a texel's bytes
};

HeightTexelFormat GetHeightTexelFormat(u32 format) {
    using enum HeightEncoding;
    switch (format) {
        case 0x01: return {kUnorm8, 1};
        case 0x03: return {kSnorm8, 1};
        case 0x05: return {kUnorm16, 2};
        case 0x07: return {kSnorm16, 2};
        case 0x09: return {kFloat16, 2};
        case 0x0a: return {kUnorm8, 2};
        case 0x0c: return {kSnorm8, 2};
        case 0x0e: case 0x11: return {kHigh5Of16, 2};
        case 0x0f: return {kLow5Of16, 2};
        case 0x10: return {kHigh4Of16, 2};
        case kFormatR32Float: return {kFloat32, 4};
        case 0x15: return {kUnorm16, 4};
        case 0x17: return {kSnorm16, 4};
        case 0x19: return {kFloat16, 4};
        case 0x1a: return {kFloat11, 4};
        case 0x1e: return {kUnorm8, 4};
        case 0x20: return {kSnorm8, 4};
        case 0x22: return {kSrgb8, 4};
        case 0x23: return {kLow10Of32, 4};
        case 0x27: return {kFloat32, 8};
        case 0x28: return {kUnorm16, 8};
        case 0x2a: return {kSnorm16, 8};
        case 0x2c: return {kFloat16, 8};
        case 0x2f: return {kFloat32, 16};
        default: return {kNone, 0};
    }
}

template <typename T>
T ReadTexel(const u8* texel) {
    T value;
    nn::util::CopyMemory(&value, texel, sizeof(T));
    return value;
}

// (the negative side has one step more)
f32 SnormToF32(s32 value, f32 steps) {
    return static_cast<f32>(value) / (value > 0 ? steps : steps + 1.0f);
}

// A small float of 5 exponent bits. The largest exponent is a number like the others. The smaller subnormals all give
// the same value (the engine adds their exponent without shifting it into place).
f32 SmallFloatToF32(u32 bits, s32 mantissaBits) {
    constexpr f32 kMinSubnormal = 1.0f / 32768.0f;
    const s32 exponent = static_cast<s32>(bits >> mantissaBits & 0x1fu);
    const u32 mantissa = bits & ((1u << mantissaBits) - 1u);
    if (exponent == 0) {
        if (mantissa == 0) return 0.0f;
        return nn::util::Max(nn::util::math::ldexp(static_cast<f32>(mantissa), -14 - mantissaBits), kMinSubnormal);
    }
    return nn::util::math::ldexp(static_cast<f32>(mantissa | 1u << mantissaBits), exponent - 15 - mantissaBits);
}

f32 ReadHeight(HeightEncoding encoding, const u8* texel) {
    switch (encoding) {
        case HeightEncoding::kUnorm8: return static_cast<f32>(*texel) / 255.0f;
        case HeightEncoding::kSnorm8: return SnormToF32(ReadTexel<s8>(texel), 127.0f);
        case HeightEncoding::kUnorm16: return static_cast<f32>(ReadTexel<u16>(texel)) / 65535.0f;
        case HeightEncoding::kSnorm16: return SnormToF32(ReadTexel<s16>(texel), 32767.0f);
        case HeightEncoding::kFloat16: {
            const u32 bits = ReadTexel<u16>(texel);
            const f32 magnitude = SmallFloatToF32(bits, 10);
            return (bits & 0x8000u) != 0 ? -magnitude : magnitude;
        }
        case HeightEncoding::kFloat32: return ReadTexel<f32>(texel);
        case HeightEncoding::kFloat11: return SmallFloatToF32(ReadTexel<u32>(texel) & 0x7ffu, 6);
        case HeightEncoding::kSrgb8: return nn::util::math::pow(static_cast<f32>(*texel) / 255.0f, 2.2f);
        case HeightEncoding::kHigh5Of16: return static_cast<f32>(ReadTexel<u16>(texel) >> 11) / 31.0f;
        case HeightEncoding::kLow5Of16: return static_cast<f32>(ReadTexel<u16>(texel) & 0x1fu) / 31.0f;
        case HeightEncoding::kHigh4Of16: return static_cast<f32>(ReadTexel<u16>(texel) >> 12) / 15.0f;
        case HeightEncoding::kLow10Of32: return static_cast<f32>(ReadTexel<u32>(texel) & 0x3ffu) / 1023.0f;
        default: return 0.0f;
    }
}

}  // namespace

u32 HeightBoundsBuild(const HeightBoundsInfo* info, u8* out, u32 size, const u8* texels, u32 cpuSize,
                      const Descriptor* desc) {
    const HeightTexelFormat format = GetHeightTexelFormat(BaseFormat(desc->format));
    const u32 n = desc->texels;
    if (n < 2) return 1;

    // Level 0: each texel the range of the 3 x 3 heights around it (the texture's texel 2x, 2y and its neighbours), row
    // by row, then the rows. (The engine's comparisons: with a NaN they give the second operand.)
    const auto max = [](f32 a, f32 b) { return a >= b ? a : b; };
    const auto min = [](f32 a, f32 b) { return a < b ? a : b; };
    const u32 border = desc->border;
    const u32 row = n + border * 2;
    u32 dim = n >> 1;
    auto height = [&](u32 x, u32 y) {
        return ReadHeight(format.encoding, texels + (y * row + x) * format.size);
    };
    HeightBoundsTexel* level = reinterpret_cast<HeightBoundsTexel*>(out + info->level_offsets[0]);
    for (u32 y = 0; y < dim; y++) {
        const u32 ty = border + y * 2;
        for (u32 x = 0; x < dim; x++) {
            const u32 tx = border + x * 2;
            f32 rowHi[3];
            f32 rowLo[3];
            for (u32 dy = 0; dy < 3; dy++) {
                const f32 h0 = height(tx, ty + dy);
                const f32 h1 = height(tx + 1, ty + dy);
                const f32 h2 = height(tx + 2, ty + dy);
                rowHi[dy] = max(max(h0, h1), h2);
                rowLo[dy] = min(min(h0, h1), h2);
            }
            const f32 hi = max(max(rowHi[0], rowHi[1]), rowHi[2]);
            const f32 lo = min(min(rowLo[0], rowLo[1]), rowLo[2]);
            level[x + y * dim].hi = UnitToU16(hi);
            level[x + y * dim].lo = UnitToU16(lo);
        }
    }

    // The next levels: each texel the range of the 2 x 2 texels of the level above.
    for (u32 k = 1; dim > 1; k++) {
        const HeightBoundsTexel* src = level;
        const u32 srcDim = dim;
        dim >>= 1;
        level = reinterpret_cast<HeightBoundsTexel*>(out + info->level_offsets[k]);
        for (u32 y = 0; y < dim; y++) {
            for (u32 x = 0; x < dim; x++) {
                const HeightBoundsTexel& a = src[(y * 2) * srcDim + x * 2];
                const HeightBoundsTexel& b = src[(y * 2) * srcDim + x * 2 + 1];
                const HeightBoundsTexel& c = src[(y * 2 + 1) * srcDim + x * 2];
                const HeightBoundsTexel& d = src[(y * 2 + 1) * srcDim + x * 2 + 1];
                level[x + y * dim].hi = nn::util::Max(nn::util::Max(a.hi, b.hi), nn::util::Max(c.hi, d.hi));
                level[x + y * dim].lo = nn::util::Min(nn::util::Min(a.lo, b.lo), nn::util::Min(c.lo, d.lo));
            }
        }
    }
    return 1;
}

u32 HeightRangeFromRecord(const HeightBoundsInfo*, Resource* res, const HeightRangeRecord* record) {
    res->height_lo = HeightToQ14Floor(record->height_min);
    res->height_hi = HeightToQ14Ceil(record->height_max);
    return 1;
}

void HeightRangeMerge(const HeightBoundsInfo* info, Node* node, const Descriptor* desc,
                      const agl::GPUMemAddress* pMemory) {
    const u32 slot = desc->slot;
    const u32 bit = 1u << (slot & 31u);
    Resource* own = node->resources[ResourceIndex(node->resource_mask, slot)];
    // (the last bounds level: one texel, at the end of the bounds data)
    HeightBoundsTexel top;
    nn::util::CopyMemory(&top, own->data->height_bounds + info->level_offsets[kMaxLevels - 1] - sizeof(top), sizeof(top));
    f32 hi = static_cast<f32>(top.hi) / 65535.0f;
    f32 lo = static_cast<f32>(top.lo) / 65535.0f;
    for (Node* child : node->children) {
        if (!child || !(child->resource_mask & bit)) continue;
        const Resource* r = child->resources[ResourceIndex(child->resource_mask, slot)];
        if (!r) continue;
        lo = nn::util::Min(static_cast<f32>(r->height_lo) / 16384.0f, lo);
        hi = nn::util::Max(static_cast<f32>(r->height_hi) / 16384.0f, hi);
    }
    own->height_lo = HeightToQ14Floor(lo);
    own->height_hi = HeightToQ14Ceil(hi);
    if (pMemory->pPool == nullptr) return;
    if (s_pSystem->streams->FreeMemory(pMemory->offset + reinterpret_cast<u64>(pMemory->pBlock->GetMemory()))) return;
    agl::GPUMemAddress released(*pMemory);
    agl::ReleaseGpuMemory(&released);
}

// ---- View Mask ----

void ViewMaskCameraPlanes(MaskVolume& q, const MaskCamera& c, f32 far) {
    q.use_planes = 1;
    q.use_box = far < 0.0f ? 1 : 0;
    q.bounds = c.bounds;
    q.plane_count = 0;
    const f32 (*a)[4] = c.to_world;
    if (c.flags & static_cast<u8>(MaskCameraFlag::kPerspective)) {
        // The side planes through the eye, the near and far planes through the points on the view axis (the view
        // points through the whole matrix: an infinite or NaN entry gives NaN distances, as in the engine).
        const auto toWorld = [a](f32 out[3], f32 z) {
            for (s32 k = 0; k < 3; k++) out[k] = a[k][3] + nn::util::math::fma(a[k][2], z, nn::util::math::fma(a[k][0], 0.0f, a[k][1] * 0.0f));
        };
        f32 eye[3];
        toWorld(eye, 0.0f);
        f32 pn[3];
        toWorld(pn, -c.near_distance);
        PutPlane(q, c, 0, eye);
        PutPlane(q, c, 1, eye);
        PutPlane(q, c, 2, pn);
        if (far != 0.0f) {
            const f32 f = far > 0.0f ? far : c.far_distance;
            f32 pf[3];
            toWorld(pf, -f);
            PutPlane(q, c, 3, pf);
        }
        PutPlane(q, c, 4, eye);
        PutPlane(q, c, 5, eye);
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
        p[k] = a[k][3] + nn::util::math::fma(a[k][2], s6, nn::util::math::fma(a[k][0], s1, a[k][1] * s4));
        p2[k] = a[k][3] + nn::util::math::fma(a[k][2], s16, nn::util::math::fma(a[k][0], s2, a[k][1] * s7));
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

u32 OccluderBoxTest(const gsys::GridOccluder& o, const f32 centre[3], const f32 e[3], f32 near) {
    static constexpr s32 kSigns[8][3] = {
        {-1, -1, -1}, {-1, -1, 1}, {1, -1, -1}, {1, -1, 1},
        {-1, 1, -1},  {-1, 1, 1},  {1, 1, -1},  {1, 1, 1},
    };
    nn::util::Float3 corners[8];
    for (s32 k = 0; k < 8; k++) {
        f32 p[3] = {};
        for (s32 r = 0; r < 3; r++) {
            const f32* R = o.current.view.m[r];
            p[r] = kSigns[k][0] * R[1] * e[1] + kSigns[k][1] * R[0] * e[0] + kSigns[k][2] * R[2] * e[2] + centre[r];
        }
        corners[k] = {p[0], p[1], p[2]};
    }
    gsys::OccluderRect rect;
    gsys::CalcOccluderRectPoints(o.currentProj, rect, corners, 8);
    return gsys::TestOccluderRect(o, rect, near);
}

void ViewMaskBuild(u64* mask, const ViewMaskArgs& a) {
    nn::util::FillMemory(mask, 0, (a.mask_records * 2u + 7u) >> 3);
    MaskVolume q;
    for (MaskPlane& pl : q.planes) pl = {{1.0f, 0.0f, 0.0f}, 0.0f};
    q.bounds.SetUndef();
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
            const CascadeView& v = g.views[a.tera_view < static_cast<u32>(g.views.size()) ? static_cast<s32>(a.tera_view) : 0];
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
                for (u32 k = 0; k < n; k++) q.planes[k] = cs.planes[k];
            }
        }
    }
    if (!cascadePlanes) ViewMaskCameraPlanes(q, *a.camera, a.far_override);

    f32 lo = 0.0f;
    f32 hi = 0.0f;
    const DeformableList* list = a.deformables;
    if (list->size() != 0) {
        constexpr DeformableFlag need = DeformableFlag::kActive | DeformableFlag::kAffectsGround;
        for (const Deformable* d : *list) {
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
        const f32 rlo[3] = {r->centre.x - h, r->height_min + lo, r->centre.y - h};
        const f32 rhi[3] = {h + r->centre.x, r->height_max + hi, h + r->centre.y};
        if (q.use_planes == 1) {
            if (q.use_box == 1) {
                const sead::BoundBox3f& b = q.bounds;
                const bool overlap = rlo[0] <= b.max.x && b.min.x <= rhi[0] && rlo[1] <= b.max.y && b.min.y <= rhi[1] &&
                                     rlo[2] <= b.max.z && b.min.z <= rhi[2];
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
            const gsys::GridOccluder& mo = *a.occluder;
            const auto& m = mo.current.view.m;
            const f32 x = r->centre.x;
            const f32 z = r->centre.y;
            const f32 cy = (rhi[1] + rlo[1]) * 0.5f;
            const f32 hy = (rhi[1] - rlo[1]) * 0.5f;
            const f32 depth = nn::util::math::fma(m[2][2], z, nn::util::math::fma(m[2][1], cy, nn::util::math::fma(m[2][0], x, m[2][3])));
            const f32 rad = nn::util::Abs(m[2][0] * h) + nn::util::Abs(m[2][1] * hy) + nn::util::Abs(m[2][2] * h);
            const f32 near = -(depth + rad);
            if (!(mo.minDepth > near)) {
                const f32 vx = nn::util::math::fma(m[0][2], z, nn::util::math::fma(m[0][1], cy, nn::util::math::fma(m[0][0], x, m[0][3])));
                const f32 vy = nn::util::math::fma(m[1][2], z, nn::util::math::fma(m[1][1], cy, nn::util::math::fma(m[1][0], x, m[1][3])));
                u32 res;
                if (mo.cornerPoints == 1) {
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

// ---- Precull ----

void Drawable::Precull(u32 drawerView, u32 teraView, u32 cameraIndex, const u32* pStamp, const MaskCamera* pCamera) {
    if (pCamera == nullptr) {
        // (both walks only skip a count of 0, as the engine's: a negative count runs on past the array)
        for (MaskCacheEntry& e : cache.entries) e.key = kReleased;
        return;
    }
    MaskCacheEntry* entry = nullptr;
    for (MaskCacheEntry& e : cache.entries) {
        if (e.key == kReleased) {
            entry = &e;
            break;
        }
    }
    if (entry == nullptr) return;

    const Scene* s = drawer;
    const u32 view = drawerView < static_cast<u32>(s->views.size()) ? drawerView : 0u;
    const DrawViewEntry& ve = s->views[static_cast<s32>(view)];
    void* stage = nullptr;
    for (s32 i = 0; i < ve.view->stages.size(); i++) {   // (a count below 1 finds no stage)
        void* st = ve.view->stages[i];
        if (static_cast<const StageHeader*>(st)->type == kGroundStageType) {
            stage = st;
            break;
        }
    }
    if (stage == nullptr) return;
    GroundStage* g = GroundStage::CastFrom(stage);
    if (g == nullptr) return;

    const gsys::GridOccluder* occluder = cameraIndex == 0 ? ve.occluder : nullptr;

    entry->key = (teraView << 8) | (drawerView << 16) | cameraIndex;
    entry->stamp = *pStamp;
    ViewMaskArgs m;
    m.deformables = &s->deformables;
    m.tera_view = teraView;
    m.camera_index = cameraIndex;
    m.camera = pCamera;
    m.occluder = occluder;
    m.record_count = g->records.size();
    m.records = g->records.data();
    m.mask_records = static_cast<u32>(g->records.size());
    m.far_override = kNoFarOverride;
    m.cascade_pass = cameraIndex - kCascadeFirst < kCascadeCount;
    m.deformable_group = 0;
    m.cascades = m.cascade_pass ? s_pSystem->graphics->cascades : nullptr;
    ViewMaskBuild(entry->mask, m);
}

void Scene::Precull(u32 drawerView, u32 teraView, u32 cameraIndex, const u32* pStamp, const MaskCamera* pCamera) {
    // (called directly: the drawables have one class, and its table is the only one with a precull)
    for (Drawable* d : drawables) d->Precull(drawerView, teraView, cameraIndex, pStamp, pCamera);
}

// ---- The ground stage as the game holds it ----

LodRanges* GroundStage::GetStageRanges(void* stage) {
    return &static_cast<GroundStage*>(stage)->lod_ranges;
}
GroundStage* GroundStage::CastFrom(void* stage) { return static_cast<GroundStage*>(stage); }

}  // namespace tera
