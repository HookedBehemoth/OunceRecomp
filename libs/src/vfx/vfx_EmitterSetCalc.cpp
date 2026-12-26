// An emitter set's frame (System::CalcEmitterSet, EmitterSet::Calc), and its end.

#include "engine/engine_System.h"
#include "nn/os/os_Atomic.h"
#include "nn/os/os_Tick.h"
#include "nn/util/util_Math.h"
#include "nn/vfx/vfx_EmitterCalc.h"
#include "ounce/ounce_WorldFreeze.h"

namespace nn::vfx {
namespace {

constexpr s32 BitsPerWord = 64;

u64 GetBit(s32 index) {
    return u64{1} << (index % BitsPerWord);
}

// Other sets' jobs change their bits of the same word
void SetBitAtomic(u64* pBits, s32 index) {
    nn::os::AtomicRef<u64>(pBits[index / BitsPerWord]).fetch_or(GetBit(index), nn::os::MemoryOrder_Relaxed);
}

void ClearBitAtomic(u64* pBits, s32 index) {
    nn::os::AtomicRef<u64>(pBits[index / BitsPerWord]).fetch_and(~GetBit(index), nn::os::MemoryOrder_Relaxed);
}

bool TestBit(const u64* pBits, s32 index) {
    return (pBits[index / BitsPerWord] & GetBit(index)) != 0;
}

}  // namespace

bool System::IsSetCopied(s32 index) const {
    return TestBit(m_pCopiedSetBits, index);
}

void System::ClearSetCopied(s32 index) {
    ClearBitAtomic(m_pCopiedSetBits, index);
}

void System::InvokeEmitterSetCalcBegin(EmitterSet* pEmitterSet, EmitterSetCalcInfo& info) {
    for (CallbackObject* pObj : m_EsetCalcBegin) pObj->OnEmitterSetCalcBegin(pEmitterSet, info);
}

void System::InvokeEmitterSetCalcEnd(EmitterSet* pEmitterSet, EmitterSetCalcInfo& info) {
    for (CallbackObject* pObj : m_EsetCalcEnd) pObj->OnEmitterSetCalcEnd(pEmitterSet, info);
}

EmitterState System::CheckEmitterSetState(f32 step, EmitterSet* pEmitterSet, StateCallbackInfo& info) {
    EmitterState state = EmitterState_Continue;
    for (CallbackObject* pObj : m_EsetState) {
        const EmitterState wanted = pObj->OnEmitterSetState(step, pEmitterSet, info);
        if (wanted == EmitterState_Finish) return EmitterState_Finish;
        if (wanted == EmitterState_Stop) state = EmitterState_Stop;
    }
    return state;
}

bool EmitterSet::IsFinishDeferred() const {
    return m_pCalcedSetBits != nullptr && m_Index >= 0 && TestBit(m_pCalcedSetBits, m_Index);
}

void EmitterSet::Finish(bool isForced) {
    if ((m_IsFinished & 1) != 0) return;
    if (!isForced && IsFinishDeferred()) {
        m_IsFinishPending = 1;
        return;
    }
    m_IsFinished = 1;
    if (m_IsEmitterListReady != 1) return;
    for (s32 i = 0; i < m_AllEmitterCount; ++i) {
        if (m_ppAllEmitters[i] != nullptr) m_ppAllEmitters[i]->Finish();
    }
}

void EmitterSet::Fade(bool isForced) {
    if ((m_IsFading & 1) != 0) return;
    if (!isForced && IsFinishDeferred()) {
        m_IsFadePending = 1;
        return;
    }
    m_IsFading = 1;
    if (m_IsEmitterListReady != 1) return;
    for (s32 i = 0; i < m_AllEmitterCount; ++i) {
        if (m_ppAllEmitters[i] != nullptr) m_ppAllEmitters[i]->Stop();
    }
}

void EmitterSet::KillAllParticles(const EmitterCalcInfo& info) {
    for (s32 i = 0; i < m_AllEmitterCount; ++i) m_ppAllEmitters[i]->KillAllParticles(info);
}

bool EmitterSet::AreAllEmittersFinished() const {
    for (s32 i = 0; i < m_AllEmitterCount; ++i) {
        if (!m_ppAllEmitters[i]->IsFinished()) return false;
    }
    return true;
}

// The first step since the GPU's last copy: nothing is to be copied yet
void Emitter::BeginCopyInterval() {
    m_IsFirstCalc = 1;
    if (IsCpuEmitter()) m_AttributeBuffer.ClearDirtyRange();
}

// The emitter's frame as a part of its set's
void Emitter::CalcInSet(f32 step, EmitterSet* pEmitterSet, const EmitterSetCalcInfo& setInfo, EmitterCalcInfo& info) {
    if (!IsInitialized()) {
        if (m_IsFinished != 0) {
            KillAllParticles(info);
        } else {
            m_SetMatrix = pEmitterSet->GetMatrix();
            m_Time += step;
        }
        return;
    }
    if (IsFinished()) {
        KillAllParticles(info);
        return;
    }
    if (setInfo.isFirstCalc == 1) BeginCopyInterval();
    UpdateState(step, pEmitterSet, setInfo);
    if (m_pParent != nullptr) return;

    if (m_IsFirstCalc == 1) {
        m_TimeSinceCopy = 0.0f;
        m_IsFirstCalc = 0;
        if (IsComputeEmitter()) {
            setInfo.pComputeGroup->ppEmitters[(*setInfo.pComputeCount)++] = this;
            engine::CountVfx(engine::VfxCount::ComputeQueued, 1, pEmitterSet->GetName());
        }
    }
    Calc(step, info);
    pEmitterSet->AddCalcedEmitter(*this, info);
}

// A finished emitter is emptied before its live count is summed
void EmitterSet::AddCalcedEmitter(Emitter& emitter, const EmitterCalcInfo& info) {
    ++m_EmitterCalcCount;
    if (!emitter.IsFinished()) {
        m_MethodMask |= emitter.GetMethodMask();
        m_RendererMaskA0 |= emitter.GetRendererMaskA0();
        m_RendererMaskA8 |= emitter.GetRendererMaskA8();
    } else {
        emitter.KillAllParticles(info);
    }
    ++m_CalcedEmitterCount;
    const s32 liveCount = emitter.GetLiveCount();
    if (emitter.IsCpuEmitter()) m_CpuParticleCount += liveCount;
    if (emitter.IsComputeEmitter()) m_ComputeParticleCount += liveCount;
    if (emitter.GetCalcType() == EmitterCalcType_Gpu) m_GpuParticleCount += liveCount;
}

void EmitterSet::CalcStep(f32 step, EmitterSetCalcInfo& info, s32 core, bool isCatchUp) {
    EmitterCalcInfo emitterInfo;
    emitterInfo.pSystem = info.pSystem;
    emitterInfo.pEmitterSet = this;
    emitterInfo.pCurveFunctions = info.pCurveFunctions;
    emitterInfo.userData = info.userData;
    emitterInfo.pComputeGroup = info.pComputeGroup;
    emitterInfo.pComputeCount = info.pComputeCount;
    emitterInfo.core = core;
    emitterInfo.isCatchUp = isCatchUp ? 1 : 0;

    AttributeUpdateArgs update;
    update.pOwner = this;
    m_Attributes.UpdateAnimations(update);
    if (m_InitPendingEmitterCount > 0) InitPendingEmitters(info);

    for (s32 i = 0; i < m_AllEmitterCount; ++i) m_ppAllEmitters[i]->CalcInSet(step, this, info, emitterInfo);

    if (m_Time >= m_Duration) {
        m_Time = 0.0f;
        m_Duration = info.pSystem->GetDuration();
    }
    m_Time += step;
    if (m_InitPendingEmitterCount > 0 || !AreAllEmittersFinished()) return;
    if ((m_IsFinished & 1) != 0) return;
    m_IsFinished = 1;
    if (m_AllEmitterCount == 0 || (m_IsEmitterListReady & 1) == 0) return;
    for (s32 i = 0; i < m_AllEmitterCount; ++i) {
        if (m_ppAllEmitters[i] != nullptr) m_ppAllEmitters[i]->Finish();
    }
}

void EmitterSet::Calc(f32 step, EmitterSetCalcInfo& info, s32 core) {
    System* pSystem = info.pSystem;
    pSystem->ProcessPendingFinish(this);
    if ((m_IsFinished & 1) != 0) return;

    m_EmitterCalcCount = 0;
    m_ComputeParticleCount = 0;
    m_GpuParticleCount = 0;
    m_CalcedEmitterCount = 0;
    m_CpuParticleCount = 0;
    m_Value3b8 = 0;
    m_MethodMask = 0;
    const nn::os::Tick startTick = nn::os::GetSystemTick();
    pSystem->InvokeEmitterSetCalcBegin(this, info);

    const bool isCopied = pSystem->IsSetCopied(m_Index);
    if (isCopied) pSystem->ClearSetCopied(m_Index);
    bool isReady = true;
    if (m_IsInitPending == 1) {
        m_IsInitPending = 0;
        isReady = Init(info);
    }
    if (isReady) {
        info.isFirstCalc = isCopied ? 1 : 0;
        if (m_CatchUpTime > 0.0f) {
            // up to the next whole frame, then whole frames, then the rest
            const f32 fraction = nn::util::math::fmod(m_Time, 1.0f);
            if (fraction > 0.0f) {
                const f32 first = (1.0f - fraction <= m_CatchUpTime) ? 1.0f - fraction : m_CatchUpTime;
                CalcStep(first, info, core, true);
                m_CatchUpTime -= first;
                info.isFirstCalc = 0;
            }
            while (m_CatchUpTime >= 1.0f) {
                CalcStep(1.0f, info, core, true);
                m_CatchUpTime -= 1.0f;
                info.isFirstCalc = 0;
            }
            if (m_CatchUpTime > 0.0f) {
                CalcStep(m_CatchUpTime, info, core, true);
                m_CatchUpTime = 0.0f;
                info.isFirstCalc = 0;
            }
        }
        CalcStep(step, info, core, false);
        if (m_pCalcedSetBits != nullptr && m_Index >= 0) SetBitAtomic(m_pCalcedSetBits, m_Index);
    } else {
        m_IsFinished = 1;
    }

    info.calcTime = nn::os::ConvertToTimeSpan(nn::os::GetSystemTick() - startTick);
    pSystem->InvokeEmitterSetCalcEnd(this, info);
}

void System::ProcessPendingFinish(EmitterSet* pEmitterSet) {
    bool isFinish = false;
    if (!pEmitterSet->TakePendingFinish(&isFinish)) return;
    ClearBitAtomic(m_pCalcedSetBits, pEmitterSet->GetIndex());
    if (isFinish) {
        pEmitterSet->Finish(true);
    } else {
        pEmitterSet->Fade(true);
    }
}

// True: an end that waited can be carried out now
bool EmitterSet::TakePendingFinish(bool* pOutIsFinish) {
    const bool isFinish = m_IsFinishPending != 0;
    if (!isFinish && (m_IsFadePending & 1) == 0) return false;
    m_IsFinishPending = 0;
    m_IsFadePending = 0;
    if ((m_IsFinished & 1) != 0) return false;
    *pOutIsFinish = isFinish;
    return true;
}

void System::CalcEmitterSet(f32 step, EmitterSet* pEmitterSet, u64 groupMask, s32 core) {
    if (ounce::GetWorldFreeze().HoldsClocks()) step = 0.0f;   // DEVIATION(world-freeze)
    CoreCalcResult& result = m_pCoreCalcResults[core];
    result.pCurveFunctions = m_pCalcResource->pCurveFunctions;

    if ((pEmitterSet->GetCalcGroupMask() & groupMask) != 0 && pEmitterSet->GetValue360() == 0) {
        ProcessPendingFinish(pEmitterSet);

        StateCallbackInfo stateInfo;
        stateInfo.pSystem = this;
        stateInfo.pEmitterSet = pEmitterSet;
        stateInfo.userData = result.userData;
        switch (CheckEmitterSetState(step, pEmitterSet, stateInfo)) {
        case EmitterState_Continue:
            break;
        case EmitterState_Finish:
            pEmitterSet->Finish(true);
            break;
        case EmitterState_Stop:
            pEmitterSet->Fade(true);
            break;
        }

        if (pEmitterSet->IsFinished()) {
            EmitterCalcInfo info;
            info.pSystem = this;
            info.pEmitterSet = pEmitterSet;
            info.pCurveFunctions = result.pCurveFunctions;
            info.userData = result.userData;
            info.pComputeGroup = &m_pComputeGroups[core];
            info.pComputeCount = &m_pComputeCounts[core];
            info.core = core;
            pEmitterSet->KillAllParticles(info);
        } else if (pEmitterSet->GetValue368() == 0) {
            EmitterSetCalcInfo info;
            info.pCurveFunctions = result.pCurveFunctions;
            info.pSystem = this;
            info.pComputeGroup = &m_pComputeGroups[core];
            info.pComputeCount = &m_pComputeCounts[core];
            info.userData = result.userData;
            pEmitterSet->Calc(step, info, core);
            ++result.emitterSetCalcCount;
            result.emitterCalcCount += pEmitterSet->GetEmitterCalcCount();
        }
    }
    pEmitterSet->AddToResult(result);
}

void EmitterSet::AddToResult(CoreCalcResult& result) const {
    ++result.emitterSetCount;
    result.emitterCount += m_AllEmitterCount;
    result.cpuParticleCount += m_CpuParticleCount;
    result.computeParticleCount += m_ComputeParticleCount;
    result.gpuParticleCount += m_GpuParticleCount;
    result.pGroupMasks[m_GroupIndex] |= m_MethodMask;
    result.pGroupRendererMasksA0[m_GroupIndex] |= m_RendererMaskA0;
    result.pGroupRendererMasksA8[m_GroupIndex] |= m_RendererMaskA8;
}

}  // namespace nn::vfx
