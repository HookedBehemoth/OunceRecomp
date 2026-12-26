// Each update of the player: whether he is in play (ounce_Player.h), and the commands of a scenario (scenario.cpp)
#include <cstring>

#include "game/game_PlayState.h"
#include "hos.h"
#include "image_symbols.h"
#include "patches.h"

namespace {

/// Whether the player actor's movement component is Link's: other actors have its class too, and the resource tells
bool IsLink(uint64_t actor) {
    constexpr uint64_t kComponents = 0x270, kMovement = 0x320, kActor = 0x18, kLifeActor = 0x1d50, kResource = 0x10, kName = 0x58;
    if (!hos_guest_range(actor, kComponents + 8) || At<const uint64_t*>(actor) != g_player_actor_vtbl) return false;
    const uint64_t components = At<uint64_t>(actor + kComponents);
    if (!hos_guest_range(components, kMovement + 8)) return false;
    const uint64_t movement = At<uint64_t>(components + kMovement);
    if (movement < kLifeActor || !hos_guest_range(movement, kActor + 8) || At<uint64_t>(movement + kActor) != actor) return false;
    const uint64_t link = movement - kLifeActor;
    if (!hos_guest_range(link, kResource + 8) || At<const uint64_t*>(link) != g_life_actor_vtbl) return false;
    const uint64_t resource = At<uint64_t>(link + kResource);
    return resource != 0 && hos_guest_range(resource, kName + 8) && std::memcmp(&At<char>(resource + kName), "Player", 7) == 0;
}

}  // namespace

int game_loading(void) { return game::IsLoadingMap(); }

// (actor_movement's step, once a frame)
PATCH_AT(0x82c41728, word(0xf9000bea), after, none, player_update, guest(computed), as(x19, actor), sp) {
    if (!IsLink(actor)) return;
    const bool hasEvent = game::IsEventPlaying(), isLoading = game::IsLoadingMap();
    hos_player_update(isLoading, hasEvent);
    RunScenarioCommands(actor, sp, !isLoading && !hasEvent);
}
