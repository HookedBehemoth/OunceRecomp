#include "game/game_PlayState.h"

#include "game/game_ActorModelFade.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_NamedCamera.h"
#include "sead/sead_Camera.h"

namespace game {

// (not gsys::LookUpNamedFlag, which may call the game's code: input is read on threads that have none)
bool IsLoadingMap() {
    constexpr u32 kIsLoadingBanc = 0xef2b60c2;   // (MurmurHash3 of the name)
    const gsys::NamedFlagTable* const pFlags = gsys::s_pNamedFlags;
    if (pFlags == nullptr || pFlags->pSlots == nullptr) return false;
    const u32 size = pFlags->slotCount;
    for (u32 n = 0; n < size; ++n) {
        const gsys::NamedFlagSlot& slot = pFlags->pSlots[(kIsLoadingBanc % size + n) % size];
        if (slot.key == 0) return false;
        if (slot.key == kIsLoadingBanc) return slot.index < pFlags->valueCount && (pFlags->pValues[slot.index].value & 1) != 0;
    }
    return false;
}

PlayerView GetPlayerView(const ActorFadeOwner& player) {
    const ActorFadeModel& model = *player.pModelHolder->pModel;
    return {gsys::FindNamedCamera(*gsys::s_pCameraManager, "Main")->pCamera->getPos(), model.alpha, model.shownMax, model.hiddenBits};
}

bool IsEventPlaying() { return gsys::s_pEventManager != nullptr && gsys::s_pEventManager->pPlaying != nullptr; }

}  // namespace game
