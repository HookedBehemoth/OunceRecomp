#pragma once

#include <atomic>
#include <cstdint>

namespace ounce {

/// Whether the player plays, as the game's patches tell at each update of him (hos_player_update). Times are presents
class Player {
public:
    /// isLoading: a map loads; hasEvent: an event plays
    void OnUpdate(bool isLoading, bool hasEvent);
    /// He was updated within the last presents, with neither
    bool IsInPlay(int64_t present) const { return present - m_LastInPlay.load(std::memory_order_relaxed) <= 3; }
    /// The first such update; -1: none yet
    int64_t GetFirstInPlay() const { return m_FirstInPlay.load(std::memory_order_relaxed); }

private:
    enum State { State_InPlay, State_Event, State_Loading, State_None };
    static constexpr int64_t kNever = -1000;

    std::atomic<int64_t> m_LastInPlay{kNever}, m_FirstInPlay{-1};
    std::atomic<State> m_State{State_None};
    std::atomic<int> m_Logged{0};
};
Player& GetPlayer();

/// Which present the shots of a run count from (shots_from): the one after the first in play, or the one after the scenario's anchor
enum class ShotsFrom { Start, InPlay, Scenario };
ShotsFrom GetShotsFrom();
/// The first call counts
void SetShotsAnchor(int64_t present);
/// -1: not yet
int64_t GetShotsAnchor();

}  // namespace ounce
