// The pre-actors' instances: their fade and their own random number
#include <charconv>

#include "game/game_PreActorRenderer.h"
#include "nn/util/util_Hash.h"

namespace game {

namespace {

constexpr u8 WholeFade = 255;
constexpr usize MaxDigits = 20;

}  // namespace

void PreActorRenderInfo::UpdateInstanceFade(gsys::ModelInstance& instance) const {
    // (while it fades, the model's event sink hears of the instance every frame)
    constexpr u16 Fades = gsys::ModelInstanceFlag::kEvent;
    ActorSlot* pSlot = GetInstanceSlot(instance);
    if (pSlot == nullptr) return;
    if (pSlot->pInfo == nullptr ||
        (pSlot->stateFlags & ActorSlot::State_DisplayMask) != ActorSlot::State_DisplayValue) {
        instance.SetOpacity(1.0f);
        instance.flags &= static_cast<u16>(~Fades);
        pSlot->fade = WholeFade;
        return;
    }
    const f32 opacity = GetActorJudge().GetSlotOpacity(*pSlot);
    // (the game tests "under 1": a NaN counts as whole)
    const bool isWhole = !(opacity < 1.0f);
    if ((instance.flags & Fades) == 0) {
        if (isWhole) return;
        instance.SetOpacity(opacity);
        instance.flags |= Fades;
    } else {
        if (isWhole) {
            instance.SetOpacity(1.0f);
            instance.flags &= static_cast<u16>(~Fades);
            return;
        }
        instance.SetOpacity(opacity);
    }
    ++pSlot->fade;
}

f32 CalcPlacementRandom(u64 id) {
    char digits[MaxDigits];
    const char* pEnd = std::to_chars(digits, digits + MaxDigits, id).ptr;
    const u32 hash = nn::util::CalculateMurmur3Hash32(digits, static_cast<usize>(pEnd - digits), 0);
    return static_cast<f32>(hash) / 4294967296.0f;
}

}  // namespace game
