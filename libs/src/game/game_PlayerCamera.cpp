#include "game/game_PlayerCamera.h"

#include "ounce/ounce_MouseCamera.h"

namespace game {

void UpdatePlayerCamera(PlayerCamera* pCamera, const PlayerCameraInput* pInput,
                        engine::Original<void(PlayerCamera*, const PlayerCameraInput*)> original) {
    // (its speeds would become NaN, and the main view, which takes no NaN over, would stand still for the rest of the run. The frame after
    // a freeze has no step either)
    if (pInput->step == 0.0f) return;
    ounce::GetMouseCamera().Turn(*pCamera);
    original(pCamera, pInput);
}

}  // namespace game
