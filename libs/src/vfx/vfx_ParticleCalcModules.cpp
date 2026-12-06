#include "nn/vfx/vfx_ParticleCalcModules.h"

#include <algorithm>
#include <cmath>

#include "nn/util/util_Matrix.h"
#include "nn/vfx/vfx_Emission.h"
#include "nn/vfx/vfx_EmitterCalc.h"
#include "nn/vfx/vfx_EmitterInit.h"
#include "nn/vfx/vfx_Random.h"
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
    nn::util::Float3 delta = {
        m_pAddonValue->x * momentum * step,
        m_pAddonValue->y * momentum * step,
        m_pAddonValue->z * momentum * step,
    };
    if (m_IsWorldCoordinates) {
        const auto inv = InvertRigidOrAffine(GetWorldMatrix(*info.pEmitter));
        delta = TransformVec3(inv, delta);
    }
    const nn::util::Float3 pos = particle.pCpuSlot->position;
    particle.SetFloat3(info.pEmitter->GetPositionAttribute(), {pos.x + delta.x, pos.y + delta.y, pos.z + delta.z});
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

void SpinModule::OnParticleCalc(f32 step, ParticleAccessor& particle, ParticleCalcInfo& info) {
    nn::util::Float3 pos = particle.pCpuSlot->position;
    const f32 momentum = GetParticleFloat(particle, info.pEmitter->GetRandomMomentumAttribute());
    const f32 angle = (*m_pSpinSpeed) * momentum * step * kDegToRad;
    const f32 s = std::sin(angle);
    const f32 c = std::cos(angle);
    const f32 diff = (*m_pDiffusionSpeed) * momentum * step;

    auto apply2D = [&](f32& a, f32& b) {
        const f32 na = a * c - b * s;
        const f32 nb = a * s + b * c;
        a = na;
        b = nb;
        if (diff != 0.0f) {
            const f32 lenSq = na * na + nb * nb;
            if (lenSq > 0.0f) {
                const f32 k = diff / std::sqrt(lenSq);
                a += na * k;
                b += nb * k;
            }
        }
    };

    switch (m_SpinAxisType) {
        case 0: apply2D(pos.y, pos.z); break;
        case 1: apply2D(pos.z, pos.x); break;
        case 2: apply2D(pos.x, pos.y); break;
        default: break;
    }
    particle.SetFloat3(info.pEmitter->GetPositionAttribute(), pos);
}

// --- CurlNoiseModule ---

bool CurlNoiseModule::OnStart(ModuleStartInfo&) {
    FindFloat3(&m_pInfluence, "CurlNoiseInfluence");
    const u8* pInterp = nullptr;
    FindBool(&pInterp, "IsInterpolationEnabled");
    const u8* pWorld = nullptr;
    FindBool(&pWorld, "IsApplyingInWorldCoordinatesEnabled");
    FindFloat(&m_pNoiseScale, "CurlNoiseScale");
    FindFloat3(&m_pSpeed, "Speed");
    FindFloat(&m_pInitialValue, "InitialValue");
    const u8* pRandOff = nullptr;
    FindBool(&pRandOff, "IsRandomOffsetEnabled");
    if (!m_pInfluence || !pInterp || !pWorld || !m_pNoiseScale || !m_pSpeed || !m_pInitialValue || !pRandOff) {
        return false;
    }
    m_IsInterpolationEnabled = *pInterp != 0;
    m_IsWorldCoordinates = *pWorld != 0;
    m_IsRandomOffsetEnabled = *pRandOff != 0;
    return true;
}

void CurlNoiseModule::OnParticleCalc(f32 step, ParticleAccessor& particle, ParticleCalcInfo& info) {
    nn::util::Float3 pos = particle.pCpuSlot->position;
    nn::util::Float3 samplePos = pos;
    if (m_IsWorldCoordinates) {
        samplePos = TransformPoint(GetWorldMatrix(*info.pEmitter), samplePos);
    }
    const f32 randScale = m_IsRandomOffsetEnabled ? particle.pCpuSlot->random0 : 1.0f;
    const f32 t = info.pEmitter->GetTime();
    const nn::util::Float3 coord = {
        samplePos.x * (*m_pNoiseScale) + m_pSpeed->x * t + (*m_pInitialValue) * randScale,
        samplePos.y * (*m_pNoiseScale) + m_pSpeed->y * t + (*m_pInitialValue) * randScale,
        samplePos.z * (*m_pNoiseScale) + m_pSpeed->z * t + (*m_pInitialValue) * randScale,
    };
    // Smooth deterministic 3D curl-like field
    const nn::util::Float3 n = {
        std::sin(coord.y) * std::cos(coord.z),
        std::sin(coord.z) * std::cos(coord.x),
        std::sin(coord.x) * std::cos(coord.y),
    };
    nn::util::Float3 delta = {
        n.x * m_pInfluence->x * step,
        n.y * m_pInfluence->y * step,
        n.z * m_pInfluence->z * step,
    };
    if (m_IsWorldCoordinates) {
        delta = TransformVec3(InvertRigidOrAffine(GetWorldMatrix(*info.pEmitter)), delta);
    }
    particle.SetFloat3(info.pEmitter->GetPositionAttribute(), {pos.x + delta.x, pos.y + delta.y, pos.z + delta.z});
}

// --- WindModule ---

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

void WindModule::OnParticleCalc(f32 step, ParticleAccessor& particle, ParticleCalcInfo& info) {
    f32 impact = *m_pWindImpact;
    if (*m_pRandomImpact > 0.0f) {
        impact += -(*m_pRandomImpact) * impact * particle.pCpuSlot->random0;
    }
    if (*m_pTimeToReachMaxSpeed > 0.0f) {
        const f32 age = info.pEmitter->GetTime() - particle.pLifeSlot->birthTime;
        const f32 ramp = std::min(1.0f, age / (*m_pTimeToReachMaxSpeed));
        impact *= ramp;
    }
    const nn::util::Float4 w4 = info.pSystem->GetWind();
    nn::util::Float3 wind = {w4.x * impact * step, w4.y * impact * step, w4.z * impact * step};
    if (m_FollowType != 2) {
        wind = TransformVec3(InvertRigidOrAffine(GetWorldMatrix(*info.pEmitter)), wind);
    }
    const nn::util::Float3 pos = particle.pCpuSlot->position;
    particle.SetFloat3(info.pEmitter->GetPositionAttribute(), {pos.x + wind.x, pos.y + wind.y, pos.z + wind.z});
}

// --- RandomPositionModule ---

bool RandomPositionModule::OnStart(ModuleStartInfo&) {
    FindFloat3(&m_pRandomWidth, "RandomWidth");
    FindInt(&m_pApplyInterval, "RandomApplyInterval");
    return m_pRandomWidth != nullptr && m_pApplyInterval != nullptr;
}

void RandomPositionModule::OnParticleCalc(f32, ParticleAccessor& particle, ParticleCalcInfo& info) {
    nn::util::Float3 vel = particle.pCpuSlot->velocity;
    const u32 frame = static_cast<u32>(info.pEmitter->GetTime());
    const u32 interval = static_cast<u32>(*m_pApplyInterval);
    if (interval == 0 || (frame % interval) == 0) {
        vel.x += info.pRandom->GetF32Signed() * m_pRandomWidth->x;
        vel.y += info.pRandom->GetF32Signed() * m_pRandomWidth->y;
        vel.z += info.pRandom->GetF32Signed() * m_pRandomWidth->z;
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
    const s32* pFollow = nullptr;
    info.pEmitter->FindInt(&pFollow, "ParticleFollowType/ParticleFollowType");
    if (!pWorld || !pType || !m_pCoordinate || !m_pBounceRate || !pBounceCount || !m_pFriction || !pFollow) {
        return false;
    }
    m_IsWorldCoordinates = *pWorld != 0;
    m_CollisionType = *pType;
    m_BounceCount = *pBounceCount;
    m_FollowType = *pFollow;
    return true;
}

void SimpleCollisionModule::OnAttributeBind(AttributeBindInfo& info) {
    if (info.pAttributes != nullptr && info.pEmitter != nullptr && info.pEmitter->GetOwner() != nullptr) {
        const u64 id = info.pEmitter->GetOwner()->CalcChannelId("SimpleCollision/CurrentBounceCount");
        info.pAttributes->FindChannel(&m_CurrentBounceAttr, id, AttributeType_Int, 1);
    }
}

bool SimpleCollisionModule::OnParticleInit(ParticleAccessor& particle, ParticleInitInfo&) {
    particle.SetInt(m_CurrentBounceAttr, 0);
    return true;
}

void SimpleCollisionModule::OnParticleCalc(f32, ParticleAccessor& particle, ParticleCalcInfo& info) {
    nn::util::Float3 pos = particle.pCpuSlot->position;
    nn::util::Float3 vel = particle.pCpuSlot->velocity;
    s32 currentBounce = m_FollowType == 2 ? *reinterpret_cast<const s32*>(reinterpret_cast<const u8*>(particle.pLifeSlot) + 4)
                                          : GetParticleInt(particle, m_CurrentBounceAttr);
    if (m_BounceCount != -1 && currentBounce >= m_BounceCount) return;

    const nn::util::MatrixColumnMajor4x3f mtx = GetWorldMatrix(*info.pEmitter);
    if (m_IsWorldCoordinates) {
        pos = TransformPoint(mtx, pos);
        vel = TransformVec3(mtx, vel);
    }
    if (pos.y >= *m_pCoordinate) return;

    ++currentBounce;
    bool kill = false;
    if (m_CollisionType == 1) {
        pos.y = *m_pCoordinate + 0.001f;
        vel.y = std::abs(-vel.y * (*m_pBounceRate));
        vel.x *= *m_pFriction;
        vel.y *= *m_pFriction;
        vel.z *= *m_pFriction;
    } else if (m_CollisionType == 0) {
        kill = true;
    }
    if (m_IsWorldCoordinates) {
        const auto inv = InvertRigidOrAffine(mtx);
        pos = TransformPoint(inv, pos);
        vel = TransformVec3(inv, vel);
    }
    particle.SetFloat3(info.pEmitter->GetPositionAttribute(), pos);
    particle.SetFloat3(info.pEmitter->GetDirectionAttribute(), vel);
    particle.SetInt(m_CurrentBounceAttr, currentBounce);
    if (kill) {
        const s32 life = static_cast<s32>(std::lround(info.pEmitter->GetTime() - particle.pLifeSlot->birthTime));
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

void ConvergeModule::OnParticleCalc(f32 step, ParticleAccessor& particle, ParticleCalcInfo& info) {
    nn::util::Float3 target = *m_pPosition;
    if (m_IsTargetPositionReferenceEnabled) {
        const nn::util::MatrixColumnMajor4x3f mtx = GetWorldMatrix(*info.pEmitter);
        target = {mtx.c[3].x, mtx.c[3].y, mtx.c[3].z};
    }
    if (m_IsFollowEmitterEnabled && m_FollowType != 2) {
        target = TransformPoint(InvertRigidOrAffine(GetWorldMatrix(*info.pEmitter)), target);
    }
    const f32 momentum = GetParticleFloat(particle, info.pEmitter->GetRandomMomentumAttribute());
    const f32 strength = *m_pConvergeStrength;
    const nn::util::Float3 pos = particle.pCpuSlot->position;
    const nn::util::Float3 next = {
        pos.x + (target.x - pos.x) * strength * momentum * step,
        pos.y + (target.y - pos.y) * strength * momentum * step,
        pos.z + (target.z - pos.z) * strength * momentum * step,
    };
    particle.SetFloat3(info.pEmitter->GetPositionAttribute(), next);
}

nn::util::MatrixColumnMajor4x3f GetWorldMatrix(const Emitter& emitter) {
    nn::util::MatrixColumnMajor4x3f mtx{};
    nn::util::MatrixMultiply(&mtx, emitter.GetSetMatrix(), emitter.GetPreviousLocalMatrix());
    return mtx;
}

}  // namespace nn::vfx
