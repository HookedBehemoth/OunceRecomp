#include "gsys/gsys_Shadow.h"
#include "nn/util/util_Math.h"

#include <cfloat>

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

f32 PlaneDistance(const nn::util::Float4& plane, const nn::util::Float3& v) {
    return plane.x * v.x + plane.y * v.y + plane.z * v.z - plane.w;
}

/// The crossing point of the edge a-b at t, added to the clipped polygon and to the cut segment.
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
    out.PushBack(p);
    cut.PushBack(p);
}

/// The index of the polygon's first vertex within epsilon of p on every axis, or -1.
s32 FindPointIndex(const ShadowBodyPolygon& poly, const nn::util::Float3& p, f32 epsilon) {
    for (s32 i = 0; i < poly.count; ++i) {
        const nn::util::Float3& v = poly.At(i);
        if (nn::util::math::fabs(v.x - p.x) <= epsilon && nn::util::math::fabs(v.y - p.y) <= epsilon && nn::util::math::fabs(v.z - p.z) <= epsilon) {
            return i;
        }
    }
    return -1;
}

/// Finds the last cut segment with an end at p, moves it to the back of the list and returns that end's index (0 or
/// 1), or -1.
s32 TakeMatchingSegment(ShadowBodyPolygonList& segments, const nn::util::Float3& p, f32 epsilon) {
    const s32 last = segments.count - 1;
    for (s32 k = last; k >= 0; --k) {
        ShadowBodyPolygon* s = segments.At(k);
        if (s->count != 2) continue;
        const s32 end = FindPointIndex(*s, p, epsilon);
        if (end >= 0) {
            segments.At(k) = segments.At(last);
            segments.At(last) = s;
            return end;
        }
    }
    return -1;
}

/// Chains the cut segments of a clip end to end into the cap polygon closing the body, added to list.
bool BuildCapPolygon(ShadowBody& body, ShadowBodyPolygonList& list, f32 epsilon) {
    ShadowBodyPolygonList& segments = body.segments;
    if (segments.count < 3) return false;

    // Drop the trailing polygons that cut nothing
    s32 last = segments.count - 1;
    while (last >= 1 && segments.At(last)->count != 2) --last;
    if (last < 1) {
        segments.count = 1;
        return false;
    }
    segments.count = last + 1;
    if (segments.count < 3) return false;
    if (list.count > 15) return false;

    ShadowBodyPolygon* pCap = list.PushNew();
    const ShadowBodyPolygon* first = segments.At(segments.count - 1);
    pCap->PushBack(first->At(0));
    pCap->PushBack(first->At(1));
    segments.count--;
    while (segments.count > 0) {
        const s32 end = TakeMatchingSegment(segments, pCap->At(pCap->count - 1), epsilon);
        if (end >= 0) {
            const ShadowBodyPolygon* next = segments.At(segments.count - 1);
            pCap->PushBack(next->At(1 - end));
        }
        segments.count--;
    }
    // The chain ends where it started
    pCap->count--;
    return true;
}

}  // namespace

ShadowBodyPolygon* ShadowBodyPolygonList::PushNew() {
    ShadowBodyPolygon* p = At(count);
    nn::util::FillMemory(p->pVertices, 0, p->capacity * sizeof(nn::util::Float3));
    p->count = 0;
    count++;
    return p;
}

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
    if (in.count < 1) return;
    f32 nextDistance = PlaneDistance(plane, in.At(0));
    for (s32 i = 0; i < in.count; ++i) {
        const nn::util::Float3& cur = in.At(i);
        const nn::util::Float3& next = in.At((i + 1) % in.count);
        const f32 curDistance = nextDistance;
        nextDistance = PlaneDistance(plane, next);
        // (a NaN distance is neither inside nor outside: the edge adds nothing)
        const bool curInside = curDistance <= 0.0f;
        const bool nextInside = nextDistance <= 0.0f;
        const bool curOutside = curDistance > 0.0f;
        const bool nextOutside = nextDistance > 0.0f;
        f32 t = 0.0f;
        if (curInside && nextInside) {
            out.PushBack(next);
        } else if (curOutside && nextInside) {
            if (IntersectSegmentPlane(cur, next, plane, &t) == 1) PushCrossing(out, cut, cur, next, t);
            out.PushBack(next);
        } else if (curInside && nextOutside) {
            if (IntersectSegmentPlane(cur, next, plane, &t) == 1) PushCrossing(out, cut, cur, next, t);
        }
    }
}

void ClipShadowBodyPlane(ShadowBody& body, f32 epsilon, const nn::util::Float4& plane) {
    body.segments.count = 0;
    for (s32 i = 0; i < body.CurrentList().count; ++i) {
        ShadowBodyPolygonList& other = body.OtherList();
        ShadowBodyPolygon* pOut = other.count > 15 ? nullptr : other.PushNew();
        if (body.segments.count >= 16) break;
        ShadowBodyPolygon* pCut = body.segments.PushNew();
        if (pOut == nullptr) break;
        ClipShadowPolygon(*pOut, *pCut, *body.CurrentList().At(i), plane);
        if (pOut->count == 0) {
            other.count--;
            body.segments.count--;
        }
    }

    const u32 otherIndex = (body.current + 1) % 2;
    if (BuildCapPolygon(body, body.lists[otherIndex], epsilon)) {
        body.lists[body.current % 2].count = 0;
        body.current = otherIndex;
    } else {
        body.lists[otherIndex].count = 0;
    }
}

}  // namespace gsys
