#include "nn/vfx/vfx_EmitterShape.h"

#include "nn/util/util_Math.h"
#include "nn/util/util_Trigonometric.h"
#include "nn/vfx/vfx_Emission.h"
#include "nn/vfx/vfx_EmitterInit.h"
#include "nn/vfx/vfx_Random.h"
#include "nn/vfx/vfx_System.h"
#include "vfx_VectorEst.h"

namespace nn::vfx {
namespace {

constexpr f32 Pi = 3.1415927f;
constexpr f32 DegreesToRadians = 0.017453292f;
constexpr f32 MinRadiusSq = 1e-06f;

bool IsZero(const nn::util::Float3& v) { return v.x == 0.0f && v.y == 0.0f && v.z == 0.0f; }

// Normalized, or a random direction when it is zero (+y when that is zero too)
nn::util::Float3 NormalizeOrRandom(const nn::util::Float3& v, Random* pRandom) {
    if (!IsZero(v)) return NormalizeEst(v);
    const f32 x = pRandom->GetF32Signed();
    const f32 y = pRandom->GetF32Signed();
    const f32 z = pRandom->GetF32Signed();
    return NormalizeEst({x, IsZero({x, y, z}) ? 1.0f : y, z});
}

void AddJitter(nn::util::Float3* pOutPosition, Random* pRandom, f32 jitter) {
    const nn::util::Float3 unit = GetRandomUnitVector(pRandom);
    pOutPosition->x = nn::util::math::fma(jitter, unit.x, pOutPosition->x);
    pOutPosition->y = nn::util::math::fma(jitter, unit.y, pOutPosition->y);
    pOutPosition->z = nn::util::math::fma(jitter, unit.z, pOutPosition->z);
}

// A box's direction: the position's, or (x, 1, z) of a zero one (f_8128cc30, f_81287b80)
nn::util::Float3 CalcBoxDirection(const nn::util::Float3& position) {
    if (IsZero(position)) return {position.x, 1.0f, position.z};
    return NormalizeEst(position);
}

nn::util::Float3 MulScale(const nn::util::Float3& a, const nn::util::Float3& b, const nn::util::Float4& c) {
    return {a.x * b.x * c.x, a.y * b.y * c.y, a.z * b.z * c.z};
}

// f_814642f0: an angle of the arc in degrees, from the batch's start when that is random
f32 CalcArcDegrees(f32 batchRandom, f32 arc, f32 startArc, bool isStartRandom, Random* pRandom) {
    const f32 start = isStartRandom ? (batchRandom * Pi + batchRandom * Pi) * 57.295776f : startArc;
    return nn::util::math::fma(pRandom->GetF32(), arc, start) + arc * -0.5f;
}

void SinCosDegrees(f32* pSin, f32* pCos, f32 degrees) {
    nn::util::VectorSinCosEst(pSin, pCos, degrees * DegreesToRadians);
}

// f_81464b40: the fraction of the radius a filled shape's point is at
f32 CalcFillRadius(f32 voidRatio, Random* pRandom) {
    const f32 ratio = voidRatio * 0.01f;
    const f32 random = pRandom->GetF32();
    const f32 square = nn::util::math::fma(ratio * ratio, 1.0f - random, random);
    return square <= 0.0f ? 0.0f : nn::util::math::sqrt(square);
}

// f_814645e0: a point of the arc's rim, outward
void CalcRingRim(nn::util::Float3* pOutPosition, nn::util::Float3* pOutDirection, EmitShapeInfo& info, f32 arc,
                 f32 startArc, bool isStartRandom, const nn::util::Float3& radius, const nn::util::Float3& scale,
                 f32 jitter) {
    f32 sin = 0.0f;
    f32 cos = 0.0f;
    SinCosDegrees(&sin, &cos, CalcArcDegrees(info.batchRandom, arc, startArc, isStartRandom, info.pRandom));
    *pOutPosition = CalcRingPosition(sin, cos, radius, scale, jitter, info.pRandom);
    *pOutDirection = NormalizeEst(NormalizeEst({sin, 0.0f, cos}));   // f_81464530
}

// f_81464840: a point of the arc's disc, outward from the ellipse
void CalcDisc(nn::util::Float3* pOutPosition, nn::util::Float3* pOutDirection, EmitShapeInfo& info, f32 arc,
              f32 startArc, bool isStartRandom, const nn::util::Float3& radius, f32 voidRatio,
              const nn::util::Float3& scale, f32 jitter) {
    f32 sin = 0.0f;
    f32 cos = 0.0f;
    SinCosDegrees(&sin, &cos, CalcArcDegrees(info.batchRandom, arc, startArc, isStartRandom, info.pRandom));
    const f32 fill = CalcFillRadius(voidRatio, info.pRandom);
    *pOutPosition = CalcRingPosition(sin * fill, cos * fill, radius, scale, jitter, info.pRandom);
    const f32 radiusX = radius.x * scale.x;
    const f32 radiusZ = radius.z * scale.z;
    if (radiusX * radiusX < MinRadiusSq) {
        *pOutDirection = {0.0f, 0.0f, cos > 0.0f ? 1.0f : -1.0f};
    } else if (radiusZ * radiusZ < MinRadiusSq) {
        *pOutDirection = {sin > 0.0f ? 1.0f : -1.0f, 0.0f, 0.0f};
    } else {
        *pOutDirection = NormalizeEst({radiusX * sin, 0.0f, radiusZ * cos});
    }
}

// A point of the sphere: a longitude of the arc and a height, or within the latitude arc about the axis
nn::util::Float3 CalcSpherePoint(EmitShapeInfo& info, s32 arcOpeningType, f32 longitudeArc, f32 startArc,
                                 bool isStartRandom, s32 latitudeAxisType, f32 latitudeArc, const f32* pVoidRatio,
                                 const f32* pLatitudeVoidRatio) {
    Random* pRandom = info.pRandom;
    f32 sin = 0.0f;
    f32 cos = 0.0f;
    if (arcOpeningType != 0) {
        SinCosDegrees(&sin, &cos, CalcArcDegrees(info.batchRandom, 360.0f, 0.0f, false, pRandom));
        const f32 fill = pLatitudeVoidRatio != nullptr ? CalcFillRadius(*pLatitudeVoidRatio, pRandom) : 1.0f;
        // (linear in the angle in this binary, f_8127fb40, unlike the SDK's cosine)
        const f32 height = nn::util::math::fma(latitudeArc / 180.0f * -2.0f, pRandom->GetF32(), 1.0f);
        const f32 ring = nn::util::math::sqrt(nn::util::math::fma(-height, height, 1.0f));
        nn::util::Float3 point{fill * (sin * ring), height, fill * (cos * ring)};
        RotateYToAxis(&point, latitudeAxisType);
        return point;
    }
    SinCosDegrees(&sin, &cos, CalcArcDegrees(info.batchRandom, longitudeArc, startArc, isStartRandom, pRandom));
    const f32 fill = pVoidRatio != nullptr ? CalcFillRadius(*pVoidRatio, pRandom) : 1.0f;
    const f32 height = pRandom->GetF32Signed();
    const f32 ring = nn::util::math::sqrt(nn::util::math::fma(-height, height, 1.0f));
    return {fill * (sin * ring), height, fill * (cos * ring)};
}

}  // namespace

// f_81464360: a point of the ring, and a random point of a ball around it
nn::util::Float3 CalcRingPosition(f32 sinA, f32 cosA, const nn::util::Float3& radius, const nn::util::Float3& scale,
                                  f32 jitter, Random* pRandom) {
    const f32 height = pRandom->GetF32Signed();
    const f32 ring = nn::util::math::sqrt(nn::util::math::fma(-height, height, 1.0f));
    const f32 turn = pRandom->GetF32();
    f32 sin = 0.0f;
    f32 cos = 0.0f;
    nn::util::VectorSinCosEst(&sin, &cos, (turn + turn) * Pi);
    return {
        nn::util::math::fma(sinA, radius.x * scale.x, jitter * (ring * cos)),
        jitter * height + 0.0f,
        nn::util::math::fma(cosA, radius.z * scale.z, jitter * (ring * sin)),
    };
}

// f_81464bc0: turns +y to the axis (0 +x, 1 -x, 2 +y, 3 -y, 4 +z, 5 -z) by the shortest rotation
void RotateYToAxis(nn::util::Float3* pVector, s32 axisType) {
    constexpr nn::util::Float3 Axes[] = {{1.0f, 0.0f, 0.0f}, {-1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f},
                                         {0.0f, -1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, -1.0f}};
    if (axisType < 0 || axisType > 5) return;
    const nn::util::Float3& axis = Axes[axisType];
    if (axis.z == 0.0f && axis.x == 0.0f && axis.y == 1.0f) return;
    const f32 dotPlusOne = axis.y + 1.0f;
    f32 qx = 1.0f, qy = 0.0f, qz = 0.0f, qw = 0.0f;   // half a turn about x
    if (dotPlusOne > 1.1920929e-07f) {
        const f32 s = nn::util::math::sqrt(dotPlusOne + dotPlusOne);
        qx = axis.z / s;
        qz = -axis.x / s;
        qw = s * 0.5f;
    }
    const nn::util::Float3 v = *pVector;
    const f32 xx = qx * qx, yy = qy * qy, zz = qz * qz;
    const f32 xy = qx * qy, xz = qx * qz, yz = qy * qz;
    const f32 wx = qw * qx, wy = qw * qy, wz = qw * qz;
    const f32 m00 = 1.0f - 2.0f * (yy + zz), m01 = 2.0f * (xy - wz), m02 = 2.0f * (xz + wy);
    const f32 m10 = 2.0f * (xy + wz), m11 = 1.0f - 2.0f * (xx + zz), m12 = 2.0f * (yz - wx);
    const f32 m20 = 2.0f * (xz - wy), m21 = 2.0f * (yz + wx), m22 = 1.0f - 2.0f * (xx + yy);
    // (fused by columns, then + 0)
    pVector->x = nn::util::math::fma(m02, v.z, nn::util::math::fma(m01, v.y, m00 * v.x)) + 0.0f;
    pVector->y = nn::util::math::fma(m12, v.z, nn::util::math::fma(m11, v.y, m10 * v.x)) + 0.0f;
    pVector->z = nn::util::math::fma(m22, v.z, nn::util::math::fma(m21, v.y, m20 * v.x)) + 0.0f;
}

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
    const nn::util::Float4& setScale = info.pEmitterSet->GetVector2c0();
    const nn::util::Float3 scale{setScale.x * m_pShapeScale->x, setScale.y * m_pShapeScale->y,
                                 setScale.z * m_pShapeScale->z};
    CalcRingRim(pOutPosition, pOutDirection, info, *m_pArc, *m_pStartArc, *m_pIsStartArcRandom != 0, *m_pRadius, scale,
                *m_pJitter);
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
    const nn::util::Float4& setScale = info.pEmitterSet->GetVector2c0();
    const nn::util::Float3 scale{setScale.x * m_pShapeScale->x, setScale.y * m_pShapeScale->y,
                                 setScale.z * m_pShapeScale->z};
    CalcDisc(pOutPosition, pOutDirection, info, *m_pArc, *m_pStartArc, *m_pIsStartArcRandom != 0, *m_pRadius,
             *m_pVoidRatio, scale, *m_pJitter);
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
const nn::util::Float4& setScale = info.pEmitterSet->GetVector2c0();
    const nn::util::Float3 scale{setScale.x * m_pScale->x, setScale.y * m_pScale->y, setScale.z * m_pScale->z};
    CalcRingRim(pOutPosition, pOutDirection, info, *m_pArc, *m_pStartArc, *m_pIsStartArcRandom != 0, *m_pRadius, scale,
                *m_pJitter);
    // and a random height
    pOutPosition->y = nn::util::math::fma(m_pRadius->y * scale.y, info.pRandom->GetF32Signed(), pOutPosition->y);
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
const nn::util::Float4& setScale = info.pEmitterSet->GetVector2c0();
    const nn::util::Float3 scale{setScale.x * m_pScale->x, setScale.y * m_pScale->y, setScale.z * m_pScale->z};
    CalcDisc(pOutPosition, pOutDirection, info, *m_pArc, *m_pStartArc, *m_pIsStartArcRandom != 0, *m_pRadius,
             *m_pVoidRatio, scale, *m_pJitter);
    pOutPosition->y = nn::util::math::fma(m_pRadius->y * scale.y, info.pRandom->GetF32Signed(), pOutPosition->y);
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
    const f32 length = *m_pLength * m_pScale->z * info.pEmitterSet->GetVector2c0().z;
    const f32 random = info.pRandom->GetF32();
    *pOutPosition = {0.0f, 0.0f, nn::util::math::fma(random, length, nn::util::math::fma(*m_pCenterPosition, length, length) * -0.5f)};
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

// A point of the four sides about y
bool EmitterShapeBoxSurfaceModule::OnEmitShape(nn::util::Float3* pOutPosition, nn::util::Float3* pOutDirection,
                                               EmitShapeInfo& info) {
    const nn::util::Float4& setScale = info.pEmitterSet->GetVector2c0();
    const f32 halfX = m_pSideLength->x * m_pScale->x * setScale.x;
    const f32 halfZ = m_pSideLength->z * m_pScale->z * setScale.z;
    const f32 side = info.pRandom->GetF32();
    const f32 sign = info.pRandom->GetF32Signed();
    const f32 alongX = info.pRandom->GetF32Signed();
    const f32 alongZ = info.pRandom->GetF32Signed();
    if (!(side < 0.5f)) {
        *pOutPosition = {sign <= 0.0f ? -halfX : halfX, 0.0f, halfZ * alongZ};
    } else {
        *pOutPosition = {halfX * alongX, 0.0f, sign > 0.0f ? halfZ : -halfZ};
    }
    AddJitter(pOutPosition, info.pRandom, *m_pJitter);
    // (a zero position is its own direction)
    *pOutDirection = IsZero(*pOutPosition) ? *pOutPosition : NormalizeEst(*pOutPosition);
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

// A point of one of the six faces
bool EmitterShapeBoxModule::OnEmitShape(nn::util::Float3* pOutPosition, nn::util::Float3* pOutDirection,
                                        EmitShapeInfo& info) {
    const nn::util::Float3 half = MulScale(*m_pSideLength, *m_pScale, info.pEmitterSet->GetVector2c0());
    Random* pRandom = info.pRandom;
    const f32 face = pRandom->GetF32();
    const f32 sign = pRandom->GetF32Signed();
    const f32 a = pRandom->GetF32Signed();
    const f32 b = pRandom->GetF32Signed();
    const f32 c = pRandom->GetF32Signed();
    if (face < 0.33333334f) {
        *pOutPosition = {half.x * a, half.y * b, sign > 0.0f ? half.z : -half.z};
    } else if (face < 0.6666667f) {
        *pOutPosition = {half.x * a, sign <= 0.0f ? -half.y : half.y, half.z * c};
    } else {
        *pOutPosition = {sign <= 0.0f ? -half.x : half.x, half.y * b, half.z * c};
    }
    AddJitter(pOutPosition, pRandom, *m_pJitter);
    *pOutDirection = CalcBoxDirection(*pOutPosition);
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

// A point between the void and a face; the depth is drawn signed, as the engine does
bool EmitterShapeBoxFillModule::OnEmitShape(nn::util::Float3* pOutPosition, nn::util::Float3* pOutDirection,
                                            EmitShapeInfo& info) {
    const nn::util::Float3 half = MulScale(*m_pSideLength, *m_pScale, info.pEmitterSet->GetVector2c0());
    f32 ratio = *m_pVoidRatio * 0.01f;
    if (ratio == 1.0f) ratio = 0.999f;
    Random* pRandom = info.pRandom;
    const f32 face = pRandom->GetF32();
    const f32 sign = pRandom->GetF32Signed();
    const f32 a = pRandom->GetF32Signed();
    const f32 b = pRandom->GetF32Signed();
    const f32 c = pRandom->GetF32Signed();
    if (face < 0.33333334f) {
        const f32 depth = nn::util::math::fma(c, 1.0f - ratio, ratio);
        *pOutPosition = {half.x * a, half.y * b, sign <= 0.0f ? -(half.z * depth) : half.z * depth};
    } else if (face < 0.6666667f) {
        const f32 depth = nn::util::math::fma(b, 1.0f - ratio, ratio);
        *pOutPosition = {half.x * a, sign <= 0.0f ? -(half.y * depth) : half.y * depth, half.z * c};
    } else {
        const f32 depth = nn::util::math::fma(a, 1.0f - ratio, ratio);
        *pOutPosition = {sign <= 0.0f ? -(half.x * depth) : half.x * depth, half.y * b, half.z * c};
    }
    AddJitter(pOutPosition, pRandom, *m_pJitter);
    *pOutDirection = CalcBoxDirection(*pOutPosition);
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
    const nn::util::Float3 point =
        CalcSpherePoint(info, *m_pArcOpeningType, *m_pLongitudeArc, *m_pStartArc, *m_pIsStartArcRandom != 0,
                        *m_pLatitudeAxisType, *m_pLatitudeArc, nullptr, nullptr);
    const nn::util::Float3 unit = GetRandomUnitVector(info.pRandom);
    const f32 jitter = *m_pJitter;
    *pOutPosition = {nn::util::math::fma(point.x, scaled.x, jitter * unit.x), nn::util::math::fma(point.y, scaled.y, jitter * unit.y),
                     nn::util::math::fma(point.z, scaled.z, jitter * unit.z)};
    // (the engine adds the jitter to the direction a second time)
    *pOutDirection = NormalizeOrRandom({nn::util::math::fma(unit.x, jitter, pOutPosition->x),
                                        nn::util::math::fma(unit.y, jitter, pOutPosition->y),
                                        nn::util::math::fma(unit.z, jitter, pOutPosition->z)},
                                       info.pRandom);
    return true;
}

// --- EmitterShapeSphereFillModule ---

bool EmitterShapeSphereFillModule::OnStart(ModuleStartInfo& info) {
    info.pEmitter->SetShapeType(7);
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
    return true;
}

// The point's height is not scaled by the fill radius
bool EmitterShapeSphereFillModule::OnEmitShape(nn::util::Float3* pOutPosition, nn::util::Float3* pOutDirection,
                                               EmitShapeInfo& info) {
    const nn::util::Float3 scaled = MulScale(*m_pRadius, *m_pShapeScale, info.pEmitterSet->GetVector2c0());
    const nn::util::Float3 point =
        CalcSpherePoint(info, *m_pArcOpeningType, *m_pLongitudeArc, *m_pStartArc, *m_pIsStartArcRandom != 0,
                        *m_pLatitudeAxisType, *m_pLatitudeArc, m_pLongitudeVoidRatio, m_pLatitudeVoidRatio);
    *pOutDirection = NormalizeOrRandom(point, info.pRandom);
    const nn::util::Float3 unit = GetRandomUnitVector(info.pRandom);
    const f32 jitter = *m_pJitter;
    pOutPosition->x = nn::util::math::fma(point.x, scaled.x, jitter * unit.x);
    pOutPosition->y = nn::util::math::fma(point.y, scaled.y, jitter * unit.y);
    pOutPosition->z = nn::util::math::fma(point.z, scaled.z, jitter * unit.z);
    return true;
}

}  // namespace nn::vfx
