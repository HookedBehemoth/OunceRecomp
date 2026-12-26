#pragma once

#include "nn/types.h"
#include "nn/util/util_MathTypes.h"

namespace gsys {
struct EventManager;
extern const EventManager* const s_pEventManager;
}  // namespace gsys

namespace game {

struct ActorFadeOwner;

/// GameData's Sequence.IsLoadingBanc: a map loads. Any thread, from the start on
bool IsLoadingMap();
/// An event plays
bool IsEventPlaying();

/// Where the player is looked at from, and how much of its model is shown
struct PlayerView {
    nn::util::Float3 eye;
    f32 alpha;
    f32 shownMax;
    u8 hiddenBits;      // any: hidden
};
PlayerView GetPlayerView(const ActorFadeOwner& player);

}  // namespace game
