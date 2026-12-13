// The effects' calc, and the pipelines' effects in the emitter groups
#include "gsys/gsys_VfxDraw.h"
#include "nn/os/os_Tick.h"
#include "nn/vfx/vfx_System.h"

namespace gsys {

void VfxGroupEffects::Add(PipelineEffects& effects) {
    for (s32 i = 0; i < count; ++i) {
        if (pItems[i] == &effects) return;
    }
    pItems[count] = &effects;
    count += 1;
}

void PipelineEffects::AddGroup(VfxManager& manager, s32 group, u32 view) {
    nn::os::LockMutex(&manager.groupsMutex);
    manager.groups[group].Add(*this);
    nn::os::UnlockMutex(&manager.groupsMutex);
    groupViews[group] |= 1u << (view & 31);
}

void VfxManager::CalcGroups() {
    for (s32 group = 0; group < GroupCount; ++group) CalcVfxGroup(*pSystem, group, pSystem->GetDrawPass());
}

void VfxManager::Calc() {
    if (!nn::util::HasAny(flags, VfxManagerFlag::NoCalcItems) && nn::util::HasAny(flags, VfxManagerFlag::CalcItems)) {
        for (VfxGroupEffects& group : groups) {
            for (s32 i = 0; i < group.count; ++i) group.pItems[i]->Calc();
        }
        PrepareCalc();
        CalcGroups();
        return;
    }

    if ((isCalcTimed & 1) == 0) {
        calcStart = static_cast<u64>(nn::os::GetSystemTick());
        isCalcTimed = 1;
    }
    CalcGroups();
    if (isCalcTimed == 1) {
        const u64 end = static_cast<u64>(nn::os::GetSystemTick());
        isCalcTimed = 0;
        ProfileTicks(VfxProfileSlot::Calc) += end - calcStart;
    }
}

}  // namespace gsys
