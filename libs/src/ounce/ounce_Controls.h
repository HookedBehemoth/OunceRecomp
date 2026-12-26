#pragma once

#include <atomic>
#include <cstdint>

#include "host/host_Mutex.h"
#include "host/media/host_Keys.h"
#include "ounce_PadState.h"

namespace ounce {

/// What a gamepad presses, by its place, in SDL's order (South: the bottom face button, A on an Xbox pad)
enum class PadInput : int32_t {
    None = -1,
    South, East, West, North, Back, Guide, Start, LeftStick, RightStick, LeftShoulder, RightShoulder, Up, Down, Left, Right, LeftTrigger, RightTrigger,
};
constexpr int kPadInputCount = static_cast<int>(PadInput::RightTrigger) + 1;
constexpr uint64_t ToBit(PadInput input) { return uint64_t{1} << static_cast<int>(input); }

/// What a key presses: a button of the Switch's (Button's order), or a direction of the left stick or the camera
enum class Control : int32_t {
    A, B, X, Y, LeftStick, RightStick, L, R, ZL, ZR, Plus, Minus, Left, Up, Right, Down,
    MoveUp, MoveDown, MoveLeft, MoveRight, CameraUp, CameraDown, CameraLeft, CameraRight,
};
constexpr Control ToControl(Button button) { return static_cast<Control>(button); }

/// Whether the key, or mouse button, is down in the focused window
bool IsHeld(host::media::Key key);

/// What presses each of the Switch's buttons: an input of the gamepads by its position (the Xbox pad's bottom face button is the
/// Switch's bottom one, B) and two keys; the left stick's and the camera's directions have keys alone. A key can be a mouse button, which counts only while the mouse is captured. From the pad_ and key_ settings
/// (key codes are Windows'), and the menu changes them while the game reads them
class Controls {
public:
    static constexpr int kButtonCount = static_cast<int>(Button::Down) + 1, kKeyCount = static_cast<int>(Control::CameraRight) + 1;

    constexpr Controls() = default;

    PadInput GetPadInput(Button button);
    /// A control's first or second key, 0: none
    int GetKey(Control control, int slot);
    /// The input's old button gets this button's old input, so that none is left without
    void SetPadInput(Button button, PadInput input);
    /// The key is taken from the control that had it
    void SetKey(Control control, int slot, int key);
    void Reset();

    /// The buttons that the gamepads' inputs (ToBit) press
    uint64_t MapPad(uint64_t inputs);

    /// Once a read: a mouse button counts from when it was up with the mouse captured, so the click that captures it never
    /// reaches the game
    void ArmMouse(bool isCaptured);
    /// Once a read, first: a key that was pressed since the last one is down in this one, also if it was let go again. isUsed: the
    /// read is of the keyboard, else those are forgotten and the mouse's buttons are not armed any more
    void TakePresses(bool isUsed);
    /// Down now, or by TakePresses
    bool IsKeyDown(host::media::Key key) const { return IsHeld(key) || m_IsPressed[static_cast<uint8_t>(key)] != 0; }
    /// Whether one of the control's keys is down; `withMouse`: also the mouse's buttons that are armed. Enter with Alt is no
    /// key: it changes to fullscreen
    bool IsDown(Control control, bool withMouse);

private:
    void Load();
    void SetDefaults();

    host::Once m_Loaded;
    std::atomic<PadInput> m_PadInputs[kButtonCount]{};
    std::atomic<int32_t> m_Keys[kKeyCount][2]{};
    bool m_IsMouseArmed[5]{};
    uint8_t m_IsPressed[256]{};
};
Controls& GetControls();

}  // namespace ounce
