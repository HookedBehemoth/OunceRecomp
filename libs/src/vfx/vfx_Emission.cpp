// Emitting a batch of particles (Emitter::EmitParticles).
#include "nn/vfx/vfx_Emission.h"

namespace nn::vfx {

bool System::InvokeParticleInit(ParticleAccessor& particle, ParticleInitInfo& info) {
    for (CallbackObject* pObj : m_ParticleInit) {
        if (!pObj->OnParticleInit(particle, info)) return false;
    }
    return true;
}

void System::InvokeParticleKill(ParticleAccessor& particle, ParticleKillInfo& info) {
    for (CallbackObject* pObj : m_ParticleKill) {
        pObj->OnParticleKill(particle, info);
    }
}

namespace {

nn::util::Float3 GetTransformRandom(Random* pRandom) {
    nn::util::Float3 value;
    value.x = pRandom->GetF32Signed();
    value.y = pRandom->GetF32Signed();
    value.z = pRandom->GetF32Signed();
    return value;
}

}  // namespace

void Emitter::NotifyKill(ParticleAccessor& particle, ParticleKillInfo& info) {
    if (info.pSystem->HasParticleKillCallbacks()) info.pSystem->InvokeParticleKill(particle, info);
    for (s32 i = 0; i < m_ModuleCount; ++i) {
        if (m_ppModules[i]->HasParticleEvent(ParticleEvent_Kill)) m_ppModules[i]->OnParticleKill(particle, info);
    }
    for (s32 i = 0; i < m_RendererCount; ++i) {
        if (m_ppRenderers[i]->HasParticleEvent(ParticleEvent_Kill)) m_ppRenderers[i]->OnParticleKill(particle, info);
    }
}

// The particle was refused: its slots and its record say dead, then the kill events run
void Emitter::KillNewParticle(ParticleAccessor& particle, const ParticleInitInfo& init) {
    ParticleKillInfo kill;
    kill.pSystem = init.pSystem;
    kill.pEmitterSet = init.pEmitterSet;
    kill.pEmitter = this;
    kill.userData = m_pParticleUserData[particle.index];

    particle.SetFloat(m_SortValueAttribute, -1.0f);
    particle.SetInt(m_LifespanAttribute, 0);
    particle.SetFloat(m_RecordBirthTime, -1.0f);
    particle.SetInt(m_RecordLifespan, 0);

    NotifyKill(particle, kill);
}

bool Emitter::EmitParticles(s32 count, const EmitInfo& info) {
    const f32 batchRandom = info.pRandom->GetF32();
    m_LastEmitTime = m_Time;

    EmitBatchInfo batch;
    batch.pSystem = info.pSystem;
    batch.pEmitterSet = info.pEmitterSet;
    batch.pEmitter = this;
    batch.pRandom = info.pRandom;
    batch.userData = info.userData;
    batch.core = info.core;
    for (s32 i = 0; i < m_ModuleCount; ++i) {
        if (m_ppModules[i]->HasEmitEvent(EmitEvent_Batch)) m_ppModules[i]->OnEmitBatch(batch, count);
    }

    if ((*m_pIsRandomWidthUpdateEnabled & 1) != 0) {
        m_RotateRandom = GetTransformRandom(info.pRandom);
        m_TranslateRandom = GetTransformRandom(info.pRandom);
    }

    for (s32 i = 0; i < m_ModuleCount; ++i) {
        if (m_ppModules[i]->HasEmitEvent(EmitEvent_Count)) count = m_ppModules[i]->ModifyEmitCount(batch, count);
    }

    ParticleAccessor particle;
    particle.pAttributes = &m_AttributeBuffer;
    particle.ppLifeSlots = &m_pLifeSlots;
    particle.ppCpuSlots = &m_pCpuSlots;

    for (s32 i = 0; i < count; ++i) {
        const s32 record = FindDeadRecord(m_ParticleHead + 1);
        if (record < 0) return false;

        EmitShapeInfo shape;
        shape.pSystem = info.pSystem;
        shape.pEmitterSet = info.pEmitterSet;
        shape.pEmitter = this;
        shape.index = i;
        shape.count = count;
        shape.batchRandom = batchRandom;
        shape.pRandom = info.pRandom;
        shape.userData = info.userData;
        shape.core = info.core;
        shape.setMatrix = info.setMatrix;
        shape.emitterMatrix = info.emitterMatrix;

        nn::util::Float3 position = {0.0f, 0.0f, 0.0f};
        nn::util::Float3 direction = {0.0f, 0.0f, 0.0f};
        bool isEmitted = true;
        for (s32 m = 0; m < m_ModuleCount && isEmitted; ++m) {
            if (!m_ppModules[m]->HasEmitEvent(EmitEvent_Shape)) continue;
            nn::util::Float3 shapePosition = {0.0f, 0.0f, 0.0f};
            nn::util::Float3 shapeDirection = {0.0f, 0.0f, 0.0f};
            isEmitted = m_ppModules[m]->OnEmitShape(&shapePosition, &shapeDirection, shape);
            if (!isEmitted) break;
            position.x += shapePosition.x;
            position.y += shapePosition.y;
            position.z += shapePosition.z;
            direction = shapeDirection;
        }
        if (!isEmitted) continue;

        particle.index = record;
        particle.pLifeSlot = &m_pLifeSlots[record];
        particle.pCpuSlot = &m_pCpuSlots[record];
        particle.SetFloat3(m_PositionAttribute, position);
        particle.SetFloat3(m_DirectionAttribute, direction);
        particle.SetFloat3(m_DeltaAttribute, {0.0f, 0.0f, 0.0f});

        ParticleInitInfo init;
        init.pSystem = info.pSystem;
        init.pEmitterSet = info.pEmitterSet;
        init.pEmitter = this;
        init.pRandom = info.pRandom;
        init.batchRandom = batchRandom;
        init.userData = m_pParticleUserData[record];
        init.setMatrix = info.setMatrix;
        init.emitterMatrix = info.emitterMatrix;
        init.ppLifeSlots = &m_pLifeSlots;
        init.ppCpuSlots = &m_pCpuSlots;

        bool isAccepted = true;
        if (HasModuleEvent(ModuleEvent_ParticleInit)) {
            for (s32 m = 0; m < m_ModuleCount && isAccepted; ++m) {
                if (!m_ppModules[m]->HasParticleEvent(ParticleEvent_Init)) continue;
                isAccepted = m_ppModules[m]->OnParticleInit(particle, init);
                m_pParticleUserData[record] = init.userData;
            }
        }
        if (isAccepted && HasRendererEvent(ModuleEvent_ParticleInit)) {
            for (s32 r = 0; r < m_RendererCount && isAccepted; ++r) {
                if (!m_ppRenderers[r]->HasParticleEvent(ParticleEvent_Init)) continue;
                isAccepted = m_ppRenderers[r]->OnParticleInit(particle, init);
                m_pParticleUserData[record] = init.userData;
            }
        }
        if (isAccepted && info.pSystem->HasParticleInitCallbacks()) {
            isAccepted = info.pSystem->InvokeParticleInit(particle, init);
            m_pParticleUserData[record] = init.userData;
        }

        // the slots' values, into the record
        const ParticleLifeSlot life = *particle.pLifeSlot;
        const ParticleCpuSlot cpu = *particle.pCpuSlot;
        particle.SetFloat(m_RecordBirthTime, life.birthTime);
        particle.SetInt(m_RecordLifespan, life.lifespan);
        particle.SetFloat3(m_RecordPosition, cpu.position);
        particle.SetFloat3(m_RecordSlot0c, cpu.velocity);
        particle.SetFloat3(m_RecordSlot28, cpu.lastDelta);
        particle.SetFloat(m_RecordSlot18, cpu.random0);
        particle.SetFloat(m_RecordSlot1c, cpu.random1);
        particle.SetFloat(m_RecordSlot20, cpu.random2);
        particle.SetFloat(m_RecordSlot24, cpu.random3);

        if (!isAccepted) {
            KillNewParticle(particle, init);
            continue;
        }
        if (m_ParticleTail < 0) m_ParticleTail = record;
        m_ParticleHead = record;
    }
    return true;
}

}  // namespace nn::vfx
