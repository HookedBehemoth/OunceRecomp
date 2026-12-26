#pragma once

#include <atomic>
#include <cstdint>
#include <span>

#include "host/host_Mutex.h"
#include "host/media/host_Motion.h"
#include "ounce_InputScript.h"
#include "ounce_MouseStick.h"
#include "ounce_PadState.h"

namespace ounce {

/// The one controller that the game sees: every gamepad, the keyboard and the mouse at once, a test's presses and scenario, or
/// a replayed recording. The game reads it from several threads
class PlayerInput {
public:
    constexpr PlayerInput() = default;

    /// The controller's state now
    PadState ReadPad();
    /// The last readings of the motion sensors, newest first: how many; 0: none, the controller lies still
    int ReadMotion(std::span<host::media::MotionSample> out);

    /// When the game last read the pad (host::NowNs); 0: never
    int64_t GetLastReadNs() const { return m_LastReadNs.load(std::memory_order_relaxed); }

private:
    void StartScript();
    int64_t GetScriptMs(int64_t nowNs) const;
    bool ReadScripted(int64_t nowNs, PadState* pState);
    void ReadGamepads(int64_t nowNs, bool isStale, PadState* pState);
    void ReadKeysAndMouse(int64_t nowNs, PadState* pState);
    bool IsInFront();
    int ReadTurn(std::span<host::media::MotionSample> out);

    host::Mutex m_Mutex;   ///< all below
    bool m_IsScriptStarted = false;
    InputScript* m_pScript = nullptr;
    LiveInput m_Live;
    int64_t m_ScriptStartNs = 0;

    bool m_WasInFront = true;
    int64_t m_NextGamepadNs = 0;
    PadState m_Gamepads;
    int m_GamepadCount = 0;
    MouseStick m_Stick;
    bool m_WasSlower = false, m_WasFaster = false;   ///< the sensitivity's keys

    /// The motion that a script's gyroscope presses make
    struct Turn {
        host::media::MotionSample samples[host::media::kMotionHistory]{};   ///< the newest at `head`
        int head = 0, count = 0;
        int64_t number = 0, ms = -1;   ///< (ms -1: no press is held)
        float yaw = 0, pitch = 0;      ///< turns
    } m_Turn;

    std::atomic<int64_t> m_LastReadNs{0};
};
PlayerInput& GetPlayerInput();

/// The mouse as the camera itself, or as the right stick (setting::MOUSE_CAMERA)
enum class MouseCameraSetting { Stick, Native };

/// The mouse's motion for the camera since the last call, recorded or replayed as the pad is
struct CameraMotion {
    int32_t x = 0, y = 0;   ///< (y down)
    double sensitivity = 0;
    bool isCaptured = false;
};
CameraMotion TakeCameraMotion();

}  // namespace ounce
