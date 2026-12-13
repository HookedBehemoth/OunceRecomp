#include "gsys/gsys_Occluder.h"
#include "nn/util/util_Vector.h"

namespace gsys {

namespace {

/// A slab plane's signed distance: the normal and the plane's offset along it
inline f32 CalcPlaneDistance(const f32 plane[4], const nn::util::Float3& point) {
    return plane[0] * point.x + plane[1] * point.y + plane[2] * point.z - plane[3];
}

inline const GridProjEntry& GetEntry(const GridProjEntry* pEntries, u32 count, s32 index) {
    return pEntries[static_cast<u32>(index) < count ? index : 0];
}

/// Drops the slabs at both ends of [first, last] that the sphere of this radius does not reach.
void TrimSlabs(const GridProjEntry* pEntries, u32 count, const nn::util::Float3& center, f32 radius, s32& first,
               s32& last) {
    s32 lo = first;
    for (; lo <= last; ++lo) {
        if (CalcPlaneDistance(GetEntry(pEntries, count, lo).planeB, center) < radius) break;
        first = lo + 1;
    }
    for (s32 hi = last; hi >= lo; --hi) {
        if (CalcPlaneDistance(GetEntry(pEntries, count, hi).planeA, center) < radius) break;
        last = hi - 1;
    }
}

}  // namespace

void CalcOccluderRectMode1(const GridProjSetup& proj, OccluderRect& rect, const nn::util::Float3& center, f32 radius) {
    // The sphere's extent seen from the view's origin: the corners one radius to the upper right and lower left, in
    // the plane across the line to its centre.
    nn::util::Float3 toEye = {-center.x, -center.y, -center.z};
    nn::util::VectorNormalize(&toEye, toEye);
    nn::util::Float3 right = nn::util::VectorCross({0.0f, 1.0f, 0.0f}, toEye);
    nn::util::VectorNormalize(&right, right);
    const nn::util::Float3 up = nn::util::VectorCross(toEye, right);
    const nn::util::Float3 side = nn::util::VectorCross(up, toEye);

    nn::util::Float3 offset = nn::util::VectorAdd(up, side);
    offset = nn::util::VectorMultiply(offset, radius);

    nn::util::Float3 corners[2];
    corners[0] = nn::util::VectorSubtract(center, offset);
    corners[1] = nn::util::VectorAdd(center, offset);
    CalcOccluderRectPoints(proj, rect, corners, 2);
}

void CalcOccluderRectMode2(const GridProjSetup& proj, OccluderRect& rect, const nn::util::Float3& center,
                           const nn::util::Float3& radius) {
    CalcOccluderRectPerspective(proj, rect, center, radius);
    if (rect.y0 == rect.y1 && rect.x0 == rect.x1) return;
    TrimSlabs(proj.pRows, proj.rowCount, center, radius.y, rect.y0, rect.y1);
    TrimSlabs(proj.pColumns, proj.columnCount, center, radius.x, rect.x0, rect.x1);
}

}  // namespace gsys
