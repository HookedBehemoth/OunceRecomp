#include "game/game_SceneComponents.h"

#include "nn/os/os_Thread.h"

namespace game {

const void* SceneComponents::Get(Index index, const void* pType) const {
    if ((flags & Flag_OwnerOnly) != 0 &&
        pOwner->pThread != reinterpret_cast<const gsys::ThreadObject*>(nn::os::GetTlsValue(gsys::s_pThreadRegistry->threadSlot))) {
        return nullptr;
    }
    const SceneComponent* pComponent = pTable != nullptr && index < pTable->count ? pTable->ppItems[index] : nullptr;
    return pComponent != nullptr ? pComponent->Cast(pType) : nullptr;
}

}  // namespace game
