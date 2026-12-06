// The particles of an emitter the CPU computes (Emitter::CalcCpuParticles).
#include <cmath>

#include "nn/util/util_Memory.h"
#include "nn/vfx/vfx_EmitterCalc.h"

namespace nn::vfx {
namespace {

constexpr f32 MinMove = 1e-5f;       // a shorter move has no direction of its own
constexpr f32 SmallMove = 0.01f;

f32 CalcLength(const nn::util::Float3& v) {
    return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
}

nn::util::Float3 Scale(const nn::util::Float3& v, f32 scale) {
    return {v.x * scale, v.y * scale, v.z * scale};
}

// The particle's move this frame. A move too short to have a direction gets one: last frame's, or a tiny step along
// the velocity, the old velocity or the position.
nn::util::Float3 CalcDelta(const ParticleCpuSlot& now, const ParticleCalcInfo& before,
                           const nn::util::Float3& lastDelta, f32 age, f32 step) {
    const nn::util::Float3 delta = {now.position.x - before.position.x, now.position.y - before.position.y,
                                    now.position.z - before.position.z};
    const f32 length = CalcLength(delta);
    const f32 speed = CalcLength(now.velocity);
    if (length < MinMove) {
        if (age >= 1.0f) return lastDelta;
        const nn::util::Float3 directions[] = {now.velocity, before.velocity, now.position};
        for (const nn::util::Float3& direction : directions) {
            const f32 directionLength = CalcLength(direction);
            if (directionLength != 0.0f) return Scale(direction, MinMove / directionLength);
        }
        return {0.0f, 0.0f, 0.0f};
    }
    const f32 expected = step * speed;
    if (expected < SmallMove && length < SmallMove && expected > 0.0f) return Scale(now.velocity, step);
    return delta;
}

}  // namespace

void Emitter::CalcCpuParticles(f32 step, EmitterCalcInfo& info) {
    const f32 time = m_Time;
    nn::util::FillMemory(m_pLiveList, 0, static_cast<usize>(m_LiveListCapacity) * sizeof(LiveListEntry));

    ParticleAccessor particle;
    particle.pAttributes = &m_AttributeBuffer;
    particle.ppLifeSlots = &m_pLifeSlots;
    particle.ppCpuSlots = &m_pCpuSlots;

    ParticlePreCalcInfo preCalc;
    preCalc.pEmitter = this;
    preCalc.pEmitterSet = info.pEmitterSet;
    preCalc.pSystem = info.pSystem;
    preCalc.pRandom = m_pRandom;
    ParticleCalcInfo calc;
    calc.pEmitter = this;
    calc.pEmitterSet = info.pEmitterSet;
    calc.pSystem = info.pSystem;
    calc.pRandom = m_pRandom;

    s32 liveCount = 0;
    for (s32 i = 0; i < m_ComputeParticleCount; ++i) {
        particle.index = i;
        particle.pLifeSlot = &m_pLifeSlots[i];
        particle.pCpuSlot = &m_pCpuSlots[i];
        calc.userData = m_pParticleUserData[i];
        if (!IsLifeSlotAlive(i)) continue;

        const f32 age = time - particle.pLifeSlot->birthTime;
        calc.position = particle.pCpuSlot->position;
        calc.velocity = particle.pCpuSlot->velocity;
        const nn::util::Float3 lastDelta = particle.pCpuSlot->lastDelta;
        m_pLiveList[liveCount].record = i;

        preCalc.userData = calc.userData;
        for (const u8 index : m_ParticlePreCalcModules) {
            m_ppModules[index]->OnParticlePreCalc(step, particle, preCalc);
            m_pParticleUserData[i] = preCalc.userData;
        }
        for (const u8 index : m_ParticleCalcModules) {
            m_ppModules[index]->OnParticleCalc(step, particle, calc);
            m_pParticleUserData[i] = calc.userData;
        }
        for (const u8 index : m_ParticleCalcRenderers) {
            m_ppRenderers[index]->OnParticleCalc(step, particle, calc);
            m_pParticleUserData[i] = calc.userData;
        }

        const nn::util::Float3 position = particle.pCpuSlot->position;
        const nn::util::Float3 velocity = particle.pCpuSlot->velocity;
        const s32 lifespan = particle.pLifeSlot->lifespan;
        const nn::util::Float3 delta = CalcDelta(*particle.pCpuSlot, calc, lastDelta, age, step);
        ++liveCount;

        particle.SetFloat3(m_DeltaAttribute, delta);
        particle.SetFloat3(m_RecordSlot00, position);
        particle.SetFloat3(m_RecordSlot0c, velocity);
        particle.SetFloat3(m_RecordSlot28, delta);
        particle.SetInt(m_RecordLifespan, lifespan);
        particle.SetFloat(m_RecordBirthTime, particle.pLifeSlot->birthTime);
        ++info.cpuParticleCount;
    }
    m_LiveCount = liveCount;
}

}  // namespace nn::vfx
