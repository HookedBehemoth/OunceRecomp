// The local depth shadows' lights: taking one.
#include "gsys/gsys_LocalShadow.h"

namespace gsys {

LocalShadowLightSlot* LocalShadowManager::TakeSlot(const LocalShadowLightArg& arg) {
    if (freeLightCount < 1) return nullptr;
    freeLightCount -= 1;
    LocalShadowLightSlot* pSlot = ppFreeLights[freeLightCount];
    if (pSlot == nullptr) return nullptr;
    if (activeLightCount < activeLightCapacity) {
        ppActiveLights[activeLightCount] = pSlot;
        activeLightCount += 1;
    }
    pSlot->Setup(arg);
    return pSlot;
}

s32 LocalShadowManager::CreateLight(const void* arg, u32 arg2, s32 type, const void* arg4) {
    const LocalShadowLightArg lightArg = {arg, arg2, type, arg4, this};
    nn::os::LockMutex(&mutex);
    const LocalShadowLightSlot* pSlot = TakeSlot(lightArg);
    nn::os::UnlockMutex(&mutex);
    if (pSlot == nullptr || NN_UTIL_HAS_ANY(pSlot->flags, LocalShadowLightSlotFlag::Failed)) return NoLight;

    EnvObject* pObject = pEnvObjects->GetObject(EnvObject::GetLocalShadowLightType(), static_cast<u32>(pSlot->lightIndex));
    pObject->AsLocalShadowLight()->Enable();
    return pSlot->lightIndex;
}

}  // namespace gsys
