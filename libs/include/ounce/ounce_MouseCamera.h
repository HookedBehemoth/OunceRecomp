#pragma once

#include <cstddef>

#include "nn/os/os_Atomic.h"
#include "nn/types.h"

namespace game {
struct PlayerCamera;
}  // namespace game

namespace ounce {

/// Native mouse look (mouse_camera=native, off by default): the captured mouse turns the player camera's own yaw and pitch, 0.1 degrees
/// a count at sensitivity 1, with no dead zone, no response curve, no smoothing and no top speed, in place of the mouse as the right
/// stick (ounce_MouseStick.h).
///
/// It leaves the camera's state as it is: written there, the game puts it back, and the angles with it, in the next frame. So a pitch
/// that the mouse chose eases back as one that the game chose does, while the yaw stays
class MouseCamera {
public:
    enum class Owner {
        Nobody,   ///< the mouse is not captured
        Camera,
        Stick,    ///< no player camera is the view now: the pause menu, a cutscene, first person
    };

    constexpr MouseCamera() = default;

    /// Before each update of the player's camera, on the game's thread
    void Turn(game::PlayerCamera& camera);
    /// With each read of the controller, on any of the game's threads: whose the mouse's motion is
    Owner GetOwner();
    /// A line of state that the game's input decides, for an input recording's checks: the camera's yaw and pitch, which the check
    /// compares, then after a '|' the sum of its other floats of a plausible size (its eye, target and the rest, which follow Link),
    /// reported only: one of them differed between two replays from their start. False before a player camera ran
    bool WriteState(char* pOut, size_t size) const;

private:
    static constexpr int kLogged = 8;

    bool IsView(const game::PlayerCamera& camera);

    nn::os::Atomic<s64> m_LastTurnNs{0};
    nn::os::Atomic<const game::PlayerCamera*> m_pCamera{nullptr};   ///< the last updated, whether or not the mouse turns it
    nn::os::Atomic<bool> m_IsLogged{false};
    // (the thread's that updates the camera)
    const game::PlayerCamera* m_pTurned = nullptr;
    s64 m_Moves = 0;
    int m_Cameras = 0, m_OtherStates = 0;
    u32 m_Others[kLogged]{};
};
MouseCamera& GetMouseCamera();

}  // namespace ounce
