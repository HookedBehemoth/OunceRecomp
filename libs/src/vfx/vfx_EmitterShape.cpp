#include "nn/vfx/vfx_EmitterShape.h"

#include <algorithm>
#include <cmath>

#include "nn/vfx/vfx_Emission.h"
#include "nn/vfx/vfx_EmitterInit.h"
#include "nn/vfx/vfx_Random.h"
#include "nn/vfx/vfx_System.h"

namespace nn::vfx {
namespace {

constexpr f32 kPi = 3.14159265358979323846f;
constexpr f32 kDegToRad = kPi / 180.0f;
constexpr f32 kRadToDeg = 180.0f / kPi;

nn::util::Float3 NormalizeOr(const nn::util::Float3& v, const nn::util::Float3& fallback) {
    const f32 lenSq = v.x * v.x + v.y * v.y + v.z * v.z;
    if (lenSq <= 0.0f) return fallback;
    const f32 inv = 1.0f / std::sqrt(lenSq);
    return {v.x * inv, v.y * inv, v.z * inv};
}

void AddJitter(nn::util::Float3* pOutPosition, Random* pRandom, f32 jitter) {
    const nn::util::Float3 unit = GetRandomUnitVector(pRandom);
    pOutPosition->x += jitter * unit.x;
    pOutPosition->y += jitter * unit.y;
    pOutPosition->z += jitter * unit.z;
}

nn::util::Float3 MulScale(const nn::util::Float3& a, const nn::util::Float3& b, const nn::util::Float4& c) {
    return {a.x * b.x * c.x, a.y * b.y * c.y, a.z * b.z * c.z};
}

f32 SampleArcAngleRad(Random* pRandom, bool isStartRandom, f32 batchRandom, f32 startArcDeg, f32 arcDeg) {
    const f32 baseDeg = isStartRandom ? (batchRandom * 2.0f * kPi * kRadToDeg) : startArcDeg;
    return (baseDeg + (pRandom->GetF32() - 0.5f) * arcDeg) * kDegToRad;
}

void CalcRingPosition(nn::util::Float3* pOutPosition, Random* pRandom, f32 sinA, f32 cosA,
                      const nn::util::Float3& scaledRadius, f32 jitter) {
    const nn::util::Float3 unit = GetRandomUnitVector(pRandom);
    pOutPosition->x = sinA * scaledRadius.x + jitter * unit.x;
    pOutPosition->y = jitter * unit.y;
    pOutPosition->z = cosA * scaledRadius.z + jitter * unit.z;
}

void CalcRingRim(nn::util::Float3* pOutPosition, nn::util::Float3* pOutDirection, EmitShapeInfo& info,
                 const nn::util::Float3& radius, const nn::util::Float3& shapeScale, f32 startArcDeg, f32 arcDeg,
                 bool isStartRandom, f32 jitter, nn::util::Float3* pOutTotalScale = nullptr) {
    const nn::util::Float4& emitterScale = info.pEmitterSet->GetVector2c0();
    const nn::util::Float3 totalScale = {shapeScale.x * emitterScale.x, shapeScale.y * emitterScale.y,
                                         shapeScale.z * emitterScale.z};
    if (pOutTotalScale != nullptr) *pOutTotalScale = totalScale;
    const f32 angle = SampleArcAngleRad(info.pRandom, isStartRandom, info.batchRandom, startArcDeg, arcDeg);
    const f32 sinA = std::sin(angle);
    const f32 cosA = std::cos(angle);
    const nn::util::Float3 scaledRadius = {radius.x * totalScale.x, radius.y * totalScale.y, radius.z * totalScale.z};
    CalcRingPosition(pOutPosition, info.pRandom, sinA, cosA, scaledRadius, jitter);
    *pOutDirection = NormalizeOr({sinA, 0.0f, cosA}, {0.0f, 0.0f, 0.0f});
}

void CalcDisc(nn::util::Float3* pOutPosition, nn::util::Float3* pOutDirection, EmitShapeInfo& info,
              const nn::util::Float3& radius, const nn::util::Float3& shapeScale, f32 startArcDeg, f32 arcDeg,
              bool isStartRandom, f32 voidRatioPct, f32 jitter, nn::util::Float3* pOutTotalScale = nullptr) {
    const nn::util::Float4& emitterScale = info.pEmitterSet->GetVector2c0();
    const nn::util::Float3 totalScale = {shapeScale.x * emitterScale.x, shapeScale.y * emitterScale.y,
                                         shapeScale.z * emitterScale.z};
    if (pOutTotalScale != nullptr) *pOutTotalScale = totalScale;
    const f32 angle = SampleArcAngleRad(info.pRandom, isStartRandom, info.batchRandom, startArcDeg, arcDeg);
    const f32 sinA = std::sin(angle);
    const f32 cosA = std::cos(angle);
    const f32 vr = voidRatioPct * 0.01f;
    const f32 u = info.pRandom->GetF32();
    const f32 rSq = u * (1.0f - vr * vr) + vr * vr;
    const f32 r = rSq > 0.0f ? std::sqrt(rSq) : 0.0f;
    const nn::util::Float3 scaledRadius = {radius.x * totalScale.x, radius.y * totalScale.y, radius.z * totalScale.z};
    CalcRingPosition(pOutPosition, info.pRandom, sinA * r, cosA * r, scaledRadius, jitter);

    if (scaledRadius.x * scaledRadius.x < 1e-6f) {
        *pOutDirection = {0.0f, 0.0f, cosA > 0.0f ? 1.0f : -1.0f};
    } else if (scaledRadius.z * scaledRadius.z < 1e-6f) {
        *pOutDirection = {sinA > 0.0f ? 1.0f : -1.0f, 0.0f, 0.0f};
    } else {
        *pOutDirection = NormalizeOr({scaledRadius.z * sinA, 0.0f, scaledRadius.x * cosA}, {0.0f, 0.0f, 0.0f});
    }
}

void RotateLatitudeAxis(nn::util::Float3* pVec, s32 axisType) {
    const nn::util::Float3 v = *pVec;
    switch (axisType) {
        case 0: break;
        case 1: *pVec = {v.x, -v.y, -v.z}; break;
        case 2: *pVec = {v.y, -v.x, v.z}; break;
        case 3: *pVec = {-v.y, v.x, v.z}; break;
        case 4: *pVec = {v.x, -v.z, v.y}; break;
        case 5: *pVec = {v.x, v.z, -v.y}; break;
        default: break;
    }
}

}  // namespace

// --- EmitterShapeCircleFillModule ---

bool EmitterShapeCircleFillModule::OnStart(ModuleStartInfo& info) {
    info.pEmitter->SetShapeType(1);
    FindFloat3(&m_pRadius, "EmitterRadius");
    FindFloat(&m_pArc, "EmitterShapeArc");
    FindFloat(&m_pStartArc, "EmitterShapeStartArc");
    FindBool(&m_pIsStartArcRandom, "IsEmitterShapeStartArcRandomEnabled");
    FindFloat3(&m_pShapeScale, "EmitterShapeScale");
    FindFloat(&m_pJitter, "EmissionPositionRandom");
    return m_pRadius && m_pArc && m_pStartArc && m_pIsStartArcRandom && m_pShapeScale && m_pJitter;
}

bool EmitterShapeCircleFillModule::OnEmitShape(nn::util::Float3* pOutPosition, nn::util::Float3* pOutDirection,
                                               EmitShapeInfo& info) {
    CalcRingRim(pOutPosition, pOutDirection, info, *m_pRadius, *m_pShapeScale, *m_pStartArc, *m_pArc,
                *m_pIsStartArcRandom != 0, *m_pJitter);
    return true;
}

// --- EmitterShapeDiscModule ---

bool EmitterShapeDiscModule::OnStart(ModuleStartInfo& info) {
    info.pEmitter->SetShapeType(3);
    FindFloat3(&m_pRadius, "EmitterRadius");
    FindFloat(&m_pArc, "EmitterShapeArc");
    FindFloat(&m_pStartArc, "EmitterShapeStartArc");
    FindBool(&m_pIsStartArcRandom, "IsEmitterShapeStartArcRandomEnabled");
    FindFloat(&m_pVoidRatio, "EmitterVoidRatio");
    FindFloat3(&m_pShapeScale, "EmitterShapeScale");
    FindFloat(&m_pJitter, "EmissionPositionRandom");
    return m_pRadius && m_pArc && m_pStartArc && m_pIsStartArcRandom && m_pVoidRatio && m_pShapeScale && m_pJitter;
}

bool EmitterShapeDiscModule::OnEmitShape(nn::util::Float3* pOutPosition, nn::util::Float3* pOutDirection,
                                         EmitShapeInfo& info) {
    CalcDisc(pOutPosition, pOutDirection, info, *m_pRadius, *m_pShapeScale, *m_pStartArc, *m_pArc,
             *m_pIsStartArcRandom != 0, *m_pVoidRatio, *m_pJitter);
    return true;
}

// --- EmitterShapeCircleModule ---

bool EmitterShapeCircleModule::OnStart(ModuleStartInfo& info) {
    info.pEmitter->SetShapeType(8);
    FindFloat3(&m_pRadius, "EmitterRadius");
    FindFloat(&m_pArc, "EmitterLongitudeShapeArc");
    FindFloat(&m_pStartArc, "EmitterStartArc");
    FindBool(&m_pIsStartArcRandom, "IsEmitterStartArcRandomEnabled");
    FindFloat3(&m_pScale, "EmitterScale");
    FindFloat(&m_pJitter, "EmissionPositionRandom");
    return m_pRadius && m_pArc && m_pStartArc && m_pIsStartArcRandom && m_pScale && m_pJitter;
}

bool EmitterShapeCircleModule::OnEmitShape(nn::util::Float3* pOutPosition, nn::util::Float3* pOutDirection,
                                           EmitShapeInfo& info) {
    nn::util::Float3 totalScale{};
    CalcRingRim(pOutPosition, pOutDirection, info, *m_pRadius, *m_pScale, *m_pStartArc, *m_pArc,
                *m_pIsStartArcRandom != 0, *m_pJitter, &totalScale);
    pOutPosition->y += m_pRadius->y * totalScale.y * info.pRandom->GetF32Signed();
    return true;
}

// --- EmitterShapeCylinderModule ---

bool EmitterShapeCylinderModule::OnStart(ModuleStartInfo& info) {
    info.pEmitter->SetShapeType(9);
    FindFloat3(&m_pRadius, "EmitterRadius");
    FindFloat(&m_pArc, "EmitterLongitudeShapeArc");
    FindFloat(&m_pStartArc, "EmitterStartArc");
    FindBool(&m_pIsStartArcRandom, "IsEmitterStartArcRandomEnabled");
    FindFloat(&m_pVoidRatio, "EmitterVoidRatio");
    FindFloat3(&m_pScale, "EmitterScale");
    FindFloat(&m_pJitter, "EmissionPositionRandom");
    return m_pRadius && m_pArc && m_pStartArc && m_pIsStartArcRandom && m_pVoidRatio && m_pScale && m_pJitter;
}

bool EmitterShapeCylinderModule::OnEmitShape(nn::util::Float3* pOutPosition, nn::util::Float3* pOutDirection,
                                             EmitShapeInfo& info) {
    nn::util::Float3 totalScale{};
    CalcDisc(pOutPosition, pOutDirection, info, *m_pRadius, *m_pScale, *m_pStartArc, *m_pArc,
             *m_pIsStartArcRandom != 0, *m_pVoidRatio, *m_pJitter, &totalScale);
    pOutPosition->y += m_pRadius->y * totalScale.y * info.pRandom->GetF32Signed();
    return true;
}

// --- EmitterShapeLineModule ---

bool EmitterShapeLineModule::OnStart(ModuleStartInfo& info) {
    info.pEmitter->SetShapeType(0xc);
    FindFloat(&m_pLength, "EmitterLength");
    FindFloat(&m_pCenterPosition, "EmitterCenterPosition");
    FindFloat3(&m_pScale, "EmitterScale");
    FindFloat(&m_pJitter, "EmissionPositionRandom");
    return m_pLength && m_pCenterPosition && m_pScale && m_pJitter;
}

bool EmitterShapeLineModule::OnEmitShape(nn::util::Float3* pOutPosition, nn::util::Float3* pOutDirection,
                                         EmitShapeInfo& info) {
    const f32 len = *m_pLength * m_pScale->z * info.pEmitterSet->GetVector2c0().z;
    const f32 z = info.pRandom->GetF32() * len + (-0.5f * (len + *m_pCenterPosition * len));
    *pOutPosition = {0.0f, 0.0f, z};
    AddJitter(pOutPosition, info.pRandom, *m_pJitter);
    *pOutDirection = {0.0f, 0.0f, 1.0f};
    return true;
}

// --- EmitterShapeBoxSurfaceModule ---

bool EmitterShapeBoxSurfaceModule::OnStart(ModuleStartInfo& info) {
    info.pEmitter->SetShapeType(0xe);
    FindFloat3(&m_pSideLength, "EmitterSideLength");
    FindFloat3(&m_pScale, "EmitterScale");
    FindFloat(&m_pJitter, "EmissionPositionRandom");
    return m_pSideLength && m_pScale && m_pJitter;
}

bool EmitterShapeBoxSurfaceModule::OnEmitShape(nn::util::Float3* pOutPosition, nn::util::Float3* pOutDirection,
                                               EmitShapeInfo& info) {
    const nn::util::Float4& emitterScale = info.pEmitterSet->GetVector2c0();
    const f32 hx = m_pSideLength->x * m_pScale->x * emitterScale.x;
    const f32 hz = m_pSideLength->z * m_pScale->z * emitterScale.z;
    const f32 edge = info.pRandom->GetF32();
    const f32 s1 = info.pRandom->GetF32Signed();
    const f32 s2 = info.pRandom->GetF32Signed();
    if (edge < 0.5f) {
        *pOutPosition = {hx * s2, 0.0f, s1 > 0.0f ? hz : -hz};
    } else {
        *pOutPosition = {s1 > 0.0f ? hx : -hx, 0.0f, hz * s2};
    }
    AddJitter(pOutPosition, info.pRandom, *m_pJitter);
    *pOutDirection = NormalizeOr(*pOutPosition, {0.0f, 0.0f, 0.0f});
    return true;
}

// --- EmitterShapeBoxModule ---

bool EmitterShapeBoxModule::OnStart(ModuleStartInfo& info) {
    info.pEmitter->SetShapeType(0xa);
    FindFloat3(&m_pSideLength, "EmitterSideLength");
    FindFloat3(&m_pScale, "EmitterScale");
    FindFloat(&m_pJitter, "EmissionPositionRandom");
    return m_pSideLength && m_pScale && m_pJitter;
}

bool EmitterShapeBoxModule::OnEmitShape(nn::util::Float3* pOutPosition, nn::util::Float3* pOutDirection,
                                        EmitShapeInfo& info) {
    const nn::util::Float3 h = MulScale(*m_pSideLength, *m_pScale, info.pEmitterSet->GetVector2c0());
    const f32 face = info.pRandom->GetF32();
    const f32 sign = info.pRandom->GetF32Signed();
    const f32 u = info.pRandom->GetF32Signed();
    const f32 v = info.pRandom->GetF32Signed();
    if (face < (1.0f / 3.0f)) {
        *pOutPosition = {h.x * u, h.y * v, sign > 0.0f ? h.z : -h.z};
    } else if (face < (2.0f / 3.0f)) {
        *pOutPosition = {h.x * u, sign > 0.0f ? h.y : -h.y, h.z * v};
    } else {
        *pOutPosition = {sign > 0.0f ? h.x : -h.x, h.y * v, h.z * u};
    }
    AddJitter(pOutPosition, info.pRandom, *m_pJitter);
    *pOutDirection = NormalizeOr(*pOutPosition, {0.0f, 1.0f, 0.0f});
    return true;
}

// --- EmitterShapeBoxFillModule ---

bool EmitterShapeBoxFillModule::OnStart(ModuleStartInfo& info) {
    info.pEmitter->SetShapeType(0xb);
    FindFloat3(&m_pSideLength, "EmitterSideLength");
    FindFloat(&m_pVoidRatio, "EmitterVoidRatio");
    FindFloat3(&m_pScale, "EmitterScale");
    FindFloat(&m_pJitter, "EmissionPositionRandom");
    return m_pSideLength && m_pVoidRatio && m_pScale && m_pJitter;
}

bool EmitterShapeBoxFillModule::OnEmitShape(nn::util::Float3* pOutPosition, nn::util::Float3* pOutDirection,
                                            EmitShapeInfo& info) {
    const nn::util::Float3 h = MulScale(*m_pSideLength, *m_pScale, info.pEmitterSet->GetVector2c0());
    f32 vr = *m_pVoidRatio * 0.01f;
    if (vr == 1.0f) vr = 0.998f;
    const f32 face = info.pRandom->GetF32();
    const f32 sign = info.pRandom->GetF32Signed();
    const f32 u = info.pRandom->GetF32Signed();
    const f32 v = info.pRandom->GetF32Signed();
    const f32 w = info.pRandom->GetF32();
    const f32 depth = vr + w * (1.0f - vr);
    if (face < (1.0f / 3.0f)) {
        *pOutPosition = {h.x * u, h.y * v, sign > 0.0f ? h.z * depth : -h.z * depth};
    } else if (face < (2.0f / 3.0f)) {
        *pOutPosition = {h.x * u, sign > 0.0f ? h.y * depth : -h.y * depth, h.z * v};
    } else {
        *pOutPosition = {sign > 0.0f ? h.x * depth : -h.x * depth, h.y * v, h.z * u};
    }
    AddJitter(pOutPosition, info.pRandom, *m_pJitter);
    *pOutDirection = NormalizeOr(*pOutPosition, {0.0f, 1.0f, 0.0f});
    return true;
}

// --- EmitterShapeSphereModule ---

bool EmitterShapeSphereModule::OnStart(ModuleStartInfo& info) {
    info.pEmitter->SetShapeType(4);
    FindFloat3(&m_pRadius, "EmitterRadius");
    FindInt(&m_pArcOpeningType, "EmitterShapeArcOpeningType");
    FindFloat(&m_pLongitudeArc, "EmitterLongitudeShapeArc");
    FindFloat(&m_pStartArc, "EmitterShapeStartArc");
    FindBool(&m_pIsStartArcRandom, "IsEmitterShapeStartArcRandomEnabled");
    FindInt(&m_pLatitudeAxisType, "EmitterShapeLatitudeAxisType");
    FindFloat(&m_pLatitudeArc, "EmitterLatitudeShapeArc");
    FindFloat3(&m_pShapeScale, "EmitterShapeScale");
    FindFloat(&m_pJitter, "EmissionPositionRandom");
    return m_pRadius && m_pArcOpeningType && m_pLongitudeArc && m_pStartArc && m_pIsStartArcRandom &&
           m_pLatitudeAxisType && m_pLatitudeArc && m_pShapeScale && m_pJitter;
}

bool EmitterShapeSphereModule::OnEmitShape(nn::util::Float3* pOutPosition, nn::util::Float3* pOutDirection,
                                           EmitShapeInfo& info) {
    const nn::util::Float3 scaled = MulScale(*m_pRadius, *m_pShapeScale, info.pEmitterSet->GetVector2c0());
    nn::util::Float3 dir{};
    if (*m_pArcOpeningType != 0) {
        const f32 lonRad =
            SampleArcAngleRad(info.pRandom, false, info.batchRandom, 0.0f, 360.0f);
        const f32 latFrac = *m_pLatitudeArc / 180.0f;
        const f32 cosPhi = 1.0f - 2.0f * latFrac * info.pRandom->GetF32();
        const f32 sinPhi = std::sqrt(std::max(0.0f, 1.0f - cosPhi * cosPhi));
        dir = {std::sin(lonRad) * sinPhi, cosPhi, std::cos(lonRad) * sinPhi};
        RotateLatitudeAxis(&dir, *m_pLatitudeAxisType);
    } else {
        const f32 lonRad = SampleArcAngleRad(info.pRandom, *m_pIsStartArcRandom != 0, info.batchRandom, *m_pStartArc,
                                             *m_pLongitudeArc);
        const f32 cosPhi = info.pRandom->GetF32Signed();
        const f32 sinPhi = std::sqrt(std::max(0.0f, 1.0f - cosPhi * cosPhi));
        dir = {std::sin(lonRad) * sinPhi, cosPhi, std::cos(lonRad) * sinPhi};
    }
    *pOutPosition = {dir.x * scaled.x, dir.y * scaled.y, dir.z * scaled.z};
    AddJitter(pOutPosition, info.pRandom, *m_pJitter);
    nn::util::Float3 fallback{0.0f, 1.0f, 0.0f};
    if (pOutPosition->x == 0.0f && pOutPosition->y == 0.0f && pOutPosition->z == 0.0f) {
        fallback = NormalizeOr({info.pRandom->GetF32Signed(), info.pRandom->GetF32Signed(), info.pRandom->GetF32Signed()},
                               {0.0f, 1.0f, 0.0f});
        *pOutDirection = fallback;
    } else {
        *pOutDirection = NormalizeOr(*pOutPosition, fallback);
    }
    return true;
}

// --- EmitterShapeSphereFillModule ---

bool EmitterShapeSphereFillModule::OnStart(ModuleStartInfo& info) {
    info.pEmitter->SetShapeType(5);
    FindFloat3(&m_pRadius, "EmitterRadius");
    FindInt(&m_pArcOpeningType, "EmitterShapeArcOpeningType");
    FindFloat(&m_pLongitudeArc, "EmitterLongitudeShapeArc");
    FindFloat(&m_pStartArc, "EmitterShapeStartArc");
    FindBool(&m_pIsStartArcRandom, "IsEmitterShapeStartArcRandomEnabled");
    FindFloat(&m_pLongitudeVoidRatio, "EmitterLongitudeVoidRatio");
    FindInt(&m_pLatitudeAxisType, "EmitterShapeLatitudeAxisType");
    FindFloat(&m_pLatitudeArc, "EmitterLatitudeShapeArc");
    FindFloat(&m_pLatitudeVoidRatio, "EmitterLatitudeVoidRatio");
    FindFloat3(&m_pShapeScale, "EmitterShapeScale");
    FindFloat(&m_pJitter, "EmissionPositionRandom");
    return m_pRadius && m_pArcOpeningType && m_pLongitudeArc && m_pStartArc && m_pIsStartArcRandom &&
           m_pLongitudeVoidRatio && m_pLatitudeAxisType && m_pLatitudeArc && m_pLatitudeVoidRatio && m_pShapeScale &&
           m_pJitter;
}

bool EmitterShapeSphereFillModule::OnEmitShape(nn::util::Float3* pOutPosition, nn::util::Float3* pOutDirection,
                                               EmitShapeInfo& info) {
    const nn::util::Float3 scaled = MulScale(*m_pRadius, *m_pShapeScale, info.pEmitterSet->GetVector2c0());
    nn::util::Float3 dir{};
    if (*m_pArcOpeningType != 0) {
        const f32 lonRad = SampleArcAngleRad(info.pRandom, false, info.batchRandom, 0.0f, 360.0f);
        const f32 latFrac = *m_pLatitudeArc / 180.0f;
        const f32 cosPhi = 1.0f - 2.0f * latFrac * info.pRandom->GetF32();
        const f32 sinPhi = std::sqrt(std::max(0.0f, 1.0f - cosPhi * cosPhi));
        dir = {std::sin(lonRad) * sinPhi, cosPhi, std::cos(lonRad) * sinPhi};
        RotateLatitudeAxis(&dir, *m_pLatitudeAxisType);
    } else {
        const f32 lonRad = SampleArcAngleRad(info.pRandom, *m_pIsStartArcRandom != 0, info.batchRandom, *m_pStartArc,
                                             *m_pLongitudeArc);
        const f32 cosPhi = info.pRandom->GetF32Signed();
        const f32 sinPhi = std::sqrt(std::max(0.0f, 1.0f - cosPhi * cosPhi));
        dir = {std::sin(lonRad) * sinPhi, cosPhi, std::cos(lonRad) * sinPhi};
    }
    const f32 vr = *m_pLongitudeVoidRatio * 0.01f;
    const f32 vr3 = vr * vr * vr;
    const f32 r = std::cbrt(info.pRandom->GetF32() * (1.0f - vr3) + vr3);
    *pOutPosition = {dir.x * scaled.x * r, dir.y * scaled.y * r, dir.z * scaled.z * r};
    AddJitter(pOutPosition, info.pRandom, *m_pJitter);
    *pOutDirection = NormalizeOr(*pOutPosition, {0.0f, 1.0f, 0.0f});
    return true;
}

}  // namespace nn::vfx
