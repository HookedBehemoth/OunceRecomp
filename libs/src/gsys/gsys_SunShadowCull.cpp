// The sun shadow's cull class functions: which cascades a box or a sphere falls in, and the bounds they gather. The
// game picks a pair by the bounding calc type into SunShadow +0x1c0 / +0x1d0 and its cull calls through them; every
// reader of those is libs' (TestCascadeBox, CalcModelCascadeMaskBox / Sphere), so the pair is called directly and the
// fields are not written.
#include "gsys/gsys_SunShadow.h"

#include "nn/util/util_Math.h"

namespace gsys {

namespace {

constexpr ShadowBox kEmptyBox = {{FLT_MAX, FLT_MAX, FLT_MAX}, {-FLT_MAX, -FLT_MAX, -FLT_MAX}};

/// n·p as the game rounds it: (n.x p.x + n.y p.y) + n.z p.z, both sums fused
f32 PlaneDot(const nn::util::Float4& plane, const nn::util::Float3& p) {
    return nn::util::math::fma(plane.z, p.z, nn::util::math::fma(plane.x, p.x, plane.y * p.y));
}

/// The box grown to hold another
void MergeBox(ShadowBox* pMerged, const ShadowBox& box) {
    if (pMerged->min.x > box.min.x) pMerged->min.x = box.min.x;
    if (pMerged->min.y > box.min.y) pMerged->min.y = box.min.y;
    if (pMerged->min.z > box.min.z) pMerged->min.z = box.min.z;
    if (pMerged->max.x < box.max.x) pMerged->max.x = box.max.x;
    if (pMerged->max.y < box.max.y) pMerged->max.y = box.max.y;
    if (pMerged->max.z < box.max.z) pMerged->max.z = box.max.z;
}

/// The cascades (bit k: cascade k) not in skipMask whose record's planes hold the shape, each record passed to found in
/// cascade order
template <typename Shape, typename Found>
u32 FindCascades(const SunShadow& shadow, const Shape& shape, u32 skipMask, Found found) {
    u32 cascades = 0;
    for (s32 c = 0; c < shadow.cascadeCount; ++c) {
        const u32 bit = 1u << (c & 31);
        if ((skipMask & bit) != 0) continue;
        ShadowCascadeRecord& record = shadow.GetRecord(c);
        if (!record.planes.Contains(shape)) continue;
        found(record);
        cascades |= bit;
    }
    return cascades;
}

/// Every cascade not in skipMask
u32 AllCascades(const SunShadow& shadow, u32 skipMask) {
    u32 cascades = 0;
    for (s32 c = 0; c < shadow.cascadeCount; ++c) cascades |= (1u << (c & 31)) & ~skipMask;
    return cascades;
}

}  // namespace

bool ShadowCascadePlanes::Contains(const ShadowBox& box) const {
    for (s32 p = 0; p < planeCount; ++p) {
        const nn::util::Float4& plane = GetPlane(p);
        const nn::util::Float3 corner = {plane.x > 0.0f ? box.min.x : box.max.x, plane.y > 0.0f ? box.min.y : box.max.y,
                                         plane.z > 0.0f ? box.min.z : box.max.z};
        if (PlaneDot(plane, corner) > plane.w) return false;
    }
    return true;
}

bool ShadowCascadePlanes::Contains(const sead::Sphere3f& sphere) const {
    for (s32 p = 0; p < planeCount; ++p) {
        const nn::util::Float4& plane = GetPlane(p);
        if (sphere.radius < PlaneDot(plane, sphere.center) - plane.w) return false;
    }
    return true;
}

void ShadowCascadeRecord::MergeCasterBox(const ShadowBox& box, u32 k) {
    MergeBox(&boxes[k < 6 ? k : 0], box);
}

void ShadowCascadeRecord::MergeLightBox(const ShadowBox& box, u32 k) {
    MergeBox(&boxes[6 + (k < 6 ? k : 0)], box);
}

void ShadowCascadeRecord::CalcSphereBox(ShadowBox* pOut, const sead::Sphere3f& sphere) const {
    const nn::util::Float3& c = sphere.center;
    const f32 r = sphere.radius;
    *pOut = {{c.x - r, c.y - r, c.z - r}, {r + c.x, r + c.y, r + c.z}};
}

u32 SunShadow::TestBoxPlanes(const ShadowBox& box, u32 /*arena*/, u32 skipMask) const {
    return FindCascades(*this, box, skipMask, [](ShadowCascadeRecord&) {});
}

u32 SunShadow::TestSpherePlanes(const sead::Sphere3f& sphere, u32 /*arena*/, u32 skipMask) const {
    if (cascadeCount < 1 || sphere.radius <= 0.0f) return 0;
    return FindCascades(*this, sphere, skipMask, [](ShadowCascadeRecord&) {});
}

u32 SunShadow::TestBoxBounds(const ShadowBox& box, u32 arena, u32 skipMask) const {
    return FindCascades(*this, box, skipMask, [&](ShadowCascadeRecord& record) { record.MergeCasterBox(box, arena); });
}

u32 SunShadow::TestSphereBounds(const sead::Sphere3f& sphere, u32 arena, u32 skipMask) const {
    if (sphere.radius <= 0.0f) return 0;
    // (the sphere's box from the first cascade it is in)
    ShadowBox box = kEmptyBox;
    bool boxed = false;
    return FindCascades(*this, sphere, skipMask, [&](ShadowCascadeRecord& record) {
        if (!boxed) record.CalcSphereBox(&box, sphere);
        boxed = true;
        record.MergeCasterBox(box, arena);
    });
}

u32 SunShadow::TestBoxLightFit(const ShadowBox& box, u32 arena, u32 skipMask) const {
    ShadowBox lightBox = kEmptyBox;
    bool fitted = false;
    return FindCascades(*this, box, skipMask, [&](ShadowCascadeRecord& record) {
        if (!fitted) (record.*record.boxFunction)(&lightBox, box);
        fitted = true;
        record.MergeLightBox(lightBox, arena);
    });
}

u32 SunShadow::TestSphereLightFit(const sead::Sphere3f& sphere, u32 arena, u32 skipMask) const {
    if (sphere.radius <= 0.0f) return 0;
    ShadowBox lightBox = kEmptyBox;
    bool fitted = false;
    return FindCascades(*this, sphere, skipMask, [&](ShadowCascadeRecord& record) {
        if (!fitted) (record.*record.sphereFunction)(&lightBox, sphere);
        fitted = true;
        record.MergeLightBox(lightBox, arena);
    });
}

// (the game's code for these is the light fit's, instruction for instruction)
u32 SunShadow::TestBoxRecordBounds(const ShadowBox& box, u32 arena, u32 skipMask) const {
    return TestBoxLightFit(box, arena, skipMask);
}

u32 SunShadow::TestSphereRecordBounds(const sead::Sphere3f& sphere, u32 arena, u32 skipMask) const {
    return TestSphereLightFit(sphere, arena, skipMask);
}

u32 SunShadow::TestBoxAll(const ShadowBox& /*box*/, u32 /*arena*/, u32 skipMask) const {
    return AllCascades(*this, skipMask);
}

u32 SunShadow::TestSphereAll(const sead::Sphere3f& /*sphere*/, u32 /*arena*/, u32 skipMask) const {
    return AllCascades(*this, skipMask);
}

u32 SunShadow::TestBox(const ShadowBox& box, u32 arena, u32 skipMask) const {
    switch (boundingCalcType) {
    case ShadowBoundingCalcType::PlanesOnly:
        return TestBoxPlanes(box, arena, skipMask);
    case ShadowBoundingCalcType::Type0:
        return TestBoxBounds(box, arena, skipMask);
    case ShadowBoundingCalcType::Type1:
        return hasLightFit == 1 ? TestBoxLightFit(box, arena, skipMask) : TestBoxRecordBounds(box, arena, skipMask);
    default:
        return TestBoxAll(box, arena, skipMask);
    }
}

u32 SunShadow::TestSphere(const sead::Sphere3f& sphere, u32 arena, u32 skipMask) const {
    switch (boundingCalcType) {
    case ShadowBoundingCalcType::PlanesOnly:
        return TestSpherePlanes(sphere, arena, skipMask);
    case ShadowBoundingCalcType::Type0:
        return TestSphereBounds(sphere, arena, skipMask);
    case ShadowBoundingCalcType::Type1:
        return hasLightFit == 1 ? TestSphereLightFit(sphere, arena, skipMask)
                                : TestSphereRecordBounds(sphere, arena, skipMask);
    default:
        return TestSphereAll(sphere, arena, skipMask);
    }
}

u32 SunShadowModule::CalcCascadeSkipMask(const SunShadow& shadow, f32 screenSize, u32 castMask) const {
    u32 skip = ~castMask & 0xffu;
    for (s32 c = 0; c < shadow.cascadeCount; ++c) {
        const u32 bit = (1u << (c & 31)) & 0xffu;
        if ((skip & bit) == 0 && screenSize <= cascadeLimits[c].skipLimit) skip |= bit;
    }
    return skip;
}

u32 SunShadowModule::TestCascadeBox(f32 screenSize, u32 view, const ShadowBox& box, u32 arena, u32 castMask) const {
    const SunShadow& shadow = GetShadow(view);
    return shadow.TestBox(box, arena, CalcCascadeSkipMask(shadow, screenSize, castMask));
}

u32 SunShadowModule::TestCascadeSphere(f32 screenSize, u32 view, const sead::Sphere3f& sphere, u32 arena,
                                       u32 castMask) const {
    const SunShadow& shadow = GetShadow(view);
    return shadow.TestSphere(sphere, arena, CalcCascadeSkipMask(shadow, screenSize, castMask));
}

}  // namespace gsys
