// An emitter's frame (Emitter::Calc)
#include "nn/os/os_Tick.h"
#include "nn/util/util_Memory.h"
#include "nn/vfx/vfx_EmitterCalc.h"

namespace nn::vfx {

void System::InvokeEmitterCalcBegin(Emitter* pEmitter, EmitterCalcInfo& info) {
    for (CallbackObject* pObj : m_EmitterCalcBegin) pObj->OnEmitterCalcBegin(pEmitter, info);
}

void System::InvokeEmitterCalcEnd(Emitter* pEmitter, EmitterCalcInfo& info) {
    for (CallbackObject* pObj : m_EmitterCalcEnd) pObj->OnEmitterCalcEnd(pEmitter, info);
}

bool Emitter::IsLifeSlotAlive(s32 record) const {
    const ParticleLifeSlot& slot = m_pLifeSlots[record];
    if (slot.birthTime < 0.0f) return false;
    const f32 age = m_Time - slot.birthTime;
    return age >= 0.0f && age < static_cast<f32>(slot.lifespan);
}

namespace {

ParticleAccessor MakeAccessor(ParticleAttributeBuffer& attributes, ParticleLifeSlot* const& pLifeSlots,
                              ParticleCpuSlot* const& pCpuSlots, s32 record) {
    ParticleAccessor particle;
    particle.index = record;
    particle.pAttributes = &attributes;
    particle.ppLifeSlots = &pLifeSlots;
    particle.ppCpuSlots = &pCpuSlots;
    particle.pLifeSlot = &pLifeSlots[record];
    particle.pCpuSlot = &pCpuSlots[record];
    return particle;
}

}  // namespace

void Emitter::KillFinishedParticles(const EmitterCalcInfo& info) {
    for (s32 i = 0; i < m_ComputeParticleCount; ++i) {
        if (m_pLifeSlots[i].birthTime < 0.0f || IsLifeSlotAlive(i)) continue;
        ParticleAccessor particle = MakeAccessor(m_AttributeBuffer, m_pLifeSlots, m_pCpuSlots, i);
        ParticleKillInfo kill;
        kill.pSystem = info.pSystem;
        kill.pEmitterSet = info.pEmitterSet;
        kill.pEmitter = this;
        kill.userData = m_pParticleUserData[i];
        NotifyKill(particle, kill);
        particle.SetFloat(m_SortValueAttribute, -1.0f);
    }
}

void Emitter::KillAllParticles(const EmitterCalcInfo& info) {
    if (!m_AttributeBuffer.IsValid() || (m_IsParticlesKilled & 1) != 0) return;
    for (s32 i = 0; i < m_ComputeParticleCount; ++i) {
        if (m_pLifeSlots[i].birthTime < 0.0f) continue;
        ParticleAccessor particle = MakeAccessor(m_AttributeBuffer, m_pLifeSlots, m_pCpuSlots, i);
        if (IsCpuEmitter()) {
            ParticleKillInfo kill;
            kill.pSystem = info.pSystem;
            kill.pEmitterSet = info.pEmitterSet;
            kill.pEmitter = this;
            kill.userData = m_pParticleUserData[i];
            NotifyKill(particle, kill);
        }
        particle.SetFloat(m_SortValueAttribute, -1.0f);
    }
    m_IsParticlesKilled = 1;
}

void Emitter::NotifyDestroyedParticles(const EmitterDestroyInfo& info) {
    if (!m_AttributeBuffer.IsValid() || m_IsParticleUserDataCountKept != 1 || m_CalcType != EmitterCalcType_Cpu ||
        m_SortValueAttribute.pBuffer == nullptr) {
        return;
    }
    for (s32 i = 0; i < m_AttributeBuffer.recordCount; ++i) {
        ParticleAccessor particle = MakeAccessor(m_AttributeBuffer, m_pLifeSlots, m_pCpuSlots, i);
        if (!(m_pLifeSlots[i].birthTime >= 0.0f)) continue;
        ParticleKillInfo kill;
        kill.pSystem = info.pSystem;
        kill.pEmitterSet = info.pEmitterSet;
        kill.pEmitter = this;
        kill.userData = m_pParticleUserData[i];
        NotifyKill(particle, kill);
        particle.SetFloat(m_SortValueAttribute, -1.0f);
    }
}

void Emitter::Restart(const EmitterCalcInfo& info) {
    KillAllParticles(info);

    ModuleRestartInfo module;
    module.pSystem = info.pSystem;
    module.pEmitterSet = info.pEmitterSet;
    module.pEmitter = this;
    module.pRandom = m_pRandom;
    module.userData = info.userData;
    module.core = info.core;
    for (s32 i = 0; i < m_ModuleCount; ++i) {
        if (m_ppModules[i]->HasRestartEvent(RestartEvent_Restart)) m_ppModules[i]->OnRestart(module);
    }
    RendererCalcInfo renderer;
    renderer.pSystem = info.pSystem;
    renderer.pEmitterSet = info.pEmitterSet;
    renderer.pEmitter = this;
    renderer.userData = info.userData;
    for (s32 i = 0; i < m_RendererCount; ++i) {
        if (m_ppRenderers[i]->HasRestartEvent(RestartEvent_Restart)) m_ppRenderers[i]->OnRestart(renderer);
    }

    m_LastEmitTime = 0.0f;
    m_ParticleHead = -1;
    m_ParticleTail = -1;
    m_LiveCount = 0;
    m_FadeValue = m_IsFadingIn != 0 ? 0.0f : 1.0f;
    m_FadeScale = 1.0f;
    m_ComputeEmitCount = 0.0f;
    m_ComputeCounterE0 = 0.0f;
    m_Time = 0.0f;
    m_IsParticlesKilled = 0;
    m_IsEmissionEnabled = 1;
    m_Duration = info.pSystem->GetDuration();
}

void Emitter::UpdateLiveList() {
    nn::util::FillMemory(m_pLiveList, 0, static_cast<usize>(m_LiveListCapacity) * sizeof(LiveListEntry));
    m_LiveCount = 0;
    if (!m_AttributeBuffer.IsValid() || m_ParticleTail < 0) return;

    const auto next = [this](s32 record) { return record + 1 < m_ComputeParticleCount ? record + 1 : 0; };

    s32 record = m_ParticleTail;
    while (record != m_ParticleHead && !IsLifeSlotAlive(record)) record = next(record);
    m_ParticleTail = record;

    if (record == m_ParticleHead) {
        if (!IsLifeSlotAlive(record)) return;
        m_pLiveList[0].record = record;
        m_LiveCount = 1;
        return;
    }
    s32 count = 0;
    for (; record != m_ParticleHead; record = next(record)) m_pLiveList[count++].record = record;
    m_pLiveList[count++].record = record;
    m_LiveCount = count;
}

// All its particles are past their time
bool Emitter::IsEndReached() const {
    const bool isStopped = (m_IsStopping & 1) != 0 && (m_IsEmissionStopped & 1) == 0 && (m_IsEmissionEnabled & 1) == 0;
    const bool isEndless = m_pOwner->isEndless == 1 && (m_pOwner->isEndlessIgnored & 1) == 0;
    if (!isStopped && !isEndless) return false;

    const f32 lastEmission = isStopped ? m_LastEmitTime : m_EndTime;
    if (m_Time >= lastEmission + static_cast<f32>(m_pOwner->particleLifespan)) return true;
    return isStopped && m_ParticleHead < 0;
}

// Asks every module and renderer, also after one that is not ready
bool Emitter::CheckFinish(const EmitterCalcInfo& info) {
    bool isFinished = true;
    ModuleFinishInfo module;
    module.pSystem = info.pSystem;
    module.pEmitterSet = info.pEmitterSet;
    module.pEmitter = this;
    module.pAttributes = &m_AttributeBuffer;
    module.userData = info.userData;
    module.core = info.core;
    for (s32 i = 0; i < m_ModuleCount; ++i) {
        if (!m_ppModules[i]->HasParticleEvent(ParticleEvent_Finish)) continue;
        if (!m_ppModules[i]->OnFinishCheck(module)) isFinished = false;
    }
    RendererPostCalcInfo renderer;
    renderer.pSystem = info.pSystem;
    renderer.pEmitterSet = info.pEmitterSet;
    renderer.pEmitter = this;
    renderer.pAttributes = &m_AttributeBuffer;
    renderer.userData = info.userData;
    renderer.core = info.core;
    for (s32 i = 0; i < m_RendererCount; ++i) {
        if (!m_ppRenderers[i]->HasParticleEvent(ParticleEvent_Finish)) continue;
        if (!m_ppRenderers[i]->OnFinishCheck(renderer)) isFinished = false;
    }
    return isFinished;
}

void Emitter::Calc(f32 step, EmitterCalcInfo& info) {
    const nn::os::Tick startTick = nn::os::GetSystemTick();
    System* pSystem = info.pSystem;
    pSystem->InvokeEmitterCalcBegin(this, info);

    m_TimeSinceCopy += step;
    if (IsComputeEmitter()) m_ComputeEmitCount += step;
    m_SetMatrix = info.pEmitterSet->GetMatrix();

    m_MethodMask = 0;
    for (s32 i = 0; i < m_RendererCount; ++i) {
        const u64 mask = m_ppRenderers[i]->GetCalcMethodMask();
        m_MethodMask |= mask;
        if (m_ppRenderers[i]->HasMaskA0()) m_RendererMaskA0 |= mask;
        if (m_ppRenderers[i]->HasMaskA8()) m_RendererMaskA8 |= mask;
    }

    if (m_pTimeChannel != nullptr) *m_pTimeChannel = m_Time;
    AttributeUpdateArgs update;
    update.pOwner = this;
    m_EmitterAttributes.UpdateAnimations(update);

    const bool hasParticles = m_AttributeBuffer.IsValid();
    if (hasParticles && IsCpuEmitter()) KillFinishedParticles(info);

    ModuleCalcBeginInfo begin;
    begin.pSystem = pSystem;
    begin.pEmitterSet = info.pEmitterSet;
    begin.pEmitter = this;
    begin.pRandom = m_pRandom;
    begin.userData = info.userData;
    for (s32 i = 0; i < m_ModuleCount; ++i) {
        if (m_ppModules[i]->HasCalcEvent(CalcEvent_Begin)) m_ppModules[i]->OnCalcBegin(step, begin);
    }
    RendererCalcInfo renderer;
    renderer.pSystem = pSystem;
    renderer.pEmitterSet = info.pEmitterSet;
    renderer.pEmitter = this;
    renderer.userData = info.userData;
    for (s32 i = 0; i < m_RendererCount; ++i) {
        if (m_ppRenderers[i]->HasCalcEvent(CalcEvent_Begin)) m_ppRenderers[i]->OnCalcBegin(step, renderer);
    }

    // emission
    ModuleCalcInfo calc;
    calc.pSystem = pSystem;
    calc.pEmitterSet = info.pEmitterSet;
    calc.pEmitter = this;
    calc.pRandom = m_pRandom;
    calc.userData = info.userData;
    calc.core = info.core;
    calc.pFadeValue = &m_FadeValue;
    calc.pFadeScale = &m_FadeScale;
    calc.pIsEmissionEnabled = &m_IsEmissionEnabled;
    bool isFinishedByModule = false;
    for (const u8 index : m_CalcModules) {
        m_ppModules[index]->OnCalc(step, calc);
        isFinishedByModule = m_IsFinished == 1;
        if (isFinishedByModule) break;
    }

    if (!isFinishedByModule) {
        renderer.core = info.core;
        for (const u8 index : m_CalcRenderers) {
            m_ppRenderers[index]->OnCalc(step, renderer);
            m_ppRenderers[index]->CalcModules(step, renderer);
        }

        const bool isCalcedByCpu = IsCpuEmitter() || (info.isCatchUp == 1 && IsComputeEmitter());
        if (hasParticles && isCalcedByCpu) {
            CalcCpuParticles(step, info);
        } else {
            UpdateLiveList();
        }

        ModulePostCalcInfo post;
        post.pSystem = pSystem;
        post.pEmitterSet = info.pEmitterSet;
        post.pEmitter = this;
        post.pAttributes = &m_AttributeBuffer;
        post.pRandom = m_pRandom;
        post.userData = info.userData;
        post.core = info.core;
        for (const u8 index : m_PostCalcModules) m_ppModules[index]->OnPostCalc(step, post);
        RendererPostCalcInfo rendererPost;
        rendererPost.pSystem = pSystem;
        rendererPost.pEmitterSet = info.pEmitterSet;
        rendererPost.pEmitter = this;
        rendererPost.pAttributes = &m_AttributeBuffer;
        rendererPost.userData = info.userData;
        rendererPost.core = info.core;
        for (const u8 index : m_PostCalcRenderers) {
            m_ppRenderers[index]->OnPostCalc(step, rendererPost);
            m_ppRenderers[index]->PostCalcModules(step, rendererPost);
        }

        const bool isEndless = (m_pOwner->isEndless & 1) != 0 && (m_pOwner->isEndlessIgnored & 1) == 0;
        bool isFinished = false;
        if (!isEndless && (m_IsStopping & 1) == 0 && m_Time >= m_Duration) {
            Restart(info);
        } else {
            m_Time += step;
            isFinished = IsEndReached() && CheckFinish(info);
        }
        m_PreviousSetMatrix = m_SetMatrix;
        m_LocalMatrix = CalcLocalMatrix();
        if (isFinished) Finish();
    }

    info.calcTime = nn::os::ConvertToTimeSpan(nn::os::GetSystemTick() - startTick);
    pSystem->InvokeEmitterCalcEnd(this, info);
}

}  // namespace nn::vfx
