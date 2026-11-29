#include "gsys/gsys_Occluder.h"

#include <cfloat>
#include <cmath>
#include <limits>

#include "nn/util/util_Arithmetic.h"
#include "nn/util/util_BitUtil.h"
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
    if (std::isnan(x)) return 0;
    if (x >= 2147483648.0f) return std::numeric_limits<s32>::max();
    if (x < -2147483648.0f) return std::numeric_limits<s32>::min();
    return static_cast<s32>(x);
}

inline u64 ClampIndex(u64 idx, u32 count) { return idx < count ? idx : 0u; }

struct Normal3 {
    f32 x, y, z;
};

Normal3 Normalize(f32 x, f32 y, f32 z) {
    const f32 len = std::sqrt(y * y + x * x + z * z);
    if (len <= kNormalEpsilon) return {0.0f, 0.0f, 0.0f};
    if (std::isinf(len)) {
        const f32 sx = x * kInfiniteLengthScale;
        const f32 sy = y * kInfiniteLengthScale;
        const f32 sz = z * kInfiniteLengthScale;
        const f32 r = 1.0f / std::sqrt(sy * sy + sx * sx + sz * sz);
        return {sx * r, sy * r, sz * r};
    }
    const f32 r = 1.0f / len;
    return {x * r, y * r, z * r};
}

void StorePlane(f32 out[4], const Normal3& n, f32 px, f32 py, f32 pz) {
    const Normal3 m = Normalize(n.x, n.y, n.z);
    out[0] = m.x;
    out[1] = m.y;
    out[2] = m.z;
    out[3] = px * n.y + py * n.x + pz * n.z;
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
                b.minX = std::fmin(px, FLT_MAX);
                b.maxX = std::fmax(px, -FLT_MAX);
                b.minY = std::fmin(py, FLT_MAX);
                b.maxY = std::fmax(py, -FLT_MAX);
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
    const bool valid = (curLo >= 0.0f) && !(curHi < 0.0f || std::isnan(curHi));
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
    const f32 nc0y = f.nearCorners[0].y;
    const f32 nc1x = f.nearCorners[1].x;
    const f32 nc1y = f.nearCorners[1].y;
    const f32 nc1z = f.nearCorners[1].z;
    const f32 nc2x = f.nearCorners[2].x;
    const f32 fc0y = f.farCorners[0].y;
    const f32 fc1x = f.farCorners[1].x;
    const f32 fc1y = f.farCorners[1].y;
    const f32 fc1z = f.farCorners[1].z;
    const f32 fc2x = f.farCorners[2].x;

    const s32 nx = p.nx;
    const s32 ny0 = p.ny;
    if (nx >= 1 && p.pColumns) {
        const f32 inv = 1.0f / static_cast<f32>(nx);
        const f32 stepA = a * inv;
        f32 prev = 0.0f;
        f32 next = inv;
        for (s32 i = 0; i < nx; ++i) {
            const f32 u0 = stepA + prev;
            const f32 u1 = next - stepA;
            const f32 nyDiff = nc1y - nc0y;
            const f32 fyDiff = fc1y - fc0y;
            const f32 fxDiff = fc2x - fc1x;
            const f32 nxDiff = nc2x - nc1x;
            const f32 zDiff = nc1z - fc1z;

            const f32 nx0 = nc1x + nxDiff * u0;
            const f32 fx0 = fc1x + fxDiff * u0;
            const f32 nx1 = nc1x + nxDiff * u1;
            const f32 fx1 = fc1x + fxDiff * u1;

            const f32 dy0 = nc0y - fc0y;
            const f32 dy1 = (nc0y + nyDiff) - fc0y;
            const f32 dx0 = nx0 - fx0;
            const Normal3 n1 = Normalize((dy0 - dy1) * zDiff, 0.0f, dx0 * (dy1 - dy0));

            const f32 dy0b = nc0y - (fc0y + fyDiff);
            const f32 dy1b = (nc0y + nyDiff) - (fc0y + fyDiff);
            const f32 dx1 = nx1 - fx1;
            const Normal3 n2 = Normalize((dy1b - dy0b) * zDiff, 0.0f, dx1 * (dy0b - dy1b));

            GridProjEntry& e = p.pColumns[ClampIndex(static_cast<u64>(i), p.columnCount)];
            e.t[0] = nx0;
            e.t[1] = nx1;
            e.t[2] = fx0;
            e.t[3] = fx1;
            StorePlane(e.planeA, n1, nc0y, nx0, nc1z);
            StorePlane(e.planeB, n2, nc0y + nyDiff, nx1, nc1z);

            prev = next;
            next += inv;
        }
    }

    const s32 ny = p.ny;
    if (ny >= 1 && p.pRows) {
        const f32 inv = 1.0f / static_cast<f32>(ny0);
        const f32 stepA = a * inv;
        f32 cur = 1.0f;
        for (s32 j = 0; j < ny; ++j) {
            const f32 u0 = cur - stepA;
            cur -= inv;
            const f32 u1 = cur + stepA;

            const f32 nyDiff = nc1y - nc0y;
            const f32 fyDiff = fc1y - fc0y;
            const f32 nxDiff = nc2x - nc1x;
            const f32 fxDiff = fc2x - fc1x;
            const f32 zDiff = nc1z - fc1z;

            const f32 nyTop = nc0y + nyDiff * u0;
            const f32 fyTop = fc0y + fyDiff * u0;
            const f32 nyBot = nc0y + nyDiff * u1;
            const f32 fyBot = fc0y + fyDiff * u1;

            const f32 dyTop = nyTop - fyTop;
            const f32 dxA = nc1x - fc1x;
            const f32 dxB = (nc1x + nxDiff) - fc1x;
            const Normal3 n1 = Normalize(0.0f, zDiff * (dxB - dxA), dyTop * (dxA - dxB));

            const f32 dyBot = nyBot - fyBot;
            const f32 dxAb = nc1x - (fc1x + fxDiff);
            const f32 dxBb = (nc1x + nxDiff) - (fc1x + fxDiff);
            const Normal3 n2 = Normalize(0.0f, zDiff * (dxAb - dxBb), dyBot * (dxBb - dxAb));

            GridProjEntry& e = p.pRows[ClampIndex(static_cast<u64>(j), p.rowCount)];
            e.t[0] = nyTop;
            e.t[1] = nyBot;
            e.t[2] = fyTop;
            e.t[3] = fyBot;
            StorePlane(e.planeA, n1, nyTop, nc1x, nc1z);
            StorePlane(e.planeB, n2, nyBot, nc1x + nxDiff, nc1z);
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
    const f32 cullNear = (o.cullNear < 0.0f || std::isnan(o.cullNear)) ? nearB : o.cullNear;
    const f32 markNear = (o.markNear < 0.0f || std::isnan(o.markNear)) ? nearB : o.markNear;
    const f32 depthFloor =
        (o.depthFloor >= 0.0f && (o.flags & GridOccluderFlag::kDepthFloor) != 0) ? o.depthFloor : nearB;
    const f32 thickness = (o.thickness < 0.0f || std::isnan(o.thickness)) ? 1.0f : invRange * o.thickness;
    u32 coveredCount = 0;

    if (o.producerProj.ny >= 1 && o.producerProj.nx >= 1 && cells && o.pGridAbs && o.pGridNegative) {
        auto mulRow = [&](const f32 r[4], const f32 m0[4], const f32 m1[4], const f32 m2[4], f32 out[4]) {
            for (s32 k = 0; k < 4; ++k) {
                out[k] = (k == 3 ? r[3] : 0.0f) + m0[k] * r[0] + m1[k] * r[1] + m2[k] * r[2];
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
                    b.minZ = std::fmin(o.current.farZ, FLT_MAX);
                    b.maxZ = std::fmax(o.current.farZ, -FLT_MAX);
                } else {
                    b = {FLT_MAX, FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX, -FLT_MAX};
                    ProjectSlabFace(rows, colEntry, rowEntry, nearA, rangeA, g, true, false, b);
                    ProjectSlabFace(rows, colEntry, rowEntry, nearA, rangeA, u2, true, false, b);
                }

                if (!(b.minZ < cullNear)) {
                    const u32 nearFlag = (b.minZ > markNear || std::isnan(b.minZ) || std::isnan(markNear)) ? 0u : markBit;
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

                const bool curValid = (o.maxDepth >= 0.0f) && !(o.minDepth < 0.0f || std::isnan(o.minDepth));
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

    const f32 invN = (H * W) != 0 ? (1.0f / static_cast<f32>(H * W)) : 0.0f;
    o.stats[0] = static_cast<f32>(nFullFar) * invN;
    o.stats[1] = static_cast<f32>(nPartial) * invN;
    o.stats[2] = 0.0f;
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
                    if (!(s.minDepth < 0.0f || std::isnan(s.minDepth)) && !(s.maxDepth < 0.0f || std::isnan(s.maxDepth))) {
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

void BuildGridOccluder(const GridDepthBuffer& dbx, GridOccluder& o, const OccluderTimer* pTimer) {
    if ((dbx.state & GridStateValid) == 0) {
        o.flags &= ~GridOccluderFlag::kGridValid;
    } else {
        o.flags |= GridOccluderFlag::kGridValid;
        o.producerProj.nx = dbx.gridWidth;
        o.producerProj.ny = dbx.gridHeight;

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
        f.view = dbx.view;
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

        nn::util::MatrixInverse(&f.inverseView, dbx.view);
        for (s32 c = 0; c < 4; ++c) {
            f.view44.m[c][0] = dbx.view.m[0][c];
            f.view44.m[c][1] = dbx.view.m[1][c];
            f.view44.m[c][2] = dbx.view.m[2][c];
            f.view44.m[c][3] = (c == 3) ? 1.0f : 0.0f;
        }

        f.SetFromProjection(dbx.nearZ, dbx.farZ, dbx.fovy, dbx.aspect, dbx.projection, dbx.offset);
        nn::util::CopyMemory(reinterpret_cast<u8*>(&o.producer) + kFrustumCopyBegin,
                             reinterpret_cast<const u8*>(&f) + kFrustumCopyBegin,
                             kFrustumCopyEnd - kFrustumCopyBegin);

        const s32 n = dbx.gridHeight * dbx.gridWidth;
        if (dbx.pGrid && o.pGridAbs && o.pGridNegative) {
            for (s32 i = 0; i < n; ++i) {
                const f32 g = dbx.pGrid[i].depth;
                o.pGridAbs[i] = g < 0.0f ? -g : g;
                o.pGridNegative[i] = g < 0.0f ? 1u : 0u;
            }
        }
    }

    if (dbx.pCamera) {
        BuildOccluderCpuObjects(o, *dbx.pCamera, pTimer);
    }
}

void StageDepthGrid(const GridOccluder& o, DepthGridStaging& staging) {
    if ((o.flags & 0x21u) != 1u) {
        staging.width = 1;
        staging.height = 1;
        staging.invWidth = 1.0f;
        staging.invHeight = 1.0f;
        staging.cells[0] = o.current.farZ;
        return;
    }

    const s32 w = o.currentProj.nx;
    const s32 h = o.currentProj.ny;
    staging.width = w;
    staging.height = h;
    staging.invWidth = w > 0 ? 1.0f / static_cast<f32>(w) : 0.0f;
    staging.invHeight = h > 0 ? 1.0f / static_cast<f32>(h) : 0.0f;
    if (w < 1 || h < 1 || !o.pCells) return;

    u32 dst = 0;
    for (s32 j = 0; j < h; ++j) {
        for (s32 i = 0; i < w; ++i) {
            if (dst >= DepthGridMaxCells) return;
            const GridCell& c = o.pCells[j * w + i];
            staging.cells[dst++] = (c.flags & 3u) == 0 ? c.depth : o.current.farZ;
        }
    }
}

namespace {

inline f32 MinNan(f32 a, f32 b) {
    if (a != a) return a;
    if (b != b) return b;
    return a < b ? a : b;
}

inline f32 MaxNan(f32 a, f32 b) {
    if (a != a) return a;
    if (b != b) return b;
    return a > b ? a : b;
}

inline f32 SelAbs(f32 v) {
    return !(v >= 0.0f) ? -v : v;
}

inline s32 SubWrap(s32 a, s32 b) {
    return static_cast<s32>(static_cast<u32>(a) - static_cast<u32>(b));
}

inline s32 MaxZero(s32 a) {
    return a < 0 ? 0 : a;
}

}  // namespace

void CalcOccluderRectPoints(const GridOccluder& occ, OccluderRect& rect, const nn::util::Float3* pPoints, s32 count) {
    constexpr f32 kFloatMax = std::numeric_limits<f32>::max();
    f32 minX = kFloatMax;
    f32 minY = kFloatMax;
    f32 maxX = -kFloatMax;
    f32 maxY = -kFloatMax;

    if (count >= 1) {
        const f32 floor = occ.currentProj.nearZ;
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

    const s32 iyMax = TruncateToS32(std::fma(occ.currentProj.scaleY, maxY, occ.currentProj.offsetY));
    const s32 ixMin = TruncateToS32(std::fma(occ.currentProj.scaleX, minX, occ.currentProj.offsetX));
    const s32 ixMax = TruncateToS32(std::fma(occ.currentProj.scaleX, maxX, occ.currentProj.offsetX));
    const s32 iyMin = TruncateToS32(std::fma(occ.currentProj.scaleY, minY, occ.currentProj.offsetY));

    const s32 h = static_cast<s32>(occ.currentProj.nyMinus1);
    const s32 w = static_cast<s32>(occ.currentProj.nxMinus1);
    rect.x0 = MaxZero(ixMin);
    rect.y0 = MaxZero(SubWrap(h, iyMax));
    rect.x1 = ixMax < w ? ixMax : w;
    const s32 y1 = SubWrap(h, iyMin);
    rect.y1 = y1 < h ? y1 : h;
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

    if (static_cast<OccluderProjectionMode>(occ.projectionMode) == OccluderProjectionMode::kPerspective) {
        const f32 z = viewSphere.center.z;
        const f32 farDepth = r - z;
        const f32 nearDepth = -z - r;
        const f32 depthFloor = occ.currentProj.nearZ > nearDepth ? occ.currentProj.nearZ : nearDepth;
        const f32 invFar = 1.0f / farDepth;
        const f32 invNear = 1.0f / depthFloor;

        const f32 xm = viewSphere.center.x - r;
        const f32 ym = viewSphere.center.y - r;
        const f32 xp = viewSphere.center.x + r;
        const f32 yp = viewSphere.center.y + r;

        const f32 xmax = MaxNan(invFar * xp, invNear * xp);
        const f32 ymax = MaxNan(invFar * yp, invNear * yp);
        const f32 xmin = MinNan(invFar * xm, invNear * xm);
        const f32 ymin = MinNan(invFar * ym, invNear * ym);

        const s32 ixMax = TruncateToS32(xmax * occ.currentProj.scaleX + occ.currentProj.offsetX);
        const s32 iyMax = TruncateToS32(ymax * occ.currentProj.scaleY + occ.currentProj.offsetY);
        const s32 ixMin = TruncateToS32(xmin * occ.currentProj.scaleX + occ.currentProj.offsetX);
        const s32 iyMin = TruncateToS32(ymin * occ.currentProj.scaleY + occ.currentProj.offsetY);

        const s32 h = static_cast<s32>(occ.currentProj.nyMinus1);
        const s32 w = static_cast<s32>(occ.currentProj.nxMinus1);
        rect.x0 = MaxZero(ixMin);
        rect.y0 = MaxZero(SubWrap(h, iyMax));
        rect.x1 = ixMax < w ? ixMax : w;
        const s32 y1 = SubWrap(h, iyMin);
        rect.y1 = y1 < h ? y1 : h;
    }

    return TestOccluderRect(occ, rect, nearestDepth);
}

bool IsOccluderBoxOccluded(const GridOccluder& occ, const sead::CullBox& box) {
    const f32 cx = 0.5f * (box.min.x + box.max.x);
    const f32 cy = (box.min.y + box.max.y) * 0.5f;
    const f32 cz = (box.min.z + box.max.z) * 0.5f;
    const f32 hx0 = 0.5f * (box.max.x - box.min.x);
    const f32 hy0 = (box.max.y - box.min.y) * 0.5f;
    const f32 hz0 = (box.max.z - box.min.z) * 0.5f;

    const auto& r = occ.current.view.m;
    const f32 zc = r[2][3] + std::fma(r[2][2], cz, std::fma(r[2][0], cx, r[2][1] * cy));
    const f32 ext = SelAbs(hz0 * r[2][2]) + (SelAbs(r[2][0] * hx0) + SelAbs(r[2][1] * hy0));
    const f32 nearest = -zc - ext;
    if (nearest < occ.minDepth) return false;

    const f32 vx = r[0][3] + std::fma(r[0][2], cz, std::fma(r[0][0], cx, cy * r[0][1]));
    const f32 vy = r[1][3] + std::fma(r[1][2], cz, std::fma(r[1][0], cx, cy * r[1][1]));

    OccluderRect rect{};
    if (occ.cornerPoints == 1u) {
        const f32 centre[3] = {vx, vy, zc};
        nn::util::Float3 pts[8] = {};
        for (s32 k = 0; k < 8; ++k) {
            const bool px = (k & 4) != 0;
            const bool py = (k & 2) != 0;
            const bool pz = (k & 1) != 0;
            f32 p[3] = {};
            for (s32 row = 0; row < 3; ++row) {
                const f32 yy = hy0 * r[row][1];
                const f32 inner = py ? yy : -yy;
                const f32 a = std::fma(px ? r[row][0] : -r[row][0], hx0, inner);
                const f32 c = std::fma(pz ? r[row][2] : -r[row][2], hz0, a);
                p[row] = c + centre[row];
            }
            pts[k] = {p[0], p[1], p[2]};
        }
        CalcOccluderRectPoints(occ, rect, pts, 8);
    } else {
        const f32 hx = (SelAbs(hx0 * r[0][0]) + SelAbs(hy0 * r[0][1])) + SelAbs(hz0 * r[0][2]);
        const f32 hy = (SelAbs(hx0 * r[1][0]) + SelAbs(hy0 * r[1][1])) + SelAbs(hz0 * r[1][2]);
        const f32 floor = occ.currentProj.nearZ > nearest ? occ.currentProj.nearZ : nearest;
        const f32 farDepth = ext - zc;
        const f32 xm = vx - hx;
        const f32 ym = vy - hy;
        const f32 xp = vx + hx;
        const f32 yp = vy + hy;
        const f32 invFar = 1.0f / farDepth;
        const f32 invFloor = 1.0f / floor;
        const f32 xmin = MinNan(invFar * xm, invFloor * xm);
        const f32 ymin = MinNan(invFar * ym, invFloor * ym);
        const f32 xmax = MaxNan(invFar * xp, invFloor * xp);
        const f32 ymax = MaxNan(invFar * yp, invFloor * yp);
        const s32 ixMin = TruncateToS32(std::fma(xmin, occ.currentProj.scaleX, occ.currentProj.offsetX));
        const s32 iyMin = TruncateToS32(std::fma(ymin, occ.currentProj.scaleY, occ.currentProj.offsetY));
        const s32 ixMax = TruncateToS32(std::fma(xmax, occ.currentProj.scaleX, occ.currentProj.offsetX));
        const s32 iyMax = TruncateToS32(std::fma(ymax, occ.currentProj.scaleY, occ.currentProj.offsetY));
        const s32 h = static_cast<s32>(occ.currentProj.nyMinus1);
        const s32 w = static_cast<s32>(occ.currentProj.nxMinus1);
        rect.x0 = MaxZero(ixMin);
        rect.y0 = MaxZero(SubWrap(h, iyMax));
        rect.x1 = ixMax < w ? ixMax : w;
        const s32 y1 = SubWrap(h, iyMin);
        rect.y1 = y1 < h ? y1 : h;
    }

    return TestOccluderRect(occ, rect, nearest) == 1u;
}

}  // namespace gsys
