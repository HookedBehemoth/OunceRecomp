#include "ounce_PlayerInput.h"

#include <algorithm>
#include <cmath>
#include <string>

#include "game_hooks.h"
#include "host/host_Clock.h"
#include "host/host_Log.h"
#include "host/host_Settings.h"
#include "host/media/host_Gamepads.h"
#include "host/os.h"
#include "ounce/ounce_MouseCamera.h"
#include "ounce/ounce_SettingKeys.h"
#include "ounce_Controls.h"
#include "ounce_InputRecording.h"
#include "ounce_Scenario.h"

namespace ounce {

namespace {

using host::media::Key;
using host::media::MotionSample;

constexpr float kTau = 6.283185307179586f;

/// A reading of a pad that lies face up and has been turned: about the up axis, then tilted
MotionSample MakeTurned(const InputScript::Turn& rate, float yaw, float pitch) {
    const float y = yaw * kTau, p = pitch * kTau;
    const float cosY = std::cos(y), sinY = std::sin(y), cosP = std::cos(p), sinP = std::sin(p);
    MotionSample sample{};
    sample.state = {.accel = {0, 0, -1},
                    .gyro = {rate.pitch, 0, rate.yaw},
                    .rotation = {pitch, 0, yaw},
                    .direction = {cosY, -sinY * cosP, sinY * sinP, sinY, cosY * cosP, -cosY * sinP, 0, sinP, cosP}};
    return sample;
}

constinit PlayerInput s_Input;

}  // namespace

PlayerInput& GetPlayerInput() { return s_Input; }

void PlayerInput::StartScript() {
    if (m_IsScriptStarted) return;
    m_IsScriptStarted = true;
    const host::Settings& settings = host::GetSettings();
    // (the first read starts the gamepads' thread, so that they are open by the time the window comes to the front)
    uint64_t inputs = 0;
    host::media::StickState sticks{};
    host::media::GetGamepads().Read(&inputs, &sticks);
    m_pScript = new InputScript;
    m_ScriptStartNs = host::NowNs();
    std::string problem;
    const int count = m_pScript->Add(settings.Get(setting::INPUT_SCRIPT), 0, &problem);
    if (count < 0) host::Fatal("hid: input.script: %s", problem.c_str());
    if (count != 0) {
        host::Log("hid: input script of %d presses (last at %.0f s; the player's devices count too)", count, static_cast<double>(m_pScript->GetEndMs()) / 1000);
    }
}

int64_t PlayerInput::GetScriptMs(int64_t nowNs) const { return (nowNs - m_ScriptStartNs) / 1000000; }

/// True: the scenario alone drives the game now
bool PlayerInput::ReadScripted(int64_t nowNs, PadState* pState) {
    const host::Settings& settings = host::GetSettings();
    StartScript();
    const bool isScenario = GetScenario().Read(pState);
    const int64_t ms = GetScriptMs(nowNs);
    m_Live.Read(settings.Get(setting::INPUT_LIVE), nowNs, ms, m_pScript);
    m_pScript->Apply(ms, pState);
    return isScenario;
}

bool PlayerInput::IsInFront() {
    const bool isInFront = hos_window_focused() != 0;
    if (isInFront != m_WasInFront) host::Log("hid: game window %s", isInFront ? "in front" : "not in front");
    m_WasInFront = isInFront;
    return isInFront;
}

/// isStale: the last read was long ago, and what was only tapped since then is no input any more
void PlayerInput::ReadGamepads(int64_t nowNs, bool isStale, PadState* pState) {
    constexpr int64_t kEveryNs = 2000000;
    if (nowNs >= m_NextGamepadNs) {
        m_NextGamepadNs = nowNs + kEveryNs;
        uint64_t inputs = 0;
        host::media::StickState sticks{};
        const int count = host::media::GetGamepads().Read(&inputs, &sticks);
        if (const uint64_t presses = host::media::GetGamepads().TakePresses(); !isStale) inputs |= presses;
        if (count != m_GamepadCount) host::Log("hid: %d controller%s through SDL", count, count == 1 ? "" : "s");
        m_GamepadCount = count;
        // Back and Start together open the menu (for pads whose Home button the system keeps): they reach the game one at a time
        constexpr uint64_t kMenu = ToBit(host::media::PadInput::Back) | ToBit(host::media::PadInput::Start);
        if ((inputs & kMenu) == kMenu) inputs &= ~kMenu;
        m_Gamepads.buttons = GetControls().MapPad(inputs);
        std::copy_n(sticks.axes, 4, m_Gamepads.sticks);
    }
    pState->Merge(m_Gamepads);
}

void PlayerInput::ReadKeysAndMouse(int64_t nowNs, PadState* pState) {
    const host::Settings& settings = host::GetSettings();
    Controls& controls = GetControls();
    PadState keys;
    for (int i = 0; i < Controls::kButtonCount; ++i) {
        if (controls.IsDown(static_cast<Control>(i), false)) keys.buttons |= uint64_t{1} << i;
    }
    pState->Merge(keys);

    // - and =: the sensitivity, kept in the options file
    double sensitivity = settings.Get(setting::MOUSE_SENSITIVITY);
    const bool isReplay = *settings.Get(setting::INPUT_REPLAY) != 0;   // (its moves were made with the recording's)
    const bool isSlower = !isReplay && (controls.IsKeyDown(Key::Minus) || controls.IsKeyDown(Key::PadSubtract));
    const bool isFaster = !isReplay && (controls.IsKeyDown(Key::Plus) || controls.IsKeyDown(Key::PadAdd));
    if ((isSlower && !m_WasSlower) || (isFaster && !m_WasFaster)) {
        const host::SettingInfo& range = settings.GetInfo(SET_MOUSE_SENSITIVITY);
        sensitivity = std::clamp(sensitivity * (isSlower && !m_WasSlower ? 0.8 : 1.25), range.low, range.high);
        host::GetSettings().Write(SET_MOUSE_SENSITIVITY, sensitivity);
    }
    m_WasSlower = isSlower, m_WasFaster = isFaster;

    // The mouse's motion turns the game's camera itself (ounce::MouseCamera), or else is the right stick
    const bool isNative = settings.Get(setting::MOUSE_CAMERA) == static_cast<int>(MouseCameraSetting::Native);
    const MouseCamera::Owner owner = isNative ? GetMouseCamera().GetOwner() : MouseCamera::Owner::Stick;
    bool isCaptured = owner == MouseCamera::Owner::Camera;
    if (owner == MouseCamera::Owner::Stick) {
        if (m_Stick.IsDue(nowNs)) {
            MouseStick::Motion motion{};
            motion.isCaptured = hos_mouse_take(&motion.x, &motion.y) != 0;
            m_Stick.Move(motion, sensitivity, settings.Get(setting::MOUSE_INVERT_Y), (pState->buttons & ToBit(Button::L)) != 0, nowNs);
        }
        PadState mouse;
        isCaptured = m_Stick.Read(&mouse);
        pState->Merge(mouse);
    }

    // The mouse's buttons, once its capture is known, and the sticks' keys
    controls.ArmMouse(isCaptured);
    PadState bound;
    if (isCaptured) {
        for (int i = 0; i < Controls::kButtonCount; ++i) {
            if (controls.IsDown(static_cast<Control>(i), true)) bound.buttons |= uint64_t{1} << i;
        }
    }
    const auto getAxis = [&](Control most, Control least) { return (static_cast<int>(controls.IsDown(most, isCaptured)) - static_cast<int>(controls.IsDown(least, isCaptured))) * PadState::kMost; };
    bound.sticks[0] = getAxis(Control::MoveRight, Control::MoveLeft), bound.sticks[1] = getAxis(Control::MoveUp, Control::MoveDown);
    bound.sticks[2] = getAxis(Control::CameraRight, Control::CameraLeft), bound.sticks[3] = getAxis(Control::CameraUp, Control::CameraDown);
    pState->Merge(bound);
}

PadState PlayerInput::ReadPad() {
    const host::ScopedLock lock(m_Mutex);
    const host::Settings& settings = host::GetSettings();
    const int64_t nowNs = host::NowNs();
    // (a hitch is shorter; a load, a menu of the PC's over the game or the start is not)
    constexpr int64_t kStaleNs = 1000000000;
    const bool isStale = nowNs - m_LastReadNs.exchange(nowNs, std::memory_order_relaxed) > kStaleNs;
    PadState state;
    bool usesPads = false, usesKeys = false;
    if (!ReadScripted(nowNs, &state)) {
        // The player's devices count beside a script. Behind another window the keyboard and mouse do not, and the pads only
        // when the player asked for it (pads_in_background)
        const bool isInFront = IsInFront();
        usesKeys = isInFront, usesPads = isInFront || settings.Get(setting::PADS_IN_BACKGROUND);
    }
    if (usesPads) ReadGamepads(nowNs, isStale, &state);
    else host::media::GetGamepads().TakePresses();
    if (isStale) GetControls().TakePresses(false);
    GetControls().TakePresses(usesKeys);
    if (usesKeys) ReadKeysAndMouse(nowNs, &state);
    if (InputRecording::IsWanted()) GetInputRecording().PassPad(&state);
    return state;
}

int PlayerInput::ReadTurn(std::span<MotionSample> out) {
    constexpr int64_t kIntervalMs = 5, kLongestGapMs = 500;
    StartScript();
    const int64_t ms = GetScriptMs(host::NowNs());
    InputScript::Turn rate;
    if (!m_pScript->GetTurn(ms, &rate)) {
        m_Turn.ms = -1;
        return -1;
    }
    if (m_Turn.ms < 0 || ms - m_Turn.ms > kLongestGapMs) m_Turn.ms = ms - kIntervalMs;
    for (; m_Turn.ms + kIntervalMs <= ms; m_Turn.ms += kIntervalMs) {
        m_Turn.yaw += rate.yaw * kIntervalMs / 1000, m_Turn.pitch += rate.pitch * kIntervalMs / 1000;
        MotionSample sample = MakeTurned(rate, m_Turn.yaw, m_Turn.pitch);
        sample.number = ++m_Turn.number, sample.intervalNs = kIntervalMs * 1000000;
        m_Turn.head = (m_Turn.head + 1) % host::media::kMotionHistory;
        m_Turn.samples[m_Turn.head] = sample;
        m_Turn.count = std::min(m_Turn.count + 1, host::media::kMotionHistory);
    }
    const int count = std::min(m_Turn.count, static_cast<int>(out.size()));
    for (int i = 0; i < count; ++i) out[static_cast<size_t>(i)] = m_Turn.samples[(m_Turn.head - i + host::media::kMotionHistory) % host::media::kMotionHistory];
    return count;
}

int PlayerInput::ReadMotion(std::span<MotionSample> out) {
    const host::ScopedLock lock(m_Mutex);
    int count = ReadTurn(out);
    if (count < 0) count = host::media::GetGamepads().ReadMotion(out);
    return InputRecording::IsWanted() ? GetInputRecording().PassMotion(out, count) : count;
}

CameraMotion TakeCameraMotion() {
    const auto take = [](int32_t* pX, int32_t* pY) { return hos_mouse_take(pX, pY) != 0; };
    CameraMotion motion;
    motion.sensitivity = host::GetSettings().Get(setting::MOUSE_SENSITIVITY);
    motion.isCaptured = InputRecording::IsWanted() ? GetInputRecording().PassMouse(&motion.x, &motion.y, &motion.sensitivity, take) : take(&motion.x, &motion.y);
    return motion;
}

}  // namespace ounce

extern "C" {

/// (ounce_FrameTime.h) The frames a second of game time that a frame takes; 0: the clock's step. input.fixed_step,
/// or while recording the frame rate cap
int hos_input_fixed_step(void) {
    int hos_fps_max(void);   // (ounce_Presents.cpp)
    static const int s_Rate = [] {
        const host::Settings& settings = host::GetSettings();
        int rate = static_cast<int>(settings.Get(ounce::setting::INPUT_FIXED_STEP));
        if (rate == 0 && *settings.Get(ounce::setting::INPUT_RECORD) != 0) rate = hos_fps_max();
        if (rate != 0) host::Log("hid: game time steps 1/%d s a frame (input.fixed_step: an input recording or its replay)", rate);
        return rate;
    }();
    return s_Rate;
}


}
