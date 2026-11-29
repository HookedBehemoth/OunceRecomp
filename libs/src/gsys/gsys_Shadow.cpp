#include "gsys/gsys_Shadow.h"

#include <cfloat>
#include <cmath>
#include <limits>

#include "nn/util/util_Memory.h"

namespace gsys {

namespace {

void BuildBoxCorners(nn::util::Float3 corners[8], const ShadowBox& b) {
    corners[0] = {b.min.x, b.min.y, b.min.z};
    corners[1] = {b.max.x, b.min.y, b.min.z};
    corners[2] = {b.max.x, b.min.y, b.max.z};
    corners[3] = {b.min.x, b.min.y, b.max.z};
    corners[4] = {b.min.x, b.max.y, b.min.z};
    corners[5] = {b.max.x, b.max.y, b.min.z};
    corners[6] = {b.max.x, b.max.y, b.max.z};
    corners[7] = {b.min.x, b.max.y, b.max.z};
}

const nn::util::Float3& CornerAt(const nn::util::Float3 corners[8], s32 k) {
    return corners[k >= 0 && k < 8 ? k : 0];
}

void PushVertex(ShadowBodyPolygon& poly, const nn::util::Float3& v) {
    const u32 old = static_cast<u32>(poly.count);
    poly.count = static_cast<s32>(old + 1u);
    const u32 idx = old < poly.capacity ? old : 0u;
    poly.pVertices[idx] = v;
}

ShadowBodyPolygon* TakePolygon(ShadowBodyPolygonList& list) {
    const u32 c = static_cast<u32>(list.count);
    const u32 idx = c < list.capacity ? c : 0u;
    ShadowBodyPolygon* p = list.ppItems[idx];
    nn::util::FillMemory(p->pVertices, 0, static_cast<usize>(p->capacity) * sizeof(nn::util::Float3));
    p->count = 0;
    list.count += 1;
    return p;
}

f32 PlaneDistance(const nn::util::Float4& plane, const nn::util::Float3& v) {
    return (plane.x * v.x + plane.y * v.y + plane.z * v.z) - plane.w;
}

bool LeZero(f32 x) { return !(x > 0.0f); }
bool HiZero(f32 x) { return x > 0.0f || std::isnan(x); }

void PushCrossing(ShadowBodyPolygon& out,
                  ShadowBodyPolygon& cut,
                  const nn::util::Float3& a,
                  const nn::util::Float3& b,
                  f32 t) {
    const nn::util::Float3 p = {
        a.x + (b.x - a.x) * t,
        a.y + (b.y - a.y) * t,
        a.z + (b.z - a.z) * t,
    };
    PushVertex(out, p);
    PushVertex(cut, p);
}

s32 FindPointIndex(const ShadowBodyPolygon& poly, const nn::util::Float3& p, f32 epsilon) {
    const s32 n = poly.count;
    if (n < 1) return -1;
    const f32 neg = -epsilon;
    for (u32 i = 0; i < static_cast<u32>(n); ++i) {
        const nn::util::Float3& v = poly.pVertices[i < poly.capacity ? i : 0u];
        const f32 dx = v.x - p.x;
        const f32 dy = v.y - p.y;
        const f32 dz = v.z - p.z;
        if (dx >= neg && dx <= epsilon && dy >= neg && dy <= epsilon && dz >= neg && dz <= epsilon) {
            return static_cast<s32>(i);
        }
    }
    return -1;
}

s32 TakeMatchingSegment(ShadowBodyPolygonList& segments, const nn::util::Float3& p, f32 epsilon) {
    const s32 n = segments.count;
    if (n < 1) return -1;
    const u32 last = static_cast<u32>(n) - 1u;
    const u32 cap = segments.capacity;
    for (u32 w = static_cast<u32>(n) + 1u; w >= 2u; --w) {
        const u32 k0 = w - 2u;
        const u32 k = k0 < cap ? k0 : 0u;
        ShadowBodyPolygon* s = segments.ppItems[k];
        if (s->count == 2) {
            const s32 r = FindPointIndex(*s, p, epsilon);
            if (r >= 0) {
                const u32 lastIdx = last < cap ? last : 0u;
                segments.ppItems[k] = segments.ppItems[lastIdx];
                segments.ppItems[lastIdx] = s;
                return r;
            }
        }
    }
    return -1;
}

bool BuildCapPolygon(ShadowBody& body, ShadowBodyPolygonList& list, f32 epsilon) {
    ShadowBodyPolygonList& segs = body.segments;
    const s32 n = segs.count;
    if (n < 3) return false;
    const u32 cap = segs.capacity;
    u32 w = static_cast<u32>(n) - 1u;
    while (true) {
        if (static_cast<s32>(w + 1u) <= 1) {
            segs.count = 1;
            return false;
        }
        const u32 k = w < cap ? w : 0u;
        --w;
        if (segs.ppItems[k]->count == 2) break;
    }
    segs.count = static_cast<s32>(w + 2u);
    if (w == 0u || list.count > 15) return false;

    ShadowBodyPolygon* pCap = TakePolygon(list);
    {
        const u32 si = static_cast<u32>(segs.count) - 1u;
        const ShadowBodyPolygon* s = segs.ppItems[si < segs.capacity ? si : 0u];
        PushVertex(*pCap, s->pVertices[0]);
        PushVertex(*pCap, s->pVertices[s->capacity > 1u ? 1u : 0u]);
    }
    const s32 c0 = segs.count;
    segs.count = static_cast<s32>(static_cast<u32>(c0) - 1u);
    if (c0 >= 2) {
        s32 c = 0;
        do {
            const u32 li = static_cast<u32>(pCap->count) - 1u;
            const nn::util::Float3& last = pCap->pVertices[li < pCap->capacity ? li : 0u];
            const s32 r = TakeMatchingSegment(segs, last, epsilon);
            if (r >= 0) {
                const u32 si = static_cast<u32>(segs.count) - 1u;
                const ShadowBodyPolygon* s = segs.ppItems[si < segs.capacity ? si : 0u];
                const u32 e = ~static_cast<u32>(r) & 1u;
                PushVertex(*pCap, s->pVertices[e < s->capacity ? e : 0u]);
            }
            c = segs.count;
            segs.count = static_cast<s32>(static_cast<u32>(c) - 1u);
        } while (static_cast<s64>(c) - 1 > 0);
    }
    pCap->count -= 1;
    return true;
}

}  // namespace

nn::util::MatrixRowMajor4x4f MultiplyProjView(const nn::util::MatrixRowMajor4x4f& proj,
                                              const nn::util::MatrixRowMajor4x3f& view) {
    nn::util::MatrixRowMajor4x4f out{};
    for (s32 r = 0; r < 4; ++r) {
        for (s32 c = 0; c < 4; ++c) {
            f32 acc = view.m[0][c] * proj.m[r][0];
            acc += view.m[1][c] * proj.m[r][1];
            acc += view.m[2][c] * proj.m[r][2];
            out.m[r][c] = acc + (c == 3 ? proj.m[r][3] : 0.0f);
        }
    }
    return out;
}

void CalcShadowCascadeWords(const ShadowCascadeWordsInput& in, ShadowCascadeWords& out) {
    if (!in.enabled) {
        for (s32 k = 0; k < 4; ++k) out.matrices[k] = in.defaultIdentity;
        out.texel = in.defaultTexel;
        out.splits = {0.0f, FLT_MAX, FLT_MAX, FLT_MAX};
        out.bias = {0.0f, 0.0f};
        return;
    }

    out.splits = {0.0f, FLT_MAX, FLT_MAX, FLT_MAX};
    f32 splitsArr[4] = {0.0f, FLT_MAX, FLT_MAX, FLT_MAX};
    for (s32 k = 0; k < 4; ++k) {
        if (k < in.cascadeCount && in.pTexMatrices && in.pCascadeNear) {
            const u32 ri = static_cast<u32>(k) < in.recordCount ? static_cast<u32>(k) : 0u;
            if (in.multiplyInverseView) {
                out.matrices[k] = MultiplyProjView(in.pTexMatrices[ri], in.view0Inverse);
            } else {
                out.matrices[k] = in.pTexMatrices[ri];
            }
            splitsArr[k] = in.pCascadeNear[k + 1] - in.splitOffset;
        } else {
            out.matrices[k] = in.defaultIdentity;
        }
    }
    out.splits = {splitsArr[0], splitsArr[1], splitsArr[2], splitsArr[3]};

    const f32 w = static_cast<f32>(in.mapWidth);
    const f32 h = static_cast<f32>(in.mapHeight);
    out.bias = {in.shadowBias / w, in.shadowBias / h};
    out.texel = {w, h, 1.0f / w, 1.0f / h};
}

nn::util::Float3 ProjectShadowPoint(const nn::util::MatrixRowMajor4x4f& m, const nn::util::Float3& p) {
    const f32 w = m.m[3][0] * p.x + m.m[3][1] * p.y + m.m[3][2] * p.z + m.m[3][3];
    const f32 rx = (m.m[0][0] / w) * p.x + (m.m[0][1] / w) * p.y + (m.m[0][2] / w) * p.z + (m.m[0][3] / w);
    const f32 ry = (m.m[1][0] / w) * p.x + (m.m[1][1] / w) * p.y + (m.m[1][2] / w) * p.z + (m.m[1][3] / w);
    const f32 rz = (m.m[2][0] / w) * p.x + (m.m[2][1] / w) * p.y + (m.m[2][2] / w) * p.z + (m.m[2][3] / w);
    return {rx, ry, rz};
}

ShadowBox CalcShadowBoxLightExtent(const nn::util::MatrixRowMajor4x3f& lightView,
                                   const s32 cornerMin[3],
                                   const s32 cornerMax[3],
                                   const ShadowBox& box) {
    nn::util::Float3 corners[8]{};
    BuildBoxCorners(corners, box);
    const auto dotRow = [&](s32 row, const nn::util::Float3& pt) -> f32 {
        return lightView.m[row][0] * pt.x + lightView.m[row][1] * pt.y +
               lightView.m[row][2] * pt.z + lightView.m[row][3];
    };
    ShadowBox out{};
    out.min.x = dotRow(0, CornerAt(corners, cornerMin[0]));
    out.min.y = dotRow(1, CornerAt(corners, cornerMin[1]));
    out.min.z = dotRow(2, CornerAt(corners, cornerMin[2]));
    out.max.x = dotRow(0, CornerAt(corners, cornerMax[0]));
    out.max.y = dotRow(1, CornerAt(corners, cornerMax[1]));
    out.max.z = dotRow(2, CornerAt(corners, cornerMax[2]));
    return out;
}

ShadowBox CalcShadowBoxProjectedExtent(const nn::util::MatrixRowMajor4x3f& lightView,
                                       const nn::util::MatrixRowMajor4x4f& lightProj,
                                       const ShadowBox& box) {
    const nn::util::MatrixRowMajor4x4f vp = MultiplyProjView(lightProj, lightView);
    nn::util::Float3 corners[8]{};
    BuildBoxCorners(corners, box);
    ShadowBox out{{FLT_MAX, FLT_MAX, FLT_MAX}, {-FLT_MAX, -FLT_MAX, -FLT_MAX}};
    const auto clamp1 = [](f32 s) -> f32 {
        const f32 t = s > 1.0f ? 1.0f : s;
        return s < -1.0f ? -1.0f : t;
    };
    for (s32 k = 0; k < 8; ++k) {
        const nn::util::Float3 p = ProjectShadowPoint(vp, corners[k]);
        const f32 qx = clamp1(p.x);
        const f32 qy = clamp1(p.y);
        const f32 qz = clamp1(p.z);
        if (out.min.x > qx) out.min.x = qx;
        if (out.min.y > qy) out.min.y = qy;
        if (out.min.z > qz) out.min.z = qz;
        if (out.max.x < qx) out.max.x = qx;
        if (out.max.y < qy) out.max.y = qy;
        if (out.max.z < qz) out.max.z = qz;
    }
    return out;
}

s32 IntersectSegmentPlane(const nn::util::Float3& a,
                          const nn::util::Float3& b,
                          const nn::util::Float4& plane,
                          f32* pOutT) {
    const f32 dx = b.x - a.x;
    const f32 dy = b.y - a.y;
    const f32 dz = b.z - a.z;
    const f32 num = plane.w - (plane.x * a.x + plane.y * a.y + plane.z * a.z);
    const f32 den = plane.x * dx + plane.y * dy + plane.z * dz;
    if (den == 0.0f) {
        if (!(num == 0.0f)) return 0;
        if (pOutT) *pOutT = 0.0f;
        return 3;
    }
    const f32 q = num / den;
    if (!(q >= 0.0f && q <= 1.0f)) return 0;
    if (pOutT) *pOutT = q;
    return 1;
}

void ClipShadowPolygon(ShadowBodyPolygon& out,
                       ShadowBodyPolygon& cut,
                       const ShadowBodyPolygon& in,
                       const nn::util::Float4& plane) {
    s32 count = in.count;
    if (count < 1) return;
    f32 dn = PlaneDistance(plane, in.pVertices[0]);
    u64 i = 0;
    do {
        const u32 cap = in.capacity;
        const f32 dp = dn;
        const u64 ci = i < static_cast<u64>(cap) ? i : 0u;
        ++i;
        const s32 i32 = static_cast<s32>(static_cast<u32>(i));
        const s32 q = count == 0 ? 0 : (count == -1 && i32 == std::numeric_limits<s32>::min()) ? std::numeric_limits<s32>::min() : i32 / count;
        const u32 j = static_cast<u32>(i32) - static_cast<u32>(q) * static_cast<u32>(count);
        const nn::util::Float3& next = in.pVertices[j < cap ? j : 0u];
        dn = PlaneDistance(plane, next);
        const nn::util::Float3& cur = in.pVertices[ci];
        if (!LeZero(dp) && !LeZero(dn)) {
            // both outside
        } else if (!HiZero(dp) && !HiZero(dn)) {
            PushVertex(out, next);
        } else if (!LeZero(dp) && !HiZero(dn)) {
            f32 t = 0.0f;
            if (IntersectSegmentPlane(cur, next, plane, &t) == 1) PushCrossing(out, cut, cur, next, t);
            PushVertex(out, next);
        } else if (!HiZero(dp) && !LeZero(dn)) {
            f32 t = 0.0f;
            if (IntersectSegmentPlane(cur, next, plane, &t) == 1) PushCrossing(out, cut, cur, next, t);
        }
        count = in.count;
    } while (static_cast<s64>(i) < static_cast<s64>(count));
}

void ClipShadowBodyPlane(ShadowBody& body, f32 epsilon, const nn::util::Float4& plane) {
    auto currentList = [&](u32 c) -> ShadowBodyPolygonList& { return c < 2u ? body.lists[c] : body.lists[0]; };
    u32 cur = body.current;
    body.segments.count = 0;
    if (currentList(cur).count >= 1) {
        u64 i = 0;
        while (true) {
            ShadowBodyPolygonList& other = body.lists[~cur & 1u];
            ShadowBodyPolygon* pOut = other.count > 15 ? nullptr : TakePolygon(other);
            if (body.segments.count >= 16) {
                cur = body.current;
                break;
            }
            ShadowBodyPolygon* pCut = TakePolygon(body.segments);
            cur = body.current;
            if (!pOut) break;
            const ShadowBodyPolygonList& in = currentList(cur);
            ClipShadowPolygon(*pOut, *pCut, *in.ppItems[i < static_cast<u64>(in.capacity) ? i : 0u], plane);
            cur = body.current;
            if (pOut->count == 0) {
                body.lists[~cur & 1u].count -= 1;
                body.segments.count -= 1;
            }
            ++i;
            if (!(static_cast<s64>(i) < static_cast<s64>(currentList(cur).count))) break;
        }
    }
    const bool built = BuildCapPolygon(body, body.lists[~cur & 1u], epsilon);
    const u32 c = body.current & 1u;
    u32 clear = c ^ 1u;
    if (built) {
        body.current = clear;
        clear = c;
    }
    body.lists[clear].count = 0;
}

}  // namespace gsys
