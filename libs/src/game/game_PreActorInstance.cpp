// The pre-actors' instances: their fade and their own random number
#include <charconv>

#include "game/game_PreActorRenderer.h"
#include "nn/util/util_Hash.h"

namespace game {

namespace {

constexpr u16 InstanceFlag_Fades = 1u << 2;
constexpr u8 WholeFade = 255;
constexpr usize MaxDigits = 20;

}  // namespace

void UpdateInstanceFade(gsys::ModelInstance& instance, ActorSlot* pSlot, const nn::g3d::ShapeMemberTable& table) {
    if (pSlot == nullptr) return;
    if (pSlot->pInfo == nullptr ||
        (pSlot->flags98 & ActorSlot::Flag98_DisplayMask) != ActorSlot::Flag98_DisplayValue) {
        instance.SetOpacity(1.0f, table);
        instance.flags &= static_cast<u16>(~InstanceFlag_Fades);
        pSlot->fade = WholeFade;
        return;
    }
    const f32 opacity = GetSlotOpacity(*pSlot);
    const bool isFading = (instance.flags & InstanceFlag_Fades) != 0;
    if (opacity >= 1.0f) {
        if (!isFading) return;
        instance.SetOpacity(1.0f, table);
        instance.flags &= static_cast<u16>(~InstanceFlag_Fades);
        return;
    }
    instance.SetOpacity(opacity, table);
    instance.flags |= InstanceFlag_Fades;
    ++pSlot->fade;
}

f32 CalcPlacementRandom(u64 id) {
    char digits[MaxDigits];
    const char* pEnd = std::to_chars(digits, digits + MaxDigits, id).ptr;
    const u32 hash = nn::util::CalculateMurmur3Hash32(digits, static_cast<usize>(pEnd - digits), 0);
    return static_cast<f32>(hash) / 4294967296.0f;
}

}  // namespace game
