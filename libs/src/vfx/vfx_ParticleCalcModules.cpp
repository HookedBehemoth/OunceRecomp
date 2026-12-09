#include "nn/vfx/vfx_ParticleCalcModules.h"

#include "nn/util/util_Arithmetic.h"

#include <algorithm>
#include <cmath>

#include "nn/util/util_Trigonometric.h"

#include "engine/engine_Calls.h"
#include "nn/util/util_Matrix.h"
#include "nn/vfx/vfx_Emission.h"
#include "nn/vfx/vfx_EmitterCalc.h"
#include "nn/vfx/vfx_EmitterInit.h"
#include "nn/vfx/vfx_Random.h"
#include "nn/vfx/vfx_StatefulModules.h"
#include "nn/vfx/vfx_System.h"

namespace nn::vfx {
namespace {

constexpr f32 kPi = 3.14159265358979323846f;
constexpr f32 kDegToRad = kPi / 180.0f;

template <typename T>
const T* ReadSlotPtr(const ParticleAccessor& particle, const ParticleAttributeRef& attr) {
    switch (attr.source) {
        case ParticleAttributeSource_LifeSlot:
            return reinterpret_cast<const T*>(particle.pLifeSlot);
        case ParticleAttributeSource_CpuSlot00:
            return reinterpret_cast<const T*>(particle.pCpuSlot);
        case ParticleAttributeSource_CpuSlot18:
            return reinterpret_cast<const T*>(reinterpret_cast<const u8*>(particle.pCpuSlot) + 0x18);
        case ParticleAttributeSource_CpuSlot1c:
            return reinterpret_cast<const T*>(reinterpret_cast<const u8*>(particle.pCpuSlot) + 0x1c);
        case ParticleAttributeSource_CpuSlot20:
            return reinterpret_cast<const T*>(reinterpret_cast<const u8*>(particle.pCpuSlot) + 0x20);
        case ParticleAttributeSource_CpuSlot24:
            return reinterpret_cast<const T*>(reinterpret_cast<const u8*>(particle.pCpuSlot) + 0x24);
        default: {
            const auto* pBuf = particle.pAttributes;
            const u8* pBase = pBuf->pData + static_cast<s64>(particle.index) * pBuf->stride + attr.offset;
            return reinterpret_cast<const T*>(pBase);
        }
    }
}

f32 GetParticleFloat(const ParticleAccessor& particle, const ParticleAttributeRef& attr) {
    return *ReadSlotPtr<f32>(particle, attr);
}

s32 GetParticleInt(const ParticleAccessor& particle, const ParticleAttributeRef& attr) {
    return *ReadSlotPtr<s32>(particle, attr);
}

nn::util::Float3 TransformVec3(const nn::util::MatrixColumnMajor4x3f& m, const nn::util::Float3& v) {
    return {
        m.c[0].x * v.x + m.c[1].x * v.y + m.c[2].x * v.z,
        m.c[0].y * v.x + m.c[1].y * v.y + m.c[2].y * v.z,
        m.c[0].z * v.x + m.c[1].z * v.y + m.c[2].z * v.z,
    };
}

nn::util::Float3 TransformPoint(const nn::util::MatrixColumnMajor4x3f& m, const nn::util::Float3& p) {
    nn::util::Float3 v = TransformVec3(m, p);
    v.x += m.c[3].x;
    v.y += m.c[3].y;
    v.z += m.c[3].z;
    return v;
}

nn::util::MatrixColumnMajor4x3f InvertRigidOrAffine(const nn::util::MatrixColumnMajor4x3f& m) {
    const f32 a00 = m.c[0].x, a01 = m.c[1].x, a02 = m.c[2].x;
    const f32 a10 = m.c[0].y, a11 = m.c[1].y, a12 = m.c[2].y;
    const f32 a20 = m.c[0].z, a21 = m.c[1].z, a22 = m.c[2].z;

    const f32 c00 = a11 * a22 - a12 * a21;
    const f32 c01 = a12 * a20 - a10 * a22;
    const f32 c02 = a10 * a21 - a11 * a20;
    const f32 det = a00 * c00 + a01 * c01 + a02 * c02;
    const f32 invDet = det != 0.0f ? 1.0f / det : 0.0f;

    nn::util::MatrixColumnMajor4x3f inv{};
    inv.c[0] = {c00 * invDet, c01 * invDet, c02 * invDet, 0.0f};
    inv.c[1] = {(a02 * a21 - a01 * a22) * invDet, (a00 * a22 - a02 * a20) * invDet,
                (a01 * a20 - a00 * a21) * invDet, 0.0f};
    inv.c[2] = {(a01 * a12 - a02 * a11) * invDet, (a02 * a10 - a00 * a12) * invDet,
                (a00 * a11 - a01 * a10) * invDet, 0.0f};

    const nn::util::Float3 t = {m.c[3].x, m.c[3].y, m.c[3].z};
    const nn::util::Float3 it = TransformVec3(inv, t);
    inv.c[3] = {-it.x, -it.y, -it.z, 1.0f};
    return inv;
}

// The dot products of f_8127ea50: lane i is the rotation's column i times the vector, fused
nn::util::Float3 RotateIntoEmitter(const nn::util::MatrixColumnMajor4x3f& m, const nn::util::Float3& v) {
    const auto dot = [&](const nn::util::Float4& c) { return std::fma(c.z, v.z, std::fma(c.y, v.y, c.x * v.x)); };
    return {dot(m.c[0]), dot(m.c[1]), dot(m.c[2])};
}

nn::util::MatrixColumnMajor4x3f GetWorldMatrix(const Emitter& emitter) {
    nn::util::MatrixColumnMajor4x3f mtx{};
    nn::util::MatrixMultiply(&mtx, emitter.GetSetMatrix(), emitter.GetPreviousLocalMatrix());
    return mtx;
}

}  // namespace

// --- PositionAddonModule ---

bool PositionAddonModule::OnStart(ModuleStartInfo&) {
    FindFloat3(&m_pAddonValue, "AddonValue");
    const u8* pWorld = nullptr;
    FindBool(&pWorld, "IsApplyingInWorldCoordinatesEnabled");
    if (m_pAddonValue == nullptr || pWorld == nullptr) return false;
    m_IsWorldCoordinates = *pWorld != 0;
    return true;
}

void PositionAddonModule::OnParticleCalc(f32 step, ParticleAccessor& particle, ParticleCalcInfo& info) {
    const f32 momentum = GetParticleFloat(particle, info.pEmitter->GetRandomMomentumAttribute());
    // f_8127ea50
    nn::util::Float3 delta = {
        step * (momentum * m_pAddonValue->x),
        step * (momentum * m_pAddonValue->y),
        step * (momentum * m_pAddonValue->z),
    };
    const nn::util::Float3 pos = particle.pCpuSlot->position;
    nn::util::Float3 moved;
    if (m_IsWorldCoordinates) {
        // (f_81262490: the particle's emitter rotation, by its follow type)
        delta = RotateIntoEmitter(info.pEmitter->CalcParticleEmitterRotation(particle), delta);
        moved = {pos.x + delta.x, pos.y + delta.y, pos.z + delta.z};
    } else {
        const f32 m = momentum;
        moved = {std::fma(m * m_pAddonValue->x, step, pos.x), std::fma(m * m_pAddonValue->y, step, pos.y),
                 std::fma(m * m_pAddonValue->z, step, pos.z)};
    }
    particle.SetFloat3(info.pEmitter->GetPositionAttribute(), moved);
}

// --- SpinModule ---

bool SpinModule::OnStart(ModuleStartInfo&) {
    FindFloat(&m_pSpinSpeed, "SpinSpeed");
    const s32* pAxis = nullptr;
    FindInt(&pAxis, "SpinAxisType");
    FindFloat(&m_pDiffusionSpeed, "DiffusionSpeed");
    if (m_pSpinSpeed == nullptr || pAxis == nullptr || m_pDiffusionSpeed == nullptr) return false;
    m_SpinAxisType = *pAxis;
    return true;
}

// f_8127bbb0: turns the position about the axis (0 x, 1 y, 2 z), from the second of the plane's axes towards the
// first, then moves it out from the axis
void SpinModule::OnParticleCalc(f32 step, ParticleAccessor& particle, ParticleCalcInfo& info) {
    nn::util::Float3 pos = particle.pCpuSlot->position;
    const f32 momentum = GetParticleFloat(particle, info.pEmitter->GetRandomMomentumAttribute());
    f32 sin = 0.0f;
    f32 cos = 0.0f;
    nn::util::VectorSinCosEst(&sin, &cos, step * (momentum * (*m_pSpinSpeed * 0.017453292f)));
    const f32 diffusion = *m_pDiffusionSpeed;

    // a' = sin b + cos a, b' = cos b - sin a
    auto turn = [&](f32& a, f32& b) {
        const f32 na = std::fma(a, cos, sin * b);
        const f32 nb = std::fma(-a, sin, cos * b);
        a = na;
        b = nb;
        if (diffusion == 0.0f) return;
        const f32 lengthSq = std::fma(na, na, nb * nb);
        if (lengthSq <= 0.0f) return;
        const f32 k = step * (momentum * (diffusion * (1.0f / std::sqrt(lengthSq))));
        a = std::fma(na, k, na);
        b = std::fma(nb, k, nb);
    };
    switch (m_SpinAxisType) {
        case 0: turn(pos.y, pos.z); break;
        case 1: turn(pos.z, pos.x); break;
        case 2: turn(pos.x, pos.y); break;
        default: break;
    }
    particle.SetFloat3(info.pEmitter->GetPositionAttribute(), pos);
}

// --- CurlNoiseModule ---

// f_812855a0: all its values, or none of them
bool CurlNoiseModule::OnStart(ModuleStartInfo&) {
    const u8* pIsInterpolation = nullptr;
    const u8* pIsWorld = nullptr;
    const u8* pIsRandomOffset = nullptr;
    const FindResult influence = FindFloat3(&m_pInfluence, "CurlNoiseInfluence");
    const FindResult interpolation = FindBool(&pIsInterpolation, "IsInterpolationEnabled");
    const FindResult world = FindBool(&pIsWorld, "IsApplyingInWorldCoordinatesEnabled");
    const FindResult scale = FindFloat(&m_pScale, "CurlNoiseScale");
    const FindResult speed = FindFloat3(&m_pSpeed, "Speed");
    const FindResult initialValue = FindFloat(&m_pInitialValue, "InitialValue");
    const FindResult randomOffset = FindBool(&pIsRandomOffset, "IsRandomOffsetEnabled");
    const bool isFound = interpolation == FindResult::Found && influence == FindResult::Found &&
                         world == FindResult::Found && scale == FindResult::Found && speed == FindResult::Found &&
                         initialValue == FindResult::Found && randomOffset == FindResult::Found;
    if (isFound) {
        m_IsInterpolationEnabled = *pIsInterpolation;
        m_IsWorldCoordinates = *pIsWorld;
        m_IsRandomOffsetEnabled = *pIsRandomOffset;
    }
    return isFound;
}

namespace {

// A cell of the noise table: its coordinates' magnitudes, wrapped to 32
s64 CurlNoiseCell(s32 x, s32 y, s32 z) {
    return static_cast<s64>((std::abs(x) & 0x1f) << 10 | (std::abs(y) & 0x1f) << 5 | (std::abs(z) & 0x1f)) * 3;
}

nn::util::Float3 CurlNoiseValue(s64 cell) {
    const s8* pCell = engine::pCurlNoiseTable + cell;
    return {pCell[0] / 127.0f, pCell[1] / 127.0f, pCell[2] / 127.0f};
}

nn::util::Float3 Lerp(const nn::util::Float3& a, const nn::util::Float3& b, f32 t) {
    return {std::fma(b.x - a.x, t, a.x), std::fma(b.y - a.y, t, a.y), std::fma(b.z - a.z, t, a.z)};
}

// fma(c2, p.z, fma(c1, p.y, c0 * p.x)) + c3, per lane (f_81285730)
nn::util::Float3 TransformPointFused(const nn::util::MatrixColumnMajor4x3f& m, const nn::util::Float3& p) {
    const auto lane = [&](f32 a, f32 b, f32 c, f32 d) { return std::fma(c, p.z, std::fma(b, p.y, a * p.x)) + d; };
    return {lane(m.c[0].x, m.c[1].x, m.c[2].x, m.c[3].x), lane(m.c[0].y, m.c[1].y, m.c[2].y, m.c[3].y),
            lane(m.c[0].z, m.c[1].z, m.c[2].z, m.c[3].z)};
}

// f_81285a30: the eight cells around p, blended along x, then y, then z
nn::util::Float3 SampleCurlNoiseInterpolated(const nn::util::Float3& p) {
    const s32 x = static_cast<s32>(p.x), y = static_cast<s32>(p.y), z = static_cast<s32>(p.z);
    const f32 fx = p.x - static_cast<f32>(x);
    const f32 fy = p.y - static_cast<f32>(y);
    const f32 fz = p.z - static_cast<f32>(z);
    const auto value = [](s32 cx, s32 cy, s32 cz) { return CurlNoiseValue(CurlNoiseCell(cx, cy, cz)); };
    const nn::util::Float3 near = Lerp(Lerp(value(x, y, z), value(x + 1, y, z), fx),
                                       Lerp(value(x, y + 1, z), value(x + 1, y + 1, z), fx), fy);
    const nn::util::Float3 far = Lerp(Lerp(value(x, y, z + 1), value(x + 1, y, z + 1), fx),
                                      Lerp(value(x, y + 1, z + 1), value(x + 1, y + 1, z + 1), fx), fy);
    return Lerp(near, far, fz);
}

}  // namespace

// f_81285730: samples the field at offset + speed * time + position * scale (the position in the particle's emitter
// matrix, in world coordinates), and adds influence * 0.1 * noise * step to the velocity (the noise brought back by
// the matrix's unit axes in world coordinates)
void CurlNoiseModule::OnParticleCalc(f32 step, ParticleAccessor& particle, ParticleCalcInfo& info) {
    const Emitter& emitter = *info.pEmitter;
    const ParticleCpuSlot& slot = *particle.pCpuSlot;
    const f32 time = emitter.GetTime();
    const nn::util::Float3& influence = *m_pInfluence;
    const f32 scale = *m_pScale;
    const nn::util::Float3& speed = *m_pSpeed;
    const f32 offset = m_IsRandomOffsetEnabled == 0 ? *m_pInitialValue : slot.random0 * *m_pInitialValue;
    nn::util::Float3 position = slot.position;
    if (m_IsWorldCoordinates == 1) {
        position = TransformPointFused(emitter.CalcParticleEmitterMatrix(particle), position);
    }
    const nn::util::Float3 sample = {offset + ((speed.x * time) + (position.x * scale)),
                                     offset + ((speed.y * time) + (position.y * scale)),
                                     offset + ((speed.z * time) + (position.z * scale))};
    nn::util::Float3 noise;
    if (m_IsInterpolationEnabled == 1) {
        noise = SampleCurlNoiseInterpolated(sample);
    } else {
        noise = CurlNoiseValue(
            CurlNoiseCell(static_cast<s32>(sample.x), static_cast<s32>(sample.y), static_cast<s32>(sample.z)));
    }
    if ((m_IsWorldCoordinates & 1) != 0) {
        const nn::util::MatrixColumnMajor4x3f rotation = emitter.CalcParticleEmitterRotation(particle);
        const auto dot = [&](const nn::util::Float4& axis) {
            return std::fma(axis.z, noise.z, std::fma(axis.y, noise.y, axis.x * noise.x));
        };
        noise = {dot(rotation.c[0]), dot(rotation.c[1]), dot(rotation.c[2])};
    }
    const nn::util::Float3& velocity = slot.velocity;
    const nn::util::Float3 newVelocity = {velocity.x + influence.x * 0.1f * noise.x * step,
                                          velocity.y + influence.y * 0.1f * noise.y * step,
                                          influence.z * 0.1f * noise.z * step + velocity.z};
    particle.SetFloat3(emitter.GetDirectionAttribute(), newVelocity);
}

namespace {

// A 3x3 of three axes (columns)
struct Axes3 {
    nn::util::Float4 c[3];
};

// The inverse of the axes as the engine forms it (f_81288590, f_8128c460): the inverse's columns are the crosses of
// the axes' rows (fused), times the estimated reciprocal of the determinant; all zero when the determinant is zero
Axes3 InvertAxes(const Axes3& m) {
    const nn::util::Float4& a = m.c[0];
    const nn::util::Float4& b = m.c[1];
    const nn::util::Float4& c = m.c[2];
    const f32 l0 = a.x * b.y * c.z - a.x * b.z * c.y;
    const f32 l1 = a.y * b.z * c.x - a.y * b.x * c.z;
    const f32 l2 = a.z * b.x * c.y - a.z * b.y * c.x;
    const f32 l3 = a.w * b.w * c.w - a.w * b.w * c.w;
    const f32 det = (l0 + l1) + (l2 + l3);
    if (det == 0.0f) return {};
    const f32 r = nn::util::VectorReciprocal(det);
    const f32 X[3] = {a.x, b.x, c.x};
    const f32 Y[3] = {a.y, b.y, c.y};
    const f32 Z[3] = {a.z, b.z, c.z};
    Axes3 out{};
    f32* cols[3] = {&out.c[0].x, &out.c[1].x, &out.c[2].x};
    for (s32 i = 0; i < 3; ++i) {
        const s32 j = (i + 1) % 3, k = (i + 2) % 3;
        cols[0][i] = r * std::fma(-Y[k], Z[j], Y[j] * Z[k]);
        cols[1][i] = r * std::fma(-Z[k], X[j], Z[j] * X[k]);
        cols[2][i] = r * std::fma(-X[k], Y[j], Y[k] * X[j]);
    }
    return out;
}

// The axes times v: c0·x, then c1·y and c2·z fused
nn::util::Float3 ApplyAxes(const Axes3& m, const nn::util::Float3& v) {
    return {std::fma(m.c[2].x, v.z, std::fma(m.c[1].x, v.y, m.c[0].x * v.x)),
            std::fma(m.c[2].y, v.z, std::fma(m.c[1].y, v.y, m.c[0].y * v.x)),
            std::fma(m.c[2].z, v.z, std::fma(m.c[1].z, v.y, m.c[0].z * v.x))};
}

Axes3 AxesOf(const nn::util::MatrixColumnMajor4x3f& m) {
    return {{m.c[0], m.c[1], m.c[2]}};
}

// The point through the matrix's inverse (f_8128c460): the inverse times the point, plus the inverse times the
// negated translation
nn::util::Float3 InverseTransformPoint(const nn::util::MatrixColumnMajor4x3f& m, const nn::util::Float3& point) {
    const Axes3 inverse = InvertAxes(AxesOf(m));
    const nn::util::Float3 rotated = ApplyAxes(inverse, point);
    const nn::util::Float4& t = m.c[3];
    const nn::util::Float3 shift{std::fma(-inverse.c[2].x, t.z, std::fma(-inverse.c[1].x, t.y, -inverse.c[0].x * t.x)),
                                 std::fma(-inverse.c[2].y, t.z, std::fma(-inverse.c[1].y, t.y, -inverse.c[0].y * t.x)),
                                 std::fma(-inverse.c[2].z, t.z, std::fma(-inverse.c[1].z, t.y, -inverse.c[0].z * t.x))};
    return {rotated.x + shift.x, rotated.y + shift.y, rotated.z + shift.z};
}

}  // namespace

// --- WindModule ---

// f_81288400: all four values or none
bool WindModule::OnStart(ModuleStartInfo& info) {
    FindFloat(&m_pWindImpact, "WindImpact");
    FindFloat(&m_pRandomImpact, "RandomImpact");
    FindFloat(&m_pTimeToReachMaxSpeed, "TimeToReachMaxSpeed");
    const s32* pFollow = nullptr;
    info.pEmitter->FindInt(&pFollow, "ParticleFollowType/ParticleFollowType");
    if (!m_pWindImpact || !m_pRandomImpact || !m_pTimeToReachMaxSpeed || !pFollow) return false;
    m_FollowType = *pFollow;
    return true;
}


// f_81288500 / f_81288590: the system's wind, brought into the particle's frame. With follow type 0 that is the set's
// world, then the emitter's rotation (no scale); else the emitter matrix the particle kept.
// (The engine's start also keeps System::GetWindCalcOverride, which calc would call instead; nothing sets it.)
void WindModule::OnParticleCalc(f32 step, ParticleAccessor& particle, ParticleCalcInfo& info) {
    const f32 windImpact = *m_pWindImpact;
    const f32 randomImpact = *m_pRandomImpact;
    f32 impact = windImpact;
    if (randomImpact > 0.0f) impact = std::fma(-(randomImpact * windImpact), particle.pCpuSlot->random0, windImpact);
    const f32 rampTime = *m_pTimeToReachMaxSpeed;
    if (rampTime > 0.0f) {
        const f32 ramp = (info.pEmitter->GetTime() - particle.pLifeSlot->birthTime) / rampTime;
        impact *= ramp > 1.0f ? 1.0f : ramp;
    }
    const nn::util::Float4 systemWind = info.pSystem->GetWind();
    const nn::util::Float3 wind{systemWind.x * impact * step, systemWind.y * impact * step,
                                systemWind.z * impact * step};

    // The emitter's axes (A) and the set's (B): with follow type 0 the emitter's rotation (no scale) and the set's
    // world rows; else the emitter matrix the particle kept (its rows, transposed) and the identity. The wind goes
    // through B's inverse, then A's.
    Axes3 emitterAxes{};
    Axes3 setAxes{{{1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f, 0.0f}}};
    if (m_FollowType == 0) {
        emitterAxes = AxesOf(info.pEmitter->CalcLocalUnitMatrix());
        const f32 (*world)[4] = info.pEmitterSet->GetWorldMatrix();
        for (s32 i = 0; i < 3; ++i) setAxes.c[i] = {world[i][0], world[i][1], world[i][2], world[i][3]};
    } else {
        const Emitter& emitter = *info.pEmitter;
        const ParticleAttributeBuffer& attributes = *particle.pAttributes;
        const u8* pRecord = attributes.pData + attributes.stride * static_cast<s64>(particle.index);
        const auto& r0 = *reinterpret_cast<const nn::util::Float3*>(pRecord + emitter.GetEmitterMatrixRow0Attribute().offset);
        const auto& r1 = *reinterpret_cast<const nn::util::Float3*>(pRecord + emitter.GetEmitterMatrixRow1Attribute().offset);
        const auto& r2 = *reinterpret_cast<const nn::util::Float3*>(pRecord + emitter.GetEmitterMatrixRow2Attribute().offset);
        emitterAxes = {{{r0.x, r1.x, r2.x, 0.0f}, {r0.y, r1.y, r2.y, 0.0f}, {r0.z, r1.z, r2.z, 0.0f}}};
    }
    const nn::util::Float3 local = ApplyAxes(InvertAxes(emitterAxes), ApplyAxes(InvertAxes(setAxes), wind));
    const nn::util::Float3 pos = particle.pCpuSlot->position;
    particle.SetFloat3(info.pEmitter->GetPositionAttribute(), {pos.x + local.x, pos.y + local.y, pos.z + local.z});
}

// --- RandomPositionModule ---

bool RandomPositionModule::OnStart(ModuleStartInfo&) {
    FindFloat3(&m_pRandomWidth, "RandomWidth");
    FindInt(&m_pApplyInterval, "RandomApplyInterval");
    return m_pRandomWidth != nullptr && m_pApplyInterval != nullptr;
}

void RandomPositionModule::OnParticleCalc(f32, ParticleAccessor& particle, ParticleCalcInfo& info) {
    nn::util::Float3 vel = particle.pCpuSlot->velocity;
    // f_81289430: every interval's frame; an interval of 0 divides to 0 on the console, so only frame 0
    const u32 frame = static_cast<u32>(info.pEmitter->GetTime());
    const u32 interval = static_cast<u32>(*m_pApplyInterval);
    const u32 remainder = interval == 0 ? frame : frame % interval;
    if (remainder == 0) {
        vel.x = std::fma(info.pRandom->GetF32Signed(), m_pRandomWidth->x, vel.x);
        vel.y = std::fma(info.pRandom->GetF32Signed(), m_pRandomWidth->y, vel.y);
        vel.z = std::fma(info.pRandom->GetF32Signed(), m_pRandomWidth->z, vel.z);
    }
    particle.SetFloat3(info.pEmitter->GetDirectionAttribute(), vel);
}

// --- SimpleCollisionModule ---

bool SimpleCollisionModule::OnStart(ModuleStartInfo& info) {
    const u8* pWorld = nullptr;
    FindBool(&pWorld, "IsApplyingInWorldCoordinatesEnabled");
    const s32* pType = nullptr;
    FindInt(&pType, "SimpleCollisionType");
    FindFloat(&m_pCoordinate, "Coordinate");
    FindFloat(&m_pBounceRate, "BounceRate");
    const s32* pBounceCount = nullptr;
    FindInt(&pBounceCount, "BounceCount");
    FindFloat(&m_pFriction, "FrictionCoefficient");
    if (!pWorld || !pType || !m_pCoordinate || !m_pBounceRate || !pBounceCount || !m_pFriction) return false;
    m_IsWorldCoordinates = *pWorld != 0;
    m_CollisionType = *pType;
    m_BounceCount = *pBounceCount;
    return FindParticleInt(&m_CurrentBounceAttr, "CurrentBounceCount") == FindResult::Found;
}

bool SimpleCollisionModule::OnParticleInit(ParticleAccessor& particle, ParticleInitInfo&) {
    particle.SetInt(m_CurrentBounceAttr, 0);
    return true;
}

void SimpleCollisionModule::OnParticleCalc(f32, ParticleAccessor& particle, ParticleCalcInfo& info) {
    nn::util::Float3 pos = particle.pCpuSlot->position;
    nn::util::Float3 vel = particle.pCpuSlot->velocity;
    const f32 birthTime = particle.pLifeSlot->birthTime;
    // the count by its attribute's source: the life slot's lifespan, or the attribute buffer's record
    s32 currentBounce = 0;
    if (m_CurrentBounceAttr.source == ParticleAttributeSource_Lifespan) {
        currentBounce = particle.pLifeSlot->lifespan;
    } else {
        const ParticleAttributeBuffer* pBuffer = particle.pAttributes;
        currentBounce = *reinterpret_cast<const s32*>(pBuffer->pData + static_cast<s64>(particle.index) * pBuffer->stride +
                                                      m_CurrentBounceAttr.offset);
    }
    if (m_BounceCount != -1 && currentBounce >= m_BounceCount) return;

    const nn::util::MatrixColumnMajor4x3f mtx = info.pEmitter->CalcParticleEmitterMatrix(particle);
    if (m_IsWorldCoordinates) {
        const nn::util::Float3 rotated = ApplyAxes(AxesOf(mtx), pos);
        pos = {rotated.x + mtx.c[3].x, rotated.y + mtx.c[3].y, rotated.z + mtx.c[3].z};
        vel = ApplyAxes(AxesOf(mtx), vel);
    }

    // (no collision, or a NaN: the same writes with the count unchanged)
    bool kill = false;
    if (pos.y < *m_pCoordinate) {
        ++currentBounce;
        if (m_CollisionType == 1) {
            pos.y = *m_pCoordinate + 0.001f;
            const f32 bounce = vel.y * -*m_pBounceRate;
            vel.y = 0.0f > bounce ? -bounce : bounce;
            vel.x *= *m_pFriction;
            vel.y *= *m_pFriction;
            vel.z *= *m_pFriction;
        } else if (m_CollisionType == 0) {
            kill = true;
        }
    }
    if (m_IsWorldCoordinates) {
        pos = InverseTransformPoint(mtx, pos);
        vel = ApplyAxes(InvertAxes(AxesOf(mtx)), vel);
    }
    particle.SetFloat3(info.pEmitter->GetPositionAttribute(), pos);
    particle.SetFloat3(info.pEmitter->GetDirectionAttribute(), vel);
    particle.SetInt(m_CurrentBounceAttr, currentBounce);
    if (kill) {
        const s32 life = static_cast<s32>(std::ceil(info.pEmitter->GetTime() - birthTime));
        particle.SetInt(info.pEmitter->GetLifespanAttribute(), life);
    }
}

// --- ConvergeModule ---

bool ConvergeModule::OnStart(ModuleStartInfo& info) {
    FindFloat(&m_pConvergeStrength, "ConvergeStrength");
    const u8* pFollowEmitter = nullptr;
    FindBool(&pFollowEmitter, "IsFollowEmitterEnabled");
    const u8* pTargetRef = nullptr;
    FindBool(&pTargetRef, "IsTargetPositionReferenceEnabled");
    FindFloat3(&m_pPosition, "Position");
    const s32* pFollow = nullptr;
    info.pEmitter->FindInt(&pFollow, "ParticleFollowType/ParticleFollowType");
    if (!m_pConvergeStrength || !pFollowEmitter || !pTargetRef || !m_pPosition || !pFollow) return false;
    m_IsFollowEmitterEnabled = *pFollowEmitter != 0;
    m_IsTargetPositionReferenceEnabled = *pTargetRef != 0;
    m_FollowType = *pFollow;
    return true;
}

// f_8128c460: the target (the set's target point, or the module's Position) into the particle's emitter frame; with
// IsFollowEmitterEnabled and follow type 1, plus the emitter's world position in that frame. The particle moves
// toward it by strength · momentum · step.
void ConvergeModule::OnParticleCalc(f32 step, ParticleAccessor& particle, ParticleCalcInfo& info) {
    const Emitter& emitter = *info.pEmitter;
    nn::util::Float3 target;
    if (m_IsTargetPositionReferenceEnabled) {
        const nn::util::Float4 point = info.pEmitterSet->GetVector330();
        target = InverseTransformPoint(emitter.CalcParticleEmitterMatrix(particle), {point.x, point.y, point.z});
    } else {
        target = *m_pPosition;
    }
    if (m_IsFollowEmitterEnabled && m_FollowType == 1) {
        const nn::util::MatrixColumnMajor4x3f set = info.pEmitterSet->GetMatrix();
        const nn::util::Float3 local = emitter.CalcTranslate();
        const nn::util::Float3 rotated = ApplyAxes(AxesOf(set), local);
        const nn::util::Float3 world{set.c[3].x + rotated.x, set.c[3].y + rotated.y, set.c[3].z + rotated.z};
        const nn::util::Float3 offset = InverseTransformPoint(emitter.CalcParticleEmitterMatrix(particle), world);
        target = {target.x + offset.x, target.y + offset.y, target.z + offset.z};
    }
    const f32 momentum = GetParticleFloat(particle, emitter.GetRandomMomentumAttribute());
    const f32 strength = *m_pConvergeStrength;
    const nn::util::Float3 pos = particle.pCpuSlot->position;
    const nn::util::Float3 next{std::fma(momentum * ((target.x - pos.x) * strength), step, pos.x),
                                std::fma(momentum * ((target.y - pos.y) * strength), step, pos.y),
                                std::fma(momentum * ((target.z - pos.z) * strength), step, pos.z)};
    particle.SetFloat3(emitter.GetPositionAttribute(), next);
}

nn::util::MatrixColumnMajor4x3f GetWorldMatrix(const Emitter& emitter) {
    nn::util::MatrixColumnMajor4x3f mtx{};
    nn::util::MatrixMultiply(&mtx, emitter.GetSetMatrix(), emitter.GetPreviousLocalMatrix());
    return mtx;
}

// --- Vfx2PhysicsModule ---

// f_81281620: the resource's values, else the module's own
bool Vfx2PhysicsModule::OnStart(ModuleStartInfo& info) {
    const auto& res = static_cast<const Vfx2PhysicsResource&>(*GetResource());
    if (res.pAirResistance == nullptr) {
        FindFloat(&m_pAirResistance, "AirResistance");
    } else {
        m_pAirResistance = res.pAirResistance;
    }
    const u8* pIsWorld = res.pIsWorldCoordinates;
    if (pIsWorld == nullptr) FindBool(&pIsWorld, "IsApplyingInWorldCoordinatesEnabled");
    m_IsWorldCoordinates = *pIsWorld;
    if (res.pGravityDirection == nullptr) {
        FindFloat3(&m_pGravityDirection, "GravityDirection");
    } else {
        m_pGravityDirection = res.pGravityDirection;
    }
    if (res.pGravity == nullptr) {
        FindFloat(&m_pGravity, "Gravity");
    } else {
        m_pGravity = res.pGravity;
    }
    // The emitter's owner keeps the momentum's range; else the emitter finds it
    Emitter& emitter = *info.pEmitter;
    const f32* pMomentum = emitter.GetOwner()->pRandomMomentum;
    if (pMomentum == nullptr) emitter.FindFloat(&pMomentum, "RandomMomentum/RandomMomentum");
    m_RandomMomentum = *pMomentum;
    return true;
}

// f_812817d0
void Vfx2PhysicsModule::OnAttributeBind(AttributeBindInfo& info) {
    const Emitter& emitter = *info.pEmitter;
    m_PositionAttribute = emitter.GetPositionAttribute();
    m_VelocityAttribute = emitter.GetDirectionAttribute();
    m_MomentumAttribute = emitter.GetRandomMomentumAttribute();
}

// f_81281850: this frame's damping and gravity. In world coordinates the direction is brought into the emitter's
// space: by the inverse of the set's axes, then the inverse of the emitter's scale and rotation.
void Vfx2PhysicsModule::OnCalc(f32 step, ModuleCalcInfo& info) {
    m_Damping = std::pow(*m_pAirResistance, step);
    const f32 gravity = *m_pGravity;
    nn::util::Float3 direction = *m_pGravityDirection;
    if (m_IsWorldCoordinates == 1) {
        nn::util::MatrixColumnMajor4x3f set = info.pEmitterSet->GetMatrix();
        set.c[3] = {0.0f, 0.0f, 0.0f, 0.0f};
        nn::util::MatrixColumnMajor4x3f local = info.pEmitter->CalcLocalMatrix();
        local.c[3] = {0.0f, 0.0f, 0.0f, 0.0f};
        direction = TransformVec3(InvertRigidOrAffine(local), TransformVec3(InvertRigidOrAffine(set), direction));
    }
    const f32 scale = step * (gravity * 0.01f);
    m_GravityStep = {scale * direction.x, scale * direction.y, scale * direction.z};
}

// f_81281db0: the particle's momentum, 1 + range - 2 range u
bool Vfx2PhysicsModule::OnParticleInit(ParticleAccessor& particle, ParticleInitInfo&) {
    const f32 range = m_RandomMomentum;
    particle.SetFloat(m_MomentumAttribute, std::fma(range * particle.pCpuSlot->random0, -2.0f, range + 1.0f));
    return true;
}

// f_81281e00: moves by the old velocity times the particle's momentum, then damps the velocity and adds gravity
void Vfx2PhysicsModule::OnParticleCalc(f32 step, ParticleAccessor& particle, ParticleCalcInfo&) {
    const f32 momentum = GetParticleFloat(particle, m_MomentumAttribute);
    const nn::util::Float3& pos = particle.pCpuSlot->position;
    const nn::util::Float3& vel = particle.pCpuSlot->velocity;
    const nn::util::Float3 newPos = {pos.x + step * vel.x * momentum, pos.y + step * vel.y * momentum,
                                     pos.z + step * vel.z * momentum};
    const f32 damping = m_Damping;
    const nn::util::Float3 newVel = {vel.x * damping + m_GravityStep.x, vel.y * damping + m_GravityStep.y,
                                     vel.z * damping + m_GravityStep.z};
    particle.SetFloat3(m_PositionAttribute, newPos);
    particle.SetFloat3(m_VelocityAttribute, newVel);
}

// --- MagnetModule ---

// f_81284e90: all its values, or none of them
bool MagnetModule::OnStart(ModuleStartInfo&) {
    const u8* pIsAxisX = nullptr;
    const u8* pIsAxisY = nullptr;
    const u8* pIsAxisZ = nullptr;
    const u8* pIsTargetReference = nullptr;
    const u8* pIsFollowEmitter = nullptr;
    const FindResult force = FindFloat(&m_pMagneticForce, "MagneticForce");
    const FindResult axisX = FindBool(&pIsAxisX, "IsAxisXEnabled");
    const FindResult axisY = FindBool(&pIsAxisY, "IsAxisYEnabled");
    const FindResult axisZ = FindBool(&pIsAxisZ, "IsAxisZEnabled");
    const FindResult targetReference = FindBool(&pIsTargetReference, "IsTargetPositionReferenceEnabled");
    const FindResult followEmitter = FindBool(&pIsFollowEmitter, "IsFollowEmitterEnabled");
    const FindResult position = FindFloat3(&m_pPosition, "Position");
    const bool isFound = axisX == FindResult::Found && force == FindResult::Found && axisY == FindResult::Found &&
                         axisZ == FindResult::Found && targetReference == FindResult::Found &&
                         followEmitter == FindResult::Found && position == FindResult::Found;
    if (isFound) {
        m_IsAxisXEnabled = *pIsAxisX;
        m_IsAxisYEnabled = *pIsAxisY;
        m_IsAxisZEnabled = *pIsAxisZ;
        m_IsTargetPositionReferenceEnabled = *pIsTargetReference;
        m_IsFollowEmitterEnabled = *pIsFollowEmitter;
    }
    return isFound;
}

// f_81285040: the target (with the emitter following: plus the emitter's position seen from the particle's emitter
// matrix), then on each enabled axis the velocity moves toward target - position by the force
void MagnetModule::OnParticleCalc(f32 step, ParticleAccessor& particle, ParticleCalcInfo& info) {
    nn::util::Float3 target;
    if (m_IsTargetPositionReferenceEnabled == 1) {
        const nn::util::Float4 setTarget = info.pEmitterSet->GetVector330();
        target = {setTarget.x, setTarget.y, setTarget.z};
    } else {
        target = *m_pPosition;
    }
    if (m_IsFollowEmitterEnabled == 1) {
        const Emitter& emitter = *info.pEmitter;
        const nn::util::Float3 emitterPosition = TransformPoint(info.pEmitterSet->GetMatrix(), emitter.CalcTranslate());
        const nn::util::Float3 offset =
            TransformPoint(InvertRigidOrAffine(emitter.CalcParticleEmitterMatrix(particle)), emitterPosition);
        target = {target.x + offset.x, target.y + offset.y, target.z + offset.z};
    }
    const nn::util::Float3& pos = particle.pCpuSlot->position;
    nn::util::Float3 vel = particle.pCpuSlot->velocity;
    if (m_IsAxisXEnabled == 1) vel.x += step * *m_pMagneticForce * (((target.x + 0.0f) - pos.x) - vel.x);
    if (m_IsAxisYEnabled == 1) vel.y += step * *m_pMagneticForce * (((target.y + 0.0f) - pos.y) - vel.y);
    if (m_IsAxisZEnabled == 1) vel.z += step * *m_pMagneticForce * (((target.z + 0.0f) - pos.z) - vel.z);
    particle.SetFloat3(info.pEmitter->GetDirectionAttribute(), vel);
}

}  // namespace nn::vfx
