// The local lights' visibility, read back from the GPU at the start of a frame
#include "gsys/gsys_LocalShadow.h"
#include "nn/os/os_Mutex.h"

namespace gsys {

void LocalShadowLight::ReadVisibility() {
    constexpr s32 kMemberSum = 0;
    constexpr u32 kSumOfCell = 12;
    agl::ShaderStorageBlock& block = GetVisibilityBlock();
    block.InvalidateCurrentCopy();
    block.AskCpuRead(sizeof(f32));
    f32& sum = *reinterpret_cast<f32*>(block.GetMemberData(kMemberSum));
    visibility = sum / static_cast<f32>(visibilityCells * kSumOfCell);
    if (visibility > 1.0f) visibility = 1.0f;
    if (visibility < 0.0f) visibility = 0.0f;
    sum = 0.0f;
    block.FlushCurrentCopy();
}

void LocalShadowManager::ReadLightVisibility() {
    if (NN_UTIL_HAS_ANY(flags, LocalManagerFlag::kNoVisibility)) return;
    nn::os::LockMutex(&mutex);
    for (s32 i = 0; i < activeLightCount; i++) {
        LocalShadowLight& light = *ppActiveLights[i]->pLight;
        if ((light.flags & LocalLightFlag::kBox14) != 0) light.ReadVisibility();
    }
    nn::os::UnlockMutex(&mutex);
}

}  // namespace gsys
