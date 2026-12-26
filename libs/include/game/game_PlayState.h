#pragma once

namespace gsys {
struct EventManager;
extern const EventManager* const s_pEventManager;
}  // namespace gsys

namespace game {

/// GameData's Sequence.IsLoadingBanc: a map loads. Any thread, from the start on
bool IsLoadingMap();
/// An event plays
bool IsEventPlaying();

}  // namespace game
