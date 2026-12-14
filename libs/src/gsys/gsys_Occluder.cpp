#include "gsys/gsys_Occluder.h"
#include "agl/agl_OcclusionDepth.h"
#include "nn/util/util_MinMax.h"

#include <cfloat>
#include <limits>

#include "nn/util/util_Arithmetic.h"
#include "nn/util/util_BitUtil.h"
#include "nn/util/util_Math.h"
#include "nn/util/util_Matrix.h"
#include "nn/util/util_Memory.h"

namespace gsys {

namespace {

constexpr f32 kNormalEpsilon = 9.094947e-14f;
constexpr f32 kInfiniteLengthScale = 3.1298223e-20f;
constexpr f32 kFarFactor = 0.999f;
constexpr usize kFrustumCopyBegin = 0x08u;
constexpr usize kFrustumCopyEnd = 0x26au;

inline f32 MinGt(f32 a, f32 b) { return a > b ? b : a; }
inline f32 MaxMi(f32 a, f32 b) { return a < b ? b : a; }

inline s32 SafeDiv(s32 a, s32 b) {
    if (b == 0) return 0;
    if (b == -1) return static_cast<s32>(0u - static_cast<u32>(a));
    return a / b;
}

inline s32 TruncateToS32(f32 x) {
    if (nn::util::math::isnan(x)) return 0;
    if (x >= 2147483648.0f) return std::numeric_limits<s32>::max();
    if (x < -2147483648.0f) return std::numeric_limits<s32>::min();
    return static_cast<s32>(x);
}

inline u64 ClampIndex(u64 idx, u32 count) { return idx < count ? idx : 0u; }

struct Vec3 {
    f32 x, y, z;
};

Vec3 Sub(const Vec3& a, const Vec3& b) {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}

Vec3 Cross(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

f32 Dot(const Vec3& a, const Vec3& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

f32 Lerp(f32 a, f32 b, f32 t) {
    return a + (b - a) * t;
}

/// v at unit length; a length at or below kNormalEpsilon gives zero, an infinite one is rescaled first.
Vec3 Normalize(const Vec3& v) {
    const f32 len = nn::util::math::sqrt(Dot(v, v));
    if (len <= kNormalEpsilon) return {0.0f, 0.0f, 0.0f};
    if (nn::util::math::isinf(len)) {
        const Vec3 s = {v.x * kInfiniteLengthScale, v.y * kInfiniteLengthScale, v.z * kInfiniteLengthScale};
        const f32 r = 1.0f / nn::util::math::sqrt(Dot(s, s));
        return {s.x * r, s.y * r, s.z * r};
    }
    const f32 r = 1.0f / len;
    return {v.x * r, v.y * r, v.z * r};
}

/// The plane through point with the given (not normalised) normal. The engine normalises the normal, takes the
/// distance with it, and stores it normalised a second time.
void StorePlane(f32 out[4], const Vec3& normal, const Vec3& point) {
    const Vec3 unit = Normalize(normal);
    const Vec3 stored = Normalize(unit);
    out[0] = stored.x;
    out[1] = stored.y;
    out[2] = stored.z;
    out[3] = Dot(unit, point);
}

struct TransformRows {
    f32 xx, xy, xz, xw;
    f32 yx, yy, yz, yw;
    f32 qx, qy, qz, qw;
    f32 zx, zy, zz, zw;
};

struct ProjectedBox {
    f32 minX, minY, minZ;
    f32 maxX, maxY, maxZ;
};

void ProjectSlabFace(const TransformRows& r,
                     const GridProjEntry& col,
                     const GridProjEntry& row,
                     f32 nearA,
                     f32 rangeA,
                     f32 u,
                     bool withZ,
                     bool firstFace,
                     ProjectedBox& b) {
    const f32 d = nearA + rangeA * u;
    const f32 xd = r.xw - r.xz * d;
    const f32 yd = r.yw - r.yz * d;
    const f32 qd = r.qw - r.qz * d;
    const f32 zd = r.zw - r.zz * d;
    const f32 y0 = row.t[0] + (row.t[2] - row.t[0]) * u;
    const f32 y1 = row.t[1] + (row.t[3] - row.t[1]) * u;

    for (s32 c = 0; c < 2; ++c) {
        const f32 cx = c == 0 ? (col.t[0] + (col.t[2] - col.t[0]) * u) : (col.t[1] + (col.t[3] - col.t[1]) * u);
        const f32 xp = xd + r.xx * cx;
        const f32 yp = yd + r.yx * cx;
        const f32 qp = qd + r.qx * cx;
        const f32 zp = zd + r.zx * cx;
        for (s32 k = 0; k < 2; ++k) {
            const f32 y = k == 0 ? y0 : y1;
            const f32 rq = 1.0f / (qp + r.qy * y);
            const f32 px = (xp + r.xy * y) * rq;
            const f32 py = (yp + r.yy * y) * rq;
            if (firstFace) {
                // fmin / fmax: a NaN corner starts an empty box
                b.minX = nn::util::math::fmin(px, FLT_MAX);
                b.maxX = nn::util::math::fmax(px, -FLT_MAX);
                b.minY = nn::util::math::fmin(py, FLT_MAX);
                b.maxY = nn::util::math::fmax(py, -FLT_MAX);
                firstFace = false;
            } else {
                b.minX = MinGt(b.minX, px);
                b.minY = MinGt(b.minY, py);
                b.maxX = MaxMi(b.maxX, px);
                b.maxY = MaxMi(b.maxY, py);
            }
            if (withZ) {
                const f32 pz = -(zp + r.zy * y);
                b.minZ = MinGt(b.minZ, pz);
                b.maxZ = MaxMi(b.maxZ, pz);
            }
        }
    }
}

inline void MergePyramidCell(GridPyramidCell& p, f32 lo, f32 hi, u8 flags) {
    const f32 curLo = p.minDepth;
    const f32 curHi = p.maxDepth;
    const bool valid = (curLo >= 0.0f) && !(curHi < 0.0f || nn::util::math::isnan(curHi));
    p.minDepth = (valid && curLo < lo) ? curLo : lo;
    p.maxDepth = (valid && curHi > hi) ? curHi : hi;
    p.flags = static_cast<u8>(p.flags | flags);
}

inline void CoverCell(GridCell& c, u32 bitValue, u8 flags, f32 depth) {
    c.mask = static_cast<u16>(c.mask | bitValue);
    c.flags = static_cast<u8>(c.flags | flags);
    if (c.depth < depth) c.depth = depth;
}

}  // namespace

void SetupOccluderProjection(GridProjSetup& p, const sead::Frustum& f, f32 a) {
    // The near and far rectangles: corner 0 top left, 1 bottom left, 2 bottom right. Every grid column and row is a
    // slab between two planes through the near and far edges, each plane from the cross product of two of its edges.
    const nn::util::Float3& nearTopLeft = f.nearCorners[0];
    const nn::util::Float3& nearBottomLeft = f.nearCorners[1];
    const nn::util::Float3& nearBottomRight = f.nearCorners[2];
    const nn::util::Float3& farTopLeft = f.farCorners[0];
    const nn::util::Float3& farBottomLeft = f.farCorners[1];
    const nn::util::Float3& farBottomRight = f.farCorners[2];
    const f32 nearZ = nearBottomLeft.z;
    const f32 farZ = farBottomLeft.z;

    const s32 nx = p.nx;
    const s32 ny = p.ny;
    if (nx >= 1) {
        const f32 inv = 1.0f / static_cast<f32>(nx);
        const f32 inset = a * inv;
        f32 left = 0.0f;
        f32 right = inv;
        for (s32 i = 0; i < p.nx; ++i) {
            const f32 u0 = left + inset;
            // the engine takes the right edge relative to the left one (an infinite inset gives NaN, as there)
            const f32 u1 = u0 + ((right - inset) - u0);
            const f32 nearX0 = Lerp(nearBottomLeft.x, nearBottomRight.x, u0);
            const f32 farX0 = Lerp(farBottomLeft.x, farBottomRight.x, u0);
            const f32 nearX1 = Lerp(nearBottomLeft.x, nearBottomRight.x, u1);
            const f32 farX1 = Lerp(farBottomLeft.x, farBottomRight.x, u1);
            const f32 nearTop = Lerp(nearTopLeft.y, nearBottomLeft.y, 0.0f);
            const f32 nearBottom = Lerp(nearTopLeft.y, nearBottomLeft.y, 1.0f);
            const f32 farTop = Lerp(farTopLeft.y, farBottomLeft.y, 0.0f);
            const f32 farBottom = Lerp(farTopLeft.y, farBottomLeft.y, 1.0f);

            // The left plane through (x0, top) and (x0, bottom) near and (x0, top) far; the right one through x1
            // with the far point at the bottom.
            const Vec3 leftTopNear = {nearX0, nearTop, nearZ};
            const Vec3 leftBottomNear = {nearX0, nearBottom, nearZ};
            const Vec3 leftTopFar = {farX0, farTop, farZ};
            const Vec3 normalA = Cross(Sub(leftTopNear, leftTopFar), Sub(leftBottomNear, leftTopFar));
            const Vec3 rightTopNear = {nearX1, nearTop, nearZ};
            const Vec3 rightBottomNear = {nearX1, nearBottom, nearZ};
            const Vec3 rightBottomFar = {farX1, farBottom, farZ};
            const Vec3 normalB = Cross(Sub(rightBottomNear, rightBottomFar), Sub(rightTopNear, rightBottomFar));

            GridProjEntry& e = p.pColumns[ClampIndex(static_cast<u64>(i), p.columnCount)];
            e.t[0] = nearX0;
            e.t[1] = nearX1;
            e.t[2] = farX0;
            e.t[3] = farX1;
            StorePlane(e.planeA, normalA, leftTopNear);
            StorePlane(e.planeB, normalB, rightBottomNear);

            left = right;
            right += inv;
        }
    }

    if (p.ny >= 1) {
        const f32 inv = 1.0f / static_cast<f32>(ny);
        const f32 inset = a * inv;
        f32 top = 1.0f;
        for (s32 j = 0; j < p.ny; ++j) {
            const f32 bottom = top - inv;
            const f32 v1 = inset + bottom;
            // the engine takes the top edge relative to the bottom one (an infinite inset gives NaN, as there)
            const f32 v0 = v1 + ((top - inset) - v1);
            top = bottom;
            const f32 nearY0 = Lerp(nearTopLeft.y, nearBottomLeft.y, v0);
            const f32 farY0 = Lerp(farTopLeft.y, farBottomLeft.y, v0);
            const f32 nearY1 = Lerp(nearTopLeft.y, nearBottomLeft.y, v1);
            const f32 farY1 = Lerp(farTopLeft.y, farBottomLeft.y, v1);
            const f32 nearLeft = Lerp(nearBottomLeft.x, nearBottomRight.x, 0.0f);
            const f32 nearRight = Lerp(nearBottomLeft.x, nearBottomRight.x, 1.0f);
            const f32 farLeft = Lerp(farBottomLeft.x, farBottomRight.x, 0.0f);
            const f32 farRight = Lerp(farBottomLeft.x, farBottomRight.x, 1.0f);

            // The plane at y0 through the near edge and the far left point; the one at y1 through the near edge and
            // the far right point.
            const Vec3 leftNear0 = {nearLeft, nearY0, nearZ};
            const Vec3 rightNear0 = {nearRight, nearY0, nearZ};
            const Vec3 leftFar0 = {farLeft, farY0, farZ};
            const Vec3 normalA = Cross(Sub(leftNear0, leftFar0), Sub(rightNear0, leftFar0));
            const Vec3 leftNear1 = {nearLeft, nearY1, nearZ};
            const Vec3 rightNear1 = {nearRight, nearY1, nearZ};
            const Vec3 rightFar1 = {farRight, farY1, farZ};
            const Vec3 normalB = Cross(Sub(rightNear1, rightFar1), Sub(leftNear1, rightFar1));

            GridProjEntry& e = p.pRows[ClampIndex(static_cast<u64>(j), p.rowCount)];
            e.t[0] = nearY0;
            e.t[1] = nearY1;
            e.t[2] = farY0;
            e.t[3] = farY1;
            StorePlane(e.planeA, normalA, leftNear0);
            StorePlane(e.planeB, normalB, rightNear1);
        }
    }

    const f32 halfNx = static_cast<f32>(p.nx) * 0.5f;
    const f32 halfNy = static_cast<f32>(p.ny) * 0.5f;
    p.nxMinus1 = static_cast<u16>(p.nx - 1);
    p.nyMinus1 = static_cast<u16>(p.ny - 1);
    p.scaleX = f.projection.m[0][0] * halfNx;
    p.scaleY = halfNy * f.projection.m[1][1];
    p.offsetX = halfNx * (1.0f - f.projection.m[0][2]);
    p.offsetY = halfNy * (1.0f - f.projection.m[1][2]);
    p.projection = f.projection;
    p.nearZ = f.nearZ;
    p.farZ = f.farZ;
    const f32 step = (f.tanHalfFovy * 2.0f) / static_cast<f32>(p.ny);
    p.step = step;
    p.logBase = step + 1.0f;
    p.negInvNear = -1.0f / f.nearZ;
    p.invLogBase = 1.0f / nn::util::Log(p.logBase);
}

void BuildOccluderCpuObjects(GridOccluder& o, const sead::Frustum& camera, const OccluderTimer* pTimer) {
    u32 flags = o.flags;
    if ((flags & (1u << GridOccluderFlag::kStatsBit)) != 0) {
        for (s32 k = 0; k < 6; ++k) {
            o.statPairs[k][0] = o.statPairs[k][1];
            o.statPairs[k][1] = 0;
        }
        o.timeUs = 0;
        if ((flags & 0x21u) != 1u) {
            o.cellFlags = 0;
            o.maxDepth = camera.farZ;
            o.minDepth = camera.farZ;
            return;
        }
        o.startTick = (pTimer && pTimer->pGetSystemTick) ? pTimer->pGetSystemTick() : 0u;
        flags = o.flags;
    } else if ((flags & 0x21u) != 1u) {
        o.cellFlags = 0;
        o.maxDepth = camera.farZ;
        o.minDepth = camera.farZ;
        return;
    }

    nn::util::CopyMemory(reinterpret_cast<u8*>(&o.current) + kFrustumCopyBegin,
                         reinterpret_cast<const u8*>(&camera) + kFrustumCopyBegin,
                         kFrustumCopyEnd - kFrustumCopyBegin);

    if ((flags & GridOccluderFlag::kRebuildLevels) != 0) {
        o.levelCount = 0;
        o.flags = flags & ~GridOccluderFlag::kRebuildLevels;
        const u32 w = static_cast<u32>(o.currentProj.nx);
        const u32 h = static_cast<u32>(o.currentProj.ny);
        o.gridSize = static_cast<u64>(w) | (static_cast<u64>(h) << 32);

        auto nextPow2 = [](u32 v) -> u32 {
            if (v > 0x80000000u) return 0x80000000u;
            if (v == 0) return 1u;
            return 0x80000000u >> ((static_cast<u32>(nn::util::CountLeadingZeros(v - 1u)) - 1u) & 31u);
        };
        const u32 pw = nextPow2(w);
        const u32 ph = nextPow2(h);
        o.pyramidWidth = static_cast<s32>(pw);
        o.pyramidHeight = static_cast<s32>(ph);

        s32 lw = o.pyramidWidth;
        s32 lh = o.pyramidHeight;
        if ((lw > 3 || lh >= 4) && o.pLevels) {
            u32 first = 0;
            for (;;) {
                const s32 oldW = lw;
                const s32 oldH = lh;
                lw >>= 1;
                lh >>= 1;
                GridPyramidLevel& lv = o.pLevels[ClampIndex(o.levelCount, o.levelCapacity)];
                lv.first = static_cast<u16>(first);
                lv.width = static_cast<u16>(lw);
                lv.height = static_cast<u16>(lh);
                first += static_cast<u32>(lw) * static_cast<u32>(lh);
                ++o.levelCount;
                if (oldW <= 7 && oldH <= 7) break;
            }
        }
    }

    GridCell* const cells = o.pCells;
    const s32 cellTotal = o.currentProj.nx * o.currentProj.ny;
    if (cellTotal >= 1 && cells) {
        nn::util::FillMemory(cells, 0, static_cast<usize>(cellTotal) * sizeof(GridCell));
    }

    if (o.levelCount != 0 && o.pLevels && o.pPyramid) {
        const u32 n = static_cast<u32>(o.pLevels[0].width) * static_cast<u32>(o.pLevels[0].height);
        for (u32 k = 0; k < n; ++k) {
            GridPyramidCell& p = o.pPyramid[ClampIndex(k, o.pyramidCount)];
            p.flags = 0;
            p.minDepth = -1.0f;
            p.maxDepth = -1.0f;
        }
    }

    if ((((o.flags >> 8) & 0xffffu) & 0x802u) != 0 && o.pRects) {
        const s32 n = o.producerProj.nx * o.producerProj.ny;
        for (s32 k = 0; k < n; ++k) {
            GridDebugRect& r = o.pRects[ClampIndex(static_cast<u64>(k), o.rectCount)];
            r.min[0] = r.min[1] = r.min[2] = FLT_MAX;
            r.max[0] = r.max[1] = r.max[2] = -FLT_MAX;
            r.zero[0] = r.zero[1] = 0;
        }
    }

    const auto curView = o.current.view;
    const auto prodInv = o.producer.inverseView;
    const auto curProj = o.current.projection;
    const s32 W = o.currentProj.nx;
    const s32 H = o.currentProj.ny;
    const u32 sub = o.sub;

    SetupOccluderProjection(o.producerProj, o.producer, 0.0f);
    SetupOccluderProjection(o.currentProj, o.current, 0.0f);

    const f32 nearB = o.current.nearZ;
    const f32 prodRange = o.producer.farZ - o.producer.nearZ;
    const f32 invRange = prodRange > 0.0f ? 1.0f / prodRange : 1.0f;
    const f32 cullNear = (o.cullNear < 0.0f || nn::util::math::isnan(o.cullNear)) ? nearB : o.cullNear;
    const f32 markNear = (o.markNear < 0.0f || nn::util::math::isnan(o.markNear)) ? nearB : o.markNear;
    const f32 depthFloor =
        (o.depthFloor >= 0.0f && (o.flags & GridOccluderFlag::kDepthFloor) != 0) ? o.depthFloor : nearB;
    const f32 thickness = (o.thickness < 0.0f || nn::util::math::isnan(o.thickness)) ? 1.0f : invRange * o.thickness;
    u32 coveredCount = 0;

    if (o.producerProj.ny >= 1 && o.producerProj.nx >= 1 && cells && o.pGridAbs && o.pGridNegative) {
        auto mulRow = [&](const f32 r[4], const f32 m0[4], const f32 m1[4], const f32 m2[4], f32 out[4]) {
            for (s32 k = 0; k < 4; ++k) {
                out[k] = m0[k] * r[0] + m1[k] * r[1] + m2[k] * r[2] + (k == 3 ? r[3] : 0.0f);
            }
        };
        f32 t0[4], t1[4], t2[4];
        mulRow(curView.m[0], prodInv.m[0], prodInv.m[1], prodInv.m[2], t0);
        mulRow(curView.m[1], prodInv.m[0], prodInv.m[1], prodInv.m[2], t1);
        mulRow(curView.m[2], prodInv.m[0], prodInv.m[1], prodInv.m[2], t2);

        f32 rx[4], ry[4], rq[4];
        mulRow(curProj.m[0], t0, t1, t2, rx);
        mulRow(curProj.m[1], t0, t1, t2, ry);
        mulRow(curProj.m[3], t0, t1, t2, rq);

        const TransformRows rows{rx[0], rx[1], rx[2], rx[3], ry[0], ry[1], ry[2], ry[3],
                                 rq[0], rq[1], rq[2], rq[3], t2[0], t2[1], t2[2], t2[3]};
        const u32 markBit = (o.flags >> GridOccluderFlag::kMarkShift) & 2u;
        const u32 negMask = (o.flags >> GridOccluderFlag::kMarkShift) & 3u;
        const bool fillWhole = (sub > 1u) && (((o.flags >> GridOccluderFlag::kFillBit) & 1u) != 0);
        const u32 fullMask = ~(0xffffffffu << ((sub * sub) & 31u));
        const s32 wsI = W * static_cast<s32>(sub);
        const s32 hsI = H * static_cast<s32>(sub);
        const f32 ws = static_cast<f32>(wsI);
        const f32 hs = static_cast<f32>(hsI);

        for (s32 j = 0; j < o.producerProj.ny; ++j) {
            const u32 rowBase = static_cast<u32>(o.producerProj.nx) * static_cast<u32>(j);
            const GridProjEntry& rowEntry = o.producerProj.pRows[ClampIndex(static_cast<u64>(j), o.producerProj.rowCount)];
            for (s32 i = 0; i < o.producerProj.nx; ++i) {
                const u64 idx = static_cast<u64>(i) + rowBase;
                const f32 g = o.pGridAbs[idx];
                const u8 negative = o.pGridNegative[idx];
                const f32 u2 = g + thickness;
                const GridProjEntry& colEntry =
                    o.producerProj.pColumns[ClampIndex(static_cast<u64>(i), o.producerProj.columnCount)];
                const f32 nearA = o.producer.nearZ;
                const f32 rangeA = o.producer.farZ - nearA;

                ProjectedBox b{};
                if (g >= 1.0f) {
                    ProjectSlabFace(rows, colEntry, rowEntry, nearA, rangeA, g, false, true, b);
                    ProjectSlabFace(rows, colEntry, rowEntry, nearA, rangeA, u2, false, false, b);
                    b.minZ = nn::util::math::fmin(o.current.farZ, FLT_MAX);
                    b.maxZ = nn::util::math::fmax(o.current.farZ, -FLT_MAX);
                } else {
                    b = {FLT_MAX, FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX, -FLT_MAX};
                    ProjectSlabFace(rows, colEntry, rowEntry, nearA, rangeA, g, true, false, b);
                    ProjectSlabFace(rows, colEntry, rowEntry, nearA, rangeA, u2, true, false, b);
                }

                if (!(b.minZ < cullNear)) {
                    const u32 nearFlag = (b.minZ > markNear || nn::util::math::isnan(b.minZ) || nn::util::math::isnan(markNear)) ? 0u : markBit;
                    const f32 dw = depthFloor > b.maxZ ? depthFloor : b.maxZ;
                    const f32 m = o.margin;

                    auto clampCoord = [](f32 v, f32 maxV) -> f32 {
                        if (v < 0.0f) return 0.0f;
                        return v > maxV ? maxV : v;
                    };
                    const s32 xs = TruncateToS32(clampCoord((b.minX + 1.0f) * 0.5f * ws + m, ws - 1.0f));
                    const s32 xe = TruncateToS32(clampCoord((b.maxX + 1.0f) * 0.5f * ws - m, ws - 1.0f));
                    const s32 ya = TruncateToS32(clampCoord((b.maxY + 1.0f) * 0.5f * hs - m, hs - 1.0f));
                    const s32 yb = TruncateToS32(clampCoord((b.minY + 1.0f) * 0.5f * hs + m, hs - 1.0f));
                    const s32 ys = hsI - 1 - ya;
                    const s32 ye = hsI - 1 - yb;
                    const s32 xEnd = xe + 1;
                    const s32 yEnd = hsI - yb;
                    const u8 cFlags = static_cast<u8>(nearFlag | (negMask & negative));
                    const s32 sb = static_cast<s32>(sub);

                    if (fillWhole) {
                        const s32 cxEnd = SafeDiv(xEnd, sb);
                        const s32 cyEnd = SafeDiv(yEnd, sb);
                        const s32 cxBegin = SafeDiv(xs + sb - 1, sb);
                        const s32 cyBegin = SafeDiv(ys + sb - 1, sb);
                        if (cyBegin < cyEnd && cxEnd > cxBegin) {
                            for (s32 cy = cyBegin; cy < cyEnd; ++cy) {
                                GridCell* pRow = cells + cy * W + cxBegin;
                                for (s32 cx = cxBegin; cx < cxEnd; ++cx, ++pRow) {
                                    CoverCell(*pRow, fullMask, cFlags, dw);
                                }
                                coveredCount += static_cast<u32>(cxEnd - cxBegin);
                            }
                        }
                        if (ys <= ye && xs <= xe) {
                            for (s32 yy = ys; yy < yEnd; ++yy) {
                                const s32 cy = SafeDiv(yy, sb);
                                const s32 yrem = yy - cy * sb;
                                const bool insideY = (cy >= cyBegin && cy < cyEnd);
                                for (s32 xx = xs; xx < xEnd; ++xx) {
                                    const s32 cx = SafeDiv(xx, sb);
                                    if (insideY && cx >= cxBegin && cx < cxEnd) continue;
                                    const u32 bit = static_cast<u32>((yrem - cx) * sb + xx);
                                    CoverCell(cells[cy * W + cx], 1u << (bit & 31u), cFlags, dw);
                                    ++coveredCount;
                                }
                            }
                        }
                    } else if (ys <= ye && xs <= xe) {
                        for (s32 yy = ys; yy < yEnd; ++yy) {
                            const s32 cy = SafeDiv(yy, sb);
                            const s32 yrem = yy - cy * sb;
                            for (s32 xx = xs; xx < xEnd; ++xx) {
                                const s32 cx = SafeDiv(xx, sb);
                                const u32 bit = static_cast<u32>((yrem - cx) * sb + xx);
                                CoverCell(cells[cy * W + cx], 1u << (bit & 31u), cFlags, dw);
                            }
                            coveredCount += static_cast<u32>(xEnd - xs);
                        }
                    }

                    if ((o.flags & GridOccluderFlag::kDebugRects) != 0 && o.pRects) {
                        GridDebugRect& dr = o.pRects[ClampIndex(idx, o.rectCount)];
                        dr.min[0] = b.minX;
                        dr.min[1] = b.minY;
                        dr.min[2] = b.minZ;
                        dr.max[0] = b.maxX;
                        dr.max[1] = b.maxY;
                        dr.max[2] = b.maxZ;
                    }
                }
            }
        }
    }

    o.cellFlags = 0;
    nn::util::FillMemory(o.stats, 0, sizeof(o.stats));
    o.minDepth = -1.0f;
    o.maxDepth = -1.0f;

    s32 nFullFar = 0;
    s32 nPartial = 0;
    s32 nClear = 0;
    if (H >= 1 && W >= 1 && cells) {
        const u32 notFull = 0xffffffffu << ((sub * sub) & 31u);
        const f32 farLimit = o.current.farZ * kFarFactor;
        for (s32 yy = 0; yy < H; ++yy) {
            GridCell* pCell = cells + yy * W;
            for (s32 xx = 0; xx < W; ++xx, ++pCell) {
                f32 d = 0.0f;
                if ((notFull ^ pCell->mask) != 0xffffffffu) {
                    pCell->marks = static_cast<u8>(pCell->marks | 2u);
                    d = o.current.farZ;
                    pCell->depth = d;
                    ++nPartial;
                } else {
                    d = pCell->depth;
                    if (farLimit <= d) {
                        pCell->marks = static_cast<u8>(pCell->marks | 1u);
                        ++nFullFar;
                    }
                    if ((pCell->flags & 3u) == 0) ++nClear;
                }

                const bool curValid = (o.maxDepth >= 0.0f) && !(o.minDepth < 0.0f || nn::util::math::isnan(o.minDepth));
                if (!(curValid && o.minDepth < d)) o.minDepth = d;
                if (!(curValid && o.maxDepth > d)) o.maxDepth = d;
                o.cellFlags = static_cast<u8>(o.cellFlags | pCell->flags);

                if (o.levelCount != 0 && o.pLevels && o.pPyramid) {
                    const u32 pi = (static_cast<u32>(yy) >> 1) * o.pLevels[0].width + (static_cast<u32>(xx) >> 1);
                    GridPyramidCell& pc = o.pPyramid[ClampIndex(pi, o.pyramidCount)];
                    MergePyramidCell(pc, pCell->depth, pCell->depth, pCell->flags);
                }
            }
        }
    }

    // The shares of the cells; an empty grid divides by zero (NaN shares), as the engine does
    const f32 invN = 1.0f / static_cast<f32>(H * W);
    o.stats[0] = static_cast<f32>(nFullFar) * invN;
    o.stats[1] = static_cast<f32>(nPartial) * invN;
    o.stats[2] = 0.0f * invN;
    o.stats[3] = static_cast<f32>(nClear) * invN;

    if (o.levelCount >= 2u && o.pLevels && o.pPyramid) {
        for (u32 k = 0; k + 1u < o.levelCount; ++k) {
            const GridPyramidLevel& src = o.pLevels[ClampIndex(k, o.levelCapacity)];
            const GridPyramidLevel& dst = o.pLevels[ClampIndex(k + 1u, o.levelCapacity)];
            for (u32 yy = 0; yy < src.height; ++yy) {
                const u32 drow = (yy >> 1) * dst.width + dst.first;
                const u32 srow = yy * src.width + src.first;
                for (u32 xx = 0; xx < src.width; ++xx) {
                    const u32 si = static_cast<u32>(ClampIndex(srow + xx, o.pyramidCount));
                    const u32 di = static_cast<u32>(ClampIndex(drow + (xx >> 1), o.pyramidCount));
                    GridPyramidCell& d = o.pPyramid[di];
                    if (((yy | xx) & 1u) == 0) {
                        d.flags = 0;
                        d.minDepth = -1.0f;
                        d.maxDepth = -1.0f;
                    }
                    const GridPyramidCell& s = o.pPyramid[si];
                    if (!(s.minDepth < 0.0f || nn::util::math::isnan(s.minDepth)) && !(s.maxDepth < 0.0f || nn::util::math::isnan(s.maxDepth))) {
                        MergePyramidCell(d, s.minDepth, s.maxDepth, s.flags);
                    }
                }
            }
        }
    }

    const u32 topBound = o.maxLevels < o.levelCount ? o.maxLevels : o.levelCount;
    o.topLevel = static_cast<u8>(topBound - 1u);

    if ((o.flags & (1u << GridOccluderFlag::kStatsBit)) != 0) {
        o.statPairs[0][1] += coveredCount;
        if (pTimer && pTimer->pGetSystemTick && pTimer->pTicksToMicroseconds) {
            const s64 ticks = static_cast<s64>(pTimer->pGetSystemTick() - o.startTick);
            o.timeUs += static_cast<u32>(pTimer->pTicksToMicroseconds(ticks));
        }
    }
}

void BuildGridOccluder(const agl::DepthBufferEx& depthBuffer, GridOccluder& o, const OccluderTimer* pTimer) {
    if (!NN_UTIL_HAS_ANY(depthBuffer.flags10, agl::DepthBufferExReadFlag::GridValid)) {
        o.flags &= ~GridOccluderFlag::kGridValid;
    } else {
        o.flags |= GridOccluderFlag::kGridValid;
        o.producerProj.nx = static_cast<s32>(depthBuffer.gridX);
        o.producerProj.ny = static_cast<s32>(depthBuffer.gridY);

        const agl::DepthGridView& gridView = depthBuffer.gridView;
        sead::Frustum f{};
        for (auto& pl : f.sidePlanes) pl = {1.0f, 0.0f, 0.0f, 0.0f};
        for (s32 r = 0; r < 3; ++r) {
            for (s32 c = 0; c < 4; ++c) f.inverseView.m[r][c] = (r == c) ? 1.0f : 0.0f;
        }
        for (s32 r = 0; r < 4; ++r) {
            for (s32 c = 0; c < 4; ++c) {
                const f32 v = (r == c) ? 1.0f : 0.0f;
                f.view44.m[r][c] = v;
                f.projection.m[r][c] = v;
                f.inverseProjection.m[r][c] = v;
            }
        }
        f.view = gridView.view;
        f.nearZ = 1.0f;
        f.farZ = 1000.0f;
        f.fovy = 0.78539816f;
        f.aspect = 16.0f / 9.0f;
        f.tanFovy = 1.0f;
        f.tanHalfFovy = 1.0f;
        f.invTanHalfFovy = 1.0f;
        f.invDepthRange = 1.0f / 999.0f;
        for (auto& pl : f.worldPlanes) pl = {1.0f, 0.0f, 0.0f, 0.0f};
        f.worldBox.min = {FLT_MAX, FLT_MAX, FLT_MAX};
        f.worldBox.max = {-FLT_MAX, -FLT_MAX, -FLT_MAX};

        nn::util::MatrixInverse(&f.inverseView, gridView.view);
        for (s32 c = 0; c < 4; ++c) {
            f.view44.m[c][0] = gridView.view.m[0][c];
            f.view44.m[c][1] = gridView.view.m[1][c];
            f.view44.m[c][2] = gridView.view.m[2][c];
            f.view44.m[c][3] = (c == 3) ? 1.0f : 0.0f;
        }

        f.SetFromProjection(gridView.nearZ, gridView.farZ, gridView.fovy, gridView.aspect, gridView.projection, gridView.offset);
        nn::util::CopyMemory(reinterpret_cast<u8*>(&o.producer) + kFrustumCopyBegin,
                             reinterpret_cast<const u8*>(&f) + kFrustumCopyBegin,
                             kFrustumCopyEnd - kFrustumCopyBegin);

        const s32 n = static_cast<s32>(depthBuffer.gridY * depthBuffer.gridX);
        if (depthBuffer.pGridSamples && o.pGridAbs && o.pGridNegative) {
            for (s32 i = 0; i < n; ++i) {
                const f32 g = depthBuffer.pGridSamples[i].depth;
                o.pGridAbs[i] = g < 0.0f ? -g : g;
                o.pGridNegative[i] = g < 0.0f ? 1u : 0u;
            }
        }
    }

    BuildOccluderCpuObjects(o, depthBuffer.camera, pTimer);
}

namespace {

inline s32 SubWrap(s32 a, s32 b) {
    return static_cast<s32>(static_cast<u32>(a) - static_cast<u32>(b));
}

inline s32 MaxZero(s32 a) {
    return a < 0 ? 0 : a;
}

/// The occluder grid's cell rectangle of a projected rectangle: x from the left, y from the top, clamped to the grid
/// (each cell coordinate scaled and offset in one rounding, as the engine's)
void SetGridRect(const GridProjSetup& proj, OccluderRect& rect, f32 minX, f32 minY, f32 maxX, f32 maxY) {
    const s32 ixMin = TruncateToS32(nn::util::math::fma(minX, proj.scaleX, proj.offsetX));
    const s32 iyMin = TruncateToS32(nn::util::math::fma(minY, proj.scaleY, proj.offsetY));
    const s32 ixMax = TruncateToS32(nn::util::math::fma(maxX, proj.scaleX, proj.offsetX));
    const s32 iyMax = TruncateToS32(nn::util::math::fma(maxY, proj.scaleY, proj.offsetY));
    const s32 h = static_cast<s32>(proj.nyMinus1);
    const s32 w = static_cast<s32>(proj.nxMinus1);
    rect.x0 = MaxZero(ixMin);
    rect.y0 = MaxZero(SubWrap(h, iyMax));
    rect.x1 = ixMax < w ? ixMax : w;
    const s32 y1 = SubWrap(h, iyMin);
    rect.y1 = y1 < h ? y1 : h;
}

}  // namespace

void CalcOccluderRectPoints(const GridProjSetup& proj, OccluderRect& rect, const nn::util::Float3* pPoints, s32 count) {
    constexpr f32 kFloatMax = std::numeric_limits<f32>::max();
    f32 minX = kFloatMax;
    f32 minY = kFloatMax;
    f32 maxX = -kFloatMax;
    f32 maxY = -kFloatMax;

    if (count >= 1) {
        const f32 floor = proj.nearZ;
        for (s32 k = 0; k < count; ++k) {
            const f32 x = pPoints[k].x;
            const f32 y = pPoints[k].y;
            const f32 z = pPoints[k].z;
            const f32 nz = -z;
            const f32 w = floor > nz ? floor : nz;
            const f32 inv = 1.0f / w;
            const f32 px = x * inv;
            const f32 py = y * inv;
            minX = minX < px ? minX : px;
            minY = minY < py ? minY : py;
            maxX = maxX > px ? maxX : px;
            maxY = maxY > py ? maxY : py;
        }
    }

    SetGridRect(proj, rect, minX, minY, maxX, maxY);
}

void CalcOccluderRectPerspective(const GridProjSetup& proj, OccluderRect& rect, const nn::util::Float3& center,
                                 const nn::util::Float3& radius) {
    const f32 farDepth = radius.z - center.z;
    const f32 nearDepth = -center.z - radius.z;
    const f32 depthFloor = proj.nearZ > nearDepth ? proj.nearZ : nearDepth;
    const f32 invFar = 1.0f / farDepth;
    const f32 invNear = 1.0f / depthFloor;

    const f32 xm = center.x - radius.x;
    const f32 ym = center.y - radius.y;
    const f32 xp = center.x + radius.x;
    const f32 yp = center.y + radius.y;

    SetGridRect(proj, rect, nn::util::Min(invFar * xm, invNear * xm), nn::util::Min(invFar * ym, invNear * ym),
                nn::util::Max(invFar * xp, invNear * xp), nn::util::Max(invFar * yp, invNear * yp));
}

u32 TestOccluderRect(const GridOccluder& occ, const OccluderRect& rect, f32 nearestDepth) {
    const u32 result = 1u & ~(occ.flags >> GridOccluderFlag::kNoUndecidedBit);
    s32 level = static_cast<s32>(static_cast<s8>(occ.topLevel));
    if (level >= 0 && occ.pLevels != nullptr && occ.pPyramid != nullptr) {
        for (;;) {
            const u32 shift = static_cast<u32>(level + 1) & 31u;
            s32 cy = rect.y0 >> shift;
            const s32 cy1 = rect.y1 >> shift;
            if (cy > cy1) return result;
            const s32 cx = rect.x0 >> shift;
            const s32 cx1 = rect.x1 >> shift;
            if (cx > cx1) return result;

            const u32 li = static_cast<u32>(level) < occ.levelCapacity ? static_cast<u32>(level) : 0u;
            const GridPyramidLevel& lvl = occ.pLevels[li];
            const u32 stride = lvl.width;
            u32 rowStart = static_cast<u32>(cy) * stride + static_cast<u32>(cx) + lvl.first;
            const s32 width = cx1 - cx + 1;

            bool descend = false;
            for (;;) {
                u32 cellIdx = rowStart;
                for (s32 k = 0; k < width; ++k, ++cellIdx) {
                    const u32 ci = cellIdx < occ.pyramidCount ? cellIdx : 0u;
                    const GridPyramidCell& cell = occ.pPyramid[ci];
                    if (nearestDepth < cell.minDepth) return 0u;
                    if ((cell.flags & 3u) != 0u || !(cell.maxDepth < nearestDepth)) {
                        descend = true;
                        break;
                    }
                }
                if (descend) break;
                rowStart += stride;
                if (cy == cy1) return result;
                ++cy;
            }

            if (level <= 0) break;
            --level;
        }
    }

    if (rect.y0 > rect.y1 || rect.x0 > rect.x1 || occ.pCells == nullptr) {
        return result;
    }

    const s64 stride = static_cast<s64>(occ.currentProj.nx);
    const GridCell* pRow = occ.pCells + stride * static_cast<s64>(rect.y0) + static_cast<s64>(rect.x0);
    const s32 width = rect.x1 - rect.x0 + 1;
    u32 bits = 0u;

    for (s32 y = rect.y0; y <= rect.y1; ++y) {
        const GridCell* pCell = pRow;
        for (s32 k = 0; k < width; ++k, ++pCell) {
            if (nearestDepth < pCell->depth) return 0u;
            bits |= pCell->flags;
        }
        pRow += stride;
    }

    return result | ((bits & 3u) << 1);
}

u32 TestOccluderSphere(const GridOccluder& occ, const sead::Sphere3f& viewSphere, f32 nearestDepth,
                       const OccluderRect& fallbackRect) {
    OccluderRect rect = fallbackRect;
    const f32 r = viewSphere.radius;
    switch (occ.projectionMode) {
        case OccluderProjectionMode::kPerspective:
            CalcOccluderRectPerspective(occ.currentProj, rect, viewSphere.center, {r, r, r});
            break;
        case OccluderProjectionMode::kMode1:
            CalcOccluderRectMode1(occ.currentProj, rect, viewSphere.center, r);
            break;
        case OccluderProjectionMode::kMode2:
            CalcOccluderRectMode2(occ.currentProj, rect, viewSphere.center, {r, r, r});
            break;
    }
    return TestOccluderRect(occ, rect, nearestDepth);
}

u32 GridOccluder::TestViewBox(f32 nearest, const nn::util::Float3& centre, const nn::util::Float3& half) const {
    const auto& r = current.view.m;
    const f32 c[3] = {centre.x, centre.y, centre.z};
    nn::util::Float3 corners[8];
    for (s32 k = 0; k < 8; ++k) {
        const f32 sx = (k & 4) != 0 ? 1.0f : -1.0f;
        const f32 sy = (k & 2) != 0 ? 1.0f : -1.0f;
        const f32 sz = (k & 1) != 0 ? 1.0f : -1.0f;
        f32 p[3];
        for (s32 row = 0; row < 3; ++row) {
            // (the y product, then the x and the z ones added in one rounding each, then the centre)
            const f32 y = sy * (half.y * r[row][1]);
            const f32 xy = nn::util::math::fma(sx * r[row][0], half.x, y);
            p[row] = nn::util::math::fma(sz * r[row][2], half.z, xy) + c[row];
        }
        corners[k] = {p[0], p[1], p[2]};
    }
    OccluderRect rect{};
    CalcOccluderRectPoints(currentProj, rect, corners, 8);
    return TestOccluderRect(*this, rect, nearest);
}

u32 GridOccluder::TestBox(f32 minX, f32 minY, f32 minZ, f32 maxX, f32 maxY, f32 maxZ) const {
    using nn::util::math::fabs;
    using nn::util::math::fma;
    const f32 cx = (maxX + minX) * 0.5f;
    const f32 cy = (maxY + minY) * 0.5f;
    const f32 cz = (maxZ + minZ) * 0.5f;
    const f32 hx = (maxX - minX) * 0.5f;
    const f32 hy = (maxY - minY) * 0.5f;
    const f32 hz = (maxZ - minZ) * 0.5f;

    const auto& r = current.view.m;
    const f32 zc = fma(r[2][2], cz, fma(r[2][1], cy, fma(r[2][0], cx, r[2][3])));
    const f32 ext = fabs(r[2][0] * hx) + fabs(r[2][1] * hy) + fabs(r[2][2] * hz);
    const f32 nearest = -(zc + ext);
    if (minDepth > nearest) return 1;

    const f32 vx = fma(r[0][2], cz, fma(r[0][1], cy, fma(r[0][0], cx, r[0][3])));
    const f32 vy = fma(r[1][2], cz, fma(r[1][1], cy, fma(r[1][0], cx, r[1][3])));
    if (cornerPoints == 1) return TestViewBox(nearest, {vx, vy, zc}, {hx, hy, hz}) != 1 ? 1u : 0u;

    // The box's view rectangle at its far depth and at its near one (no nearer than the grid's near), by the
    // hardware's reciprocal estimates
    const f32 ex = fabs(r[0][0] * hx) + fabs(r[0][1] * hy) + fabs(r[0][2] * hz);
    const f32 ey = fabs(r[1][0] * hx) + fabs(r[1][1] * hy) + fabs(r[1][2] * hz);
    const f32 nearDepth = -zc - ext;
    const f32 floor = currentProj.nearZ > nearDepth ? currentProj.nearZ : nearDepth;
    const f32 invFar = nn::util::ReciprocalEst(ext - zc);
    const f32 invNear = nn::util::ReciprocalEst(floor);
    const f32 xm = vx - ex;
    const f32 ym = vy - ey;
    const f32 xp = vx + ex;
    const f32 yp = vy + ey;
    OccluderRect rect{};
    SetGridRect(currentProj, rect, nn::util::Min(invFar * xm, invNear * xm), nn::util::Min(invFar * ym, invNear * ym),
                nn::util::Max(invFar * xp, invNear * xp), nn::util::Max(invFar * yp, invNear * yp));
    return TestOccluderRect(*this, rect, nearest) != 1 ? 1u : 0u;
}

bool IsOccluderBoxOccluded(const GridOccluder& occ, const sead::CullBox& box) {
    return occ.TestBox(box.min.x, box.min.y, box.min.z, box.max.x, box.max.y, box.max.z) == 0;
}

}  // namespace gsys
