#pragma once

#include <atomic>
#include <cstdint>

#include "host/host_Mutex.h"
#include "host/media/host_Keys.h"
#include "vk_api.h"

namespace ounce {

/// What presses each of the Switch's buttons: an input of the gamepads by its position (the Xbox pad's bottom face button is the
/// Switch's bottom one, B) and two keys; after the buttons (HOS_KEY_*) the keys alone of the left stick's and the camera's
/// directions. A key can be a mouse button, which counts only while the mouse is captured. From the pad_ and key_ settings
/// (key codes are Windows'), and the menu changes them while the game reads them
class Controls {
public:
    static constexpr int kButtonCount = HOS_SW_N, kKeyCount = HOS_KEY_N;

    constexpr Controls() = default;

    /// The gamepad input that presses a button (HOS_PAD_*), -1: none
    int GetPadInput(int button);
    /// A control's first or second key, 0: none
    int GetKey(int control, int slot);
    /// The input's old button gets this button's old input, so that none is left without
    void SetPadInput(int button, int input);
    /// The key is taken from the control that had it
    void SetKey(int control, int slot, int key);
    void Reset();

    /// The buttons that the gamepads' inputs (1 << HOS_PAD_*) press
    uint64_t MapPad(uint64_t inputs);

    /// Once a read: a mouse button counts from when it was up with the mouse captured, so the click that captures it never
    /// reaches the game
    void ArmMouse(bool isCaptured);
    /// Whether one of the control's keys is down; `withMouse`: also the mouse's buttons that are armed. Enter with Alt is no
    /// key: it changes to fullscreen
    bool IsDown(int control, bool withMouse);

private:
    void Load();
    void SetDefaults();

    host::Once m_Loaded;
    std::atomic<int32_t> m_PadInputs[kButtonCount]{};
    std::atomic<int32_t> m_Keys[kKeyCount][2]{};
    bool m_IsMouseArmed[5]{};
};
Controls& GetControls();

/// Whether the key, or mouse button, is down in the focused window
bool IsHeld(host::media::Key key);

}  // namespace ounce
