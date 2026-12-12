// The sun shadow's cull class functions as the cull reads them: which cascades a box or a sphere falls in.
#include "gsys/gsys_SunShadow.h"

namespace gsys {

namespace {

/// A function of the game's image as its code pointer
engine::GuestCode ImageCode(const u32* pCode) { return engine::GuestCode{reinterpret_cast<u64>(pCode)}; }

/// The object a pointer to member calls (its adjustment), and its function (the object's vtable slot when it is
/// virtual)
const SunShadow* AdjustedShadow(const SunShadow& shadow, const ShadowCullTest& test) {
    return reinterpret_cast<const SunShadow*>(reinterpret_cast<const u8*>(&shadow) + (test.adjust >> 1));
}
engine::GuestCode TestCode(const SunShadow* pShadow, const ShadowCullTest& test) {
    if ((test.adjust & 1) == 0) return test.code;
    const u8* pVtable = *reinterpret_cast<const u8* const*>(pShadow);
    return *reinterpret_cast<const engine::GuestCode*>(pVtable + static_cast<u64>(test.code));
}

/// The box (min, max) is inside the cascade's planes: no plane has the corner nearest along its normal outside
bool IsBoxInsideCascade(const ShadowCascadePlanes& cascade, const f32 box[6]) {
    const f32* lo = box;
    const f32* hi = box + 3;
    for (s32 p = 0; p < cascade.planeCount; ++p) {
        const f32* plane = cascade.planes[p < MaxCascadePlanes ? p : 0];
        const f32 x = plane[0] > 0.0f ? lo[0] : hi[0];
        const f32 y = plane[1] > 0.0f ? lo[1] : hi[1];
        const f32 z = plane[2] > 0.0f ? lo[2] : hi[2];
        if (plane[0] * x + plane[1] * y + plane[2] * z > plane[3]) return false;
    }
    return true;
}

/// The sphere is inside the cascade's planes: no plane has it farther out than its radius
bool IsSphereInsideCascade(const ShadowCascadePlanes& cascade, const f32 sphere[4]) {
    for (s32 p = 0; p < cascade.planeCount; ++p) {
        const f32* plane = cascade.planes[p < MaxCascadePlanes ? p : 0];
        const f32 d = plane[0] * sphere[0] + plane[1] * sphere[1] + plane[2] * sphere[2] - plane[3];
        if (sphere[3] < d) return false;
    }
    return true;
}

}  // namespace

u32 SunShadow::TestBoxPlanes(const f32 box[6], u32 skipMask) const {
    u32 cascades = 0;
    for (s32 c = 0; c < cascadeCount; ++c) {
        const u32 bit = 1u << (c & 31);
        if ((skipMask & bit) != 0) continue;
        if (IsBoxInsideCascade(GetRecord(c).planes, box)) cascades |= bit;
    }
    return cascades;
}

u32 SunShadow::TestSpherePlanes(const f32 sphere[4], u32 skipMask) const {
    if (cascadeCount < 1 || sphere[3] <= 0.0f) return 0;
    u32 cascades = 0;
    for (s32 c = 0; c < cascadeCount; ++c) {
        const u32 bit = 1u << (c & 31);
        if ((skipMask & bit) != 0) continue;
        if (IsSphereInsideCascade(GetRecord(c).planes, sphere)) cascades |= bit;
    }
    return cascades;
}

u32 SunShadow::TestBox(const f32 box[6], u32 arg, u32 skipMask) const {
    const SunShadow* pShadow = AdjustedShadow(*this, boxTest);
    const engine::GuestCode code = TestCode(pShadow, boxTest);
    if (code == ImageCode(s_SunShadowBoxPlanes)) return pShadow->TestBoxPlanes(box, skipMask);
    return CallShadowBoxTest(code, pShadow, box, arg, skipMask);
}

u32 SunShadow::TestSphere(const f32 sphere[4], u32 arg, u32 skipMask) const {
    const SunShadow* pShadow = AdjustedShadow(*this, sphereTest);
    const engine::GuestCode code = TestCode(pShadow, sphereTest);
    if (code == ImageCode(s_SunShadowSpherePlanes)) return pShadow->TestSpherePlanes(sphere, skipMask);
    return CallShadowSphereTest(code, pShadow, sphere, arg, skipMask);
}

void SunShadow::SetCullTests() {
    switch (boundingCalcType) {
    case ShadowBoundingCalcType::PlanesOnly:
        boxTest = {ImageCode(s_SunShadowBoxPlanes)};
        sphereTest = {ImageCode(s_SunShadowSpherePlanes)};
        break;
    case ShadowBoundingCalcType::Type0:
        boxTest = {ImageCode(s_SunShadowBoxBounds)};
        sphereTest = {ImageCode(s_SunShadowSphereBounds)};
        break;
    case ShadowBoundingCalcType::Type1:
        if (hasLightFit == 1) {
            boxTest = {ImageCode(s_SunShadowBoxLightFit)};
            sphereTest = {ImageCode(s_SunShadowSphereLightFit)};
        } else {
            boxTest = {ImageCode(s_SunShadowBoxRecordBounds)};
            sphereTest = {ImageCode(s_SunShadowSphereRecordBounds)};
        }
        break;
    default:
        boxTest = {ImageCode(s_SunShadowBoxAll)};
        sphereTest = {ImageCode(s_SunShadowSphereAll)};
        break;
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

u32 SunShadowModule::TestCascadeBox(f32 screenSize, u32 view, const f32 box[6], u32 castMask, u32 arena) const {
    const SunShadow& shadow = GetShadow(view);
    return shadow.TestBox(box, arena, CalcCascadeSkipMask(shadow, screenSize, castMask));
}

u32 SunShadowModule::TestCascadeSphere(f32 screenSize, u32 view, const f32 sphere[4], u32 castMask, u32 arena) const {
    const SunShadow& shadow = GetShadow(view);
    return shadow.TestSphere(sphere, arena, CalcCascadeSkipMask(shadow, screenSize, castMask));
}

}  // namespace gsys
