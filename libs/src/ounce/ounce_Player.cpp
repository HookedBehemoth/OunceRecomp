#include "ounce_Player.h"

#include "game_hooks.h"
#include "host/host_Log.h"
#include "host/host_Settings.h"
#include "ounce/ounce_SettingKeys.h"
#include "ounce_PresentNumber.h"
#include "vk_Renderer.h"

namespace ounce {

namespace {

constinit Player s_Player;
constinit std::atomic<int64_t> s_ShotsAnchor{-1};

}  // namespace

Player& GetPlayer() { return s_Player; }

void Player::OnUpdate(bool isLoading, bool hasEvent) {
    constexpr int kMostLogged = 100;
    static const char* const kNames[] = {"in play", "an event plays", "a map loads"};
    const int64_t present = GetPresentNumber();
    const State state = isLoading ? State_Loading : hasEvent ? State_Event : State_InPlay;
    m_LastInPlay.store(state == State_InPlay ? present : kNever, std::memory_order_relaxed);
    int64_t none = -1;
    if (state == State_InPlay && m_FirstInPlay.load(std::memory_order_relaxed) < 0 && m_FirstInPlay.compare_exchange_strong(none, present)) {
        if (GetShotsFrom() == ShotsFrom::InPlay) SetShotsAnchor(present);
        if (GetShotsFrom() != ShotsFrom::Scenario) game_streams_from_here();
    }
    if (m_State.exchange(state, std::memory_order_relaxed) != state && m_Logged.fetch_add(1, std::memory_order_relaxed) < kMostLogged) {
        host::Log("player: %s (present %lld)", kNames[state], static_cast<long long>(present));
    }
}

ShotsFrom GetShotsFrom() { return static_cast<ShotsFrom>(host::GetSettings().Get(setting::SHOTS_FROM)); }
void SetShotsAnchor(int64_t present) {
    int64_t none = -1;
    if (!s_ShotsAnchor.compare_exchange_strong(none, present)) return;
    vk::SetShotsAnchor();
    if (GetShotsFrom() == ShotsFrom::Scenario) game_streams_from_here();
}
int64_t GetShotsAnchor() { return s_ShotsAnchor.load(std::memory_order_relaxed); }

}  // namespace ounce

extern "C" {
// (the game's patches; hos_first_in_play the renderer too: libs/include/vk/host.h)
void hos_player_update(int loading, int event_playing) { ounce::GetPlayer().OnUpdate(loading != 0, event_playing != 0); }
long long hos_first_in_play(void) { return ounce::GetPlayer().GetFirstInPlay(); }
long long hos_shots_anchor(void) { return ounce::GetShotsAnchor(); }
}
