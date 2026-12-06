// An emitter's end (Emitter::Finish, Stop), and what asks for it.
#include "nn/vfx/vfx_EmitterCalc.h"

namespace nn::vfx {

void Emitter::Finish() {
    m_LiveCount = 0;
    m_IsFinished = 1;
}

void Emitter::Stop() {
    m_IsStopping = 1;
    if (m_pOwner->isFinishedByStop == 1) Finish();
}

EmitterState Emitter::CheckModuleState(f32 step, EmitterStateInfo& info) {
    EmitterState state = EmitterState_Continue;
    for (const u8 index : m_StateModules) {
        const EmitterState wanted = m_ppModules[index]->OnStateCheck(step, info);
        if (wanted == EmitterState_Finish) return EmitterState_Finish;
        if (wanted == EmitterState_Stop) state = EmitterState_Stop;
    }
    return state;
}

EmitterState System::CheckEmitterState(f32 step, Emitter* pEmitter, StateCallbackInfo& info) {
    EmitterState state = EmitterState_Continue;
    for (CallbackObject* pObj : m_EmitterState) {
        const EmitterState wanted = pObj->OnEmitterState(step, pEmitter, info);
        if (wanted == EmitterState_Finish) return EmitterState_Finish;
        if (wanted == EmitterState_Stop) state = EmitterState_Stop;
    }
    return state;
}

// What its modules, then the system's callbacks want
void Emitter::UpdateState(f32 step, EmitterSet* pEmitterSet, const EmitterSetCalcInfo& setInfo) {
    System* pSystem = setInfo.pSystem;
    EmitterStateInfo info;
    info.pSystem = pSystem;
    info.pEmitterSet = pEmitterSet;
    info.userData = setInfo.userData;
    switch (CheckModuleState(step, info)) {
    case EmitterState_Continue:
        break;
    case EmitterState_Finish:
        Finish();
        break;
    case EmitterState_Stop:
        Stop();
        break;
    }
    if (IsFinished()) return;

    StateCallbackInfo callbackInfo;
    callbackInfo.pSystem = pSystem;
    callbackInfo.pEmitterSet = pEmitterSet;
    callbackInfo.userData = setInfo.userData;
    switch (pSystem->CheckEmitterState(step, this, callbackInfo)) {
    case EmitterState_Continue:
        break;
    case EmitterState_Finish:
        Finish();
        break;
    case EmitterState_Stop:
        Stop();
        break;
    }
}

}  // namespace nn::vfx
