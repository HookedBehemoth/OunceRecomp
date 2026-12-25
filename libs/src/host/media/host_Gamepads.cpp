#include "host/media/host_Gamepads.h"

#include <SDL3/SDL.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "host/host_Log.h"
#include "host/host_Process.h"
#include "host/host_Thread.h"
#include "host/media/host_Sdl.h"
#include "host/media/host_Window.h"

namespace host::media {

namespace {

constinit Gamepads s_Gamepads;

constexpr int64_t kPollNs = 4000000;
constexpr int64_t kScanNs = 1000000000;
constexpr int64_t kMotionRetryNs = 2000000000;
constexpr int64_t kDriftReportNs = 30000000000;
constexpr int64_t kMotionLogNs = 500000000;
constexpr int kTriggerPressed = 8000;
constexpr uint32_t kRumbleMs = 1000;
constexpr int kButtons = static_cast<int>(PadInput::Right) + 1;   // (SDL_GamepadButton's order)

const char* GetName(SDL_Gamepad* pGamepad) {
    const char* pName = SDL_GetGamepadName(pGamepad);
    return pName ? pName : "?";
}

/// The larger deflection of each axis
void KeepLarger(StickState& sticks, const StickState& other) {
    for (int i = 0; i < 4; ++i) {
        if (std::abs(other.axes[i]) > std::abs(sticks.axes[i])) sticks.axes[i] = other.axes[i];
    }
}

StickState ReadSticks(SDL_Gamepad* pGamepad) {
    const Settings& store = GetSettings();
    const MediaSettings& keys = GetMediaSettings();
    const int zone = static_cast<int>(store.Get(keys.stickDeadZone));
    const auto read = [&](SDL_GamepadAxis axis, bool isFlipped) {
        const int32_t value = CutStickAxis(SDL_GetGamepadAxis(pGamepad, axis), zone);
        return isFlipped ? -value : value;
    };
    // (SDL's y points down)
    return {{read(SDL_GAMEPAD_AXIS_LEFTX, false), read(SDL_GAMEPAD_AXIS_LEFTY, true),
             read(SDL_GAMEPAD_AXIS_RIGHTX, store.Get(keys.stickInvertX)), read(SDL_GAMEPAD_AXIS_RIGHTY, !store.Get(keys.stickInvertY))}};
}

bool SetSensors(SDL_Gamepad* pGamepad, bool isOn) {
    const bool accel = SDL_SetGamepadSensorEnabled(pGamepad, SDL_SENSOR_ACCEL, isOn);
    const bool gyro = SDL_SetGamepadSensorEnabled(pGamepad, SDL_SENSOR_GYRO, isOn);
    return accel && gyro;
}

float ToFactor(int64_t percent, bool isInverted) { return static_cast<float>(percent) / 100.0f * (isInverted ? -1.0f : 1.0f); }

}  // namespace

Gamepads& GetGamepads() { return s_Gamepads; }

int32_t CutStickAxis(int16_t value, int zone) {
    constexpr int32_t kCuts[] = {7849, 1638, 3277, 4915, 6553, 9830};
    const int32_t axis = value < -32767 ? -32767 : value;
    const int32_t cut = kCuts[zone >= 0 && zone < 6 ? zone : 0];
    return axis > cut || axis < -cut ? axis : 0;
}

void RestGate::Filter(StickState& sticks) {
    for (int i = 0; i < 4; ++i) {
        const int8_t way = static_cast<int8_t>(sticks.axes[i] > 0 ? 1 : sticks.axes[i] < 0 ? -1 : 0);
        if (way == 0 || (m_Held[i] != 0 && way != m_Held[i])) m_Rested = static_cast<uint8_t>(m_Rested | 1u << i);
        m_Held[i] = way;
        if ((m_Rested >> i & 1) == 0) sticks.axes[i] = 0;
    }
}

bool Gamepads::StartSdlPads() {
    SetBeforeExit(ExitStep::Devices, [] { GetGamepads().Stop(); });
    // (polled whatever window is in front: the input decides when it counts)
    SetSdlHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    if (!StartSdl(SDL_INIT_GAMEPAD)) {
        Log("hid: SDL could not start its controller support: %s", GetSdlError());
        return false;
    }
    Log("hid: SDL controller support ready (DualSense, DualShock 4, Switch Pro, Xbox and others)");
    return true;
}

void Gamepads::ThreadMain() {
    if (!StartSdlPads()) return;
    for (;;) {
        Poll(NowNs());
        SleepNs(kPollNs);
    }
}

void Gamepads::ClosePads() {
    for (Pad& pad : m_Pads) {
        if (!pad.pGamepad) continue;
        const RumbleReport silence;
        if (pad.hdRumble.GetState() == HdRumble::State::On) SDL_SendGamepadEffect(pad.pGamepad, &silence, sizeof(silence));
        else SDL_RumbleGamepad(pad.pGamepad, 0, 0, 0);
        SDL_CloseGamepad(pad.pGamepad);   // (it waits for what is on its way to the pad)
        pad.pGamepad = nullptr;
    }
}

void Gamepads::Stop() {
    constexpr int64_t kMostNs = 200000000;
    const uint32_t thread = m_PollThread.load(std::memory_order_seq_cst);
    m_IsStopping.store(true, std::memory_order_seq_cst);
    if (thread == 0) return;
    if (thread == CurrentThreadId()) ClosePads();
    else m_HasStopped.Wait(kMostNs);
}

void Gamepads::Pump() {
    if (m_Pump == PumpState::NotStarted && m_IsPumpAsked.load(std::memory_order_seq_cst)) {
        m_Pump = StartSdlPads() ? PumpState::Polling : PumpState::Unavailable;
    }
    if (m_Pump == PumpState::Polling) Poll(NowNs());
}

int Gamepads::Read(uint64_t* pButtons, StickState* pSticks) {
    if (!m_IsStarted.load(std::memory_order_relaxed) && !m_IsStarted.exchange(true, std::memory_order_seq_cst)) {
        // (a headless run never opens the PC's pads: no rumble, and no stray input from one in someone's hand)
        const MediaSettings& keys = GetMediaSettings();
        if (GetSettings().Get(keys.noPads) || GetSettings().Get(keys.headless)) return 0;
        if (GetWindow().OwnsSdl()) {
            m_IsPumpAsked.store(true, std::memory_order_seq_cst);
        } else {
            ThreadRef::StartMethod<&Gamepads::ThreadMain>(this, 0, "gamepads (SDL)");
        }
    }
    const ScopedReadLock lock(m_StateLock);
    *pButtons |= m_Buttons;
    KeepLarger(*pSticks, m_Sticks);
    return m_Count;
}

int Gamepads::ReadMotion(std::span<MotionSample> out) const {
    const ScopedReadLock lock(m_StateLock);
    const int count = m_MotionCount < static_cast<int>(out.size()) ? m_MotionCount : static_cast<int>(out.size());
    for (int i = 0; i < count; ++i) {
        out[static_cast<size_t>(i)] = m_Motion[(m_MotionHead - i + kMotionHistory) % kMotionHistory];
    }
    return count;
}

void Gamepads::CopyFirstName(char* pOut, size_t capacity) const {
    const ScopedReadLock lock(m_StateLock);
    std::snprintf(pOut, capacity, "%s", m_FirstName);
}

void Gamepads::SetMotors(float heavy, float light) {
    const auto toStrength = [](float value) { return static_cast<int32_t>((value < 0 ? 0 : value > 1 ? 1 : value) * 65535); };
    m_Vibrations.fetch_add(1, std::memory_order_relaxed);
    m_Heavy.store(toStrength(heavy), std::memory_order_seq_cst);
    m_Light.store(toStrength(light), std::memory_order_seq_cst);
}

void Gamepads::SetVibration(Side side, const Vibration& vibration) {
    m_Vibrations.fetch_add(1, std::memory_order_relaxed);
    const ScopedWriteLock lock(m_VibrationLock);
    m_Vibration[static_cast<int>(side)] = vibration;
}

void Gamepads::OpenPad(Pad& pad, uint32_t id, int64_t nowNs) {
    SDL_Gamepad* pGamepad = SDL_OpenGamepad(id);
    if (!pGamepad) return;
    pad = {};
    pad.pGamepad = pGamepad;
    pad.id = SDL_GetGamepadID(pGamepad);
    pad.serial = ++m_Opened;
    pad.hdRumble = HdRumble(ToSwitchPad(SDL_GetGamepadType(pGamepad)), GetSettings().Get(GetMediaSettings().hdRumble));
    pad.hasMotion = SDL_GamepadHasSensor(pGamepad, SDL_SENSOR_GYRO) && SDL_GamepadHasSensor(pGamepad, SDL_SENSOR_ACCEL);
    pad.usedNs = nowNs;   // (just connected: the one about to be used)
    Log("hid: controller \"%s\" connected (SDL)%s", GetName(pGamepad), pad.hasMotion ? ", with a gyroscope" : "");
}

void Gamepads::Scan(int64_t nowNs) {
    for (Pad& pad : m_Pads) {
        if (!pad.pGamepad || SDL_GamepadConnected(pad.pGamepad)) continue;
        Log("hid: controller \"%s\" disconnected (SDL)", GetName(pad.pGamepad));
        SDL_CloseGamepad(pad.pGamepad);
        pad.pGamepad = nullptr;
    }
    int count = 0;
    SDL_JoystickID* pIds = SDL_GetGamepads(&count);
    for (int i = 0; pIds && i < count; ++i) {
        bool isOpen = false;
        Pad* pFree = nullptr;
        for (Pad& pad : m_Pads) {
            if (pad.pGamepad && pad.id == pIds[i]) isOpen = true;
            if (!pad.pGamepad && !pFree) pFree = &pad;
        }
        if (!isOpen && pFree) OpenPad(*pFree, pIds[i], nowNs);
    }
    SDL_free(pIds);
}

/// Not behind another window, under the panel, or once the game has stopped: its last strength would go on for good
bool Gamepads::MayRumble(int64_t nowNs) {
    constexpr int64_t kSilentNs = 300000000;
    const uint32_t vibrations = m_Vibrations.load(std::memory_order_relaxed);
    if (vibrations != m_HeardVibrations) m_HeardVibrations = vibrations, m_HeardNs = nowNs;
    const Window& window = GetWindow();
    return nowNs - m_HeardNs < kSilentNs && !window.IsPanelOpen() && (window.IsFocused() || GetSettings().Get(GetMediaSettings().padsInBackground));
}

RumbleRequest Gamepads::GetRumbleRequest() const {
    const int percent = static_cast<int>(GetSettings().Get(GetMediaSettings().rumblePercent));
    const MotorStrength motors = ScaleMotors(static_cast<uint16_t>(m_Heavy.load(std::memory_order_relaxed)),
                                             static_cast<uint16_t>(m_Light.load(std::memory_order_relaxed)), percent);
    Vibration left, right;
    {
        const ScopedReadLock lock(m_VibrationLock);
        left = m_Vibration[static_cast<int>(Side::Left)];
        right = m_Vibration[static_cast<int>(Side::Right)];
    }
    left = ToFelt(left);
    right = ToFelt(right);
    return {motors.heavy, motors.light, Encode(left, percent), Encode(right, percent), Encode(Merge(left, right), percent)};
}

/// True: the pad plays HD rumble, and its motors are left alone
bool Gamepads::PollHdRumble(Pad& pad, const RumbleRequest& request, int64_t nowNs) {
    const HdRumble::State before = pad.hdRumble.GetState();
    if (before == HdRumble::State::Off) return false;
    const RumbleReport report = pad.hdRumble.MakeReport(request);
    if (!pad.hdRumble.IsDue(report, nowNs)) return true;
    const bool isTaken = SDL_SendGamepadEffect(pad.pGamepad, &report, sizeof(report));
    pad.hdRumble.NoteSent(report, isTaken, nowNs);
    if (!isTaken) {
        Log("hid: \"%s\" did not take HD rumble (%s): its rumble goes to its motors", GetName(pad.pGamepad), GetSdlError());
        pad.motors.Forget();   // (what is playing is sent to them at once)
        return false;
    }
    if (before == HdRumble::State::Unknown) Log("hid: HD rumble on \"%s\"", GetName(pad.pGamepad));
    return true;
}

void Gamepads::PollRumble(Pad& pad, const RumbleRequest& request, int64_t nowNs) {
    if (PollHdRumble(pad, request, nowNs)) return;
    const MotorStrength strength{request.heavy, request.light};
    if (!pad.motors.IsDue(strength, nowNs)) return;
    SDL_RumbleGamepad(pad.pGamepad, strength.heavy, strength.light, strength.heavy != 0 || strength.light != 0 ? kRumbleMs : 0);
    pad.motors.NoteSent(strength, nowNs);
}

void Gamepads::Poll(int64_t nowNs) {
    if (m_PollThread.load(std::memory_order_relaxed) == 0) m_PollThread.store(CurrentThreadId(), std::memory_order_seq_cst);
    if (m_IsStopping.load(std::memory_order_seq_cst)) {
        ClosePads();
        m_HasStopped.Set();
        return;
    }
    SDL_UpdateGamepads();
    if (nowNs >= m_NextScanNs) {
        m_NextScanNs = nowNs + kScanNs;
        Scan(nowNs);
    }
    const RumbleRequest rumble = MayRumble(nowNs) ? GetRumbleRequest() : RumbleRequest{};
    uint64_t buttons = 0;
    StickState sticks{};
    int count = 0;
    const char* pFirstName = "";
    for (Pad& pad : m_Pads) {
        if (!pad.pGamepad) continue;
        if (count++ == 0) pFirstName = GetName(pad.pGamepad);
        uint64_t held = 0;
        for (int i = 0; i < kButtons; ++i) {
            if (SDL_GetGamepadButton(pad.pGamepad, static_cast<SDL_GamepadButton>(i))) held |= uint64_t{1} << i;
        }
        buttons |= held;
        if (SDL_GetGamepadAxis(pad.pGamepad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > kTriggerPressed) buttons |= ToBit(PadInput::LeftTrigger);
        if (SDL_GetGamepadAxis(pad.pGamepad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > kTriggerPressed) buttons |= ToBit(PadInput::RightTrigger);
        StickState own = ReadSticks(pad.pGamepad);
        pad.rest.Filter(own);
        KeepLarger(sticks, own);
        // (which pad was used last: a stick counts by which way it is pushed, not by how far)
        for (int i = 0; i < 4; ++i) held |= static_cast<uint64_t>(own.axes[i] > 0 ? 1 : own.axes[i] < 0 ? 2 : 0) << (32 + 2 * i);
        if (held != pad.inputs) {
            pad.inputs = held;
            pad.usedNs = nowNs;
        }
        PollRumble(pad, rumble, nowNs);
    }
    PollMotion(nowNs);
    if (!GetWindow().IsPanelOpen()) m_Presses.fetch_or(buttons & ~m_Buttons, std::memory_order_relaxed);   // (the panel's are not the game's)
    const ScopedWriteLock lock(m_StateLock);
    m_Buttons = buttons;
    m_Sticks = sticks;
    m_Count = count;
    std::snprintf(m_FirstName, sizeof(m_FirstName), "%s", pFirstName);
}

/// The pad's sensors on or off
void Gamepads::SwitchMotion(Pad& pad, bool isWanted, int64_t nowNs) {
    if (pad.isMotionOn == isWanted || nowNs < pad.motionRetryNs) return;
    if (SetSensors(pad.pGamepad, isWanted) || !isWanted) {
        pad.isMotionOn = isWanted;
        pad.motionRetryNs = 0;
        return;
    }
    // (both off again, and another try in two seconds: a pad over Bluetooth may still be starting)
    SetSensors(pad.pGamepad, false);
    pad.isMotionOn = false;
    if (pad.motionRetryNs == 0) Log("hid: \"%s\": its motion sensors could not be turned on yet, trying again", GetName(pad.pGamepad));
    pad.motionRetryNs = nowNs + kMotionRetryNs;
}

/// The pad that had motion keeps what the filter learned of its gyroscope, for when it has motion again
void Gamepads::KeepBias(const Pad* pNext) {
    if (!m_pMotionPad || pNext == m_pMotionPad || !m_pMotionPad->pGamepad || m_pMotionPad->serial != m_MotionSerial) return;
    if (m_Filter.GetBias().seconds > 0) m_pMotionPad->bias = m_Filter.GetBias();
}

void Gamepads::LogMotion(int64_t nowNs) {
    if (nowNs < m_MotionLogNs) return;
    m_MotionLogNs = nowNs + kMotionLogNs;
    const MotionState& state = m_Filter.GetState();
    const float(&d)[9] = state.direction;
    const float(&bias)[3] = m_Filter.GetBias().rate;
    Log("hid: motion: accel (%+.2f, %+.2f, %+.2f) G, gyro (%+.3f, %+.3f, %+.3f) turns/s, direction rows "
        "(%+.2f %+.2f %+.2f / %+.2f %+.2f %+.2f / %+.2f %+.2f %+.2f), bias (%+.4f, %+.4f, %+.4f)",
        state.accel[0], state.accel[1], state.accel[2], state.gyro[0], state.gyro[1], state.gyro[2], d[0], d[1], d[2], d[3], d[4], d[5],
        d[6], d[7], d[8], bias[0], bias[1], bias[2]);
}

/// The sensors on while motion is wanted, and the pad with them that was used last read into the filter
void Gamepads::PollMotion(int64_t nowNs) {
    const Settings& store = GetSettings();
    const MediaSettings& keys = GetMediaSettings();
    const bool isWanted = store.Get(keys.motion);
    Pad* pPad = nullptr;
    for (Pad& pad : m_Pads) {
        if (!pad.pGamepad || !pad.hasMotion) continue;
        SwitchMotion(pad, isWanted, nowNs);
        if (isWanted && pad.isMotionOn && (!pPad || pad.usedNs > pPad->usedNs)) pPad = &pad;
    }
    float accel[3], gyro[3];
    if (pPad && !(SDL_GetGamepadSensorData(pPad->pGamepad, SDL_SENSOR_ACCEL, accel, 3) &&
                  SDL_GetGamepadSensorData(pPad->pGamepad, SDL_SENSOR_GYRO, gyro, 3))) {
        pPad = nullptr;
    }
    KeepBias(pPad);
    if (!pPad) {
        m_pMotionPad = nullptr;
        const ScopedWriteLock lock(m_StateLock);
        m_MotionCount = 0;
        return;
    }
    const bool isNew = pPad != m_pMotionPad || pPad->serial != m_MotionSerial;   // (another pad, or one that reconnected)
    if (isNew) {
        m_Filter.Reset();
        m_Filter.SetBias(pPad->bias);
        m_pMotionPad = pPad;
        m_MotionSerial = pPad->serial;
        m_MotionNs = m_MotionStartNs = nowNs;
        m_IsDriftReported = false;
        Log("hid: motion controls from \"%s\"", GetName(pPad->pGamepad));
    }
    // The filter runs outside the lock, which the game's input calls take
    const float interval = static_cast<float>(static_cast<double>(nowNs - m_MotionNs) / 1e9);
    m_MotionNs = nowNs;
    constexpr float kThresholds[] = {MotionFilter::kThresholdTight, MotionFilter::kThresholdStandard, MotionFilter::kThresholdLoose};
    m_Filter.SetThreshold(kThresholds[store.Get(keys.motionDeadZone)]);
    const MotionTuning tuning{ToFactor(store.Get(keys.motionPercentX), store.Get(keys.motionInvertX)),
                              ToFactor(store.Get(keys.motionPercentY), store.Get(keys.motionInvertY))};
    if (!m_Filter.Update(accel, gyro, interval, tuning) && !isNew) return;   // (a repeat of the last reading is none)
    if (!m_IsDriftReported && m_Filter.GetBias().seconds <= 0 && nowNs - m_MotionStartNs > kDriftReportNs) {
        m_IsDriftReported = true;   // (a pad noisier than the stillness test allows: its drift is never taken off)
        Log("hid: motion: \"%s\" has not been set down yet, so its gyroscope's drift is not learned: set it on a "
            "table for a second (if it is on a table and this stays, its sensor may be noisier than the stillness "
            "test allows)", GetName(pPad->pGamepad));
    }
    static const bool s_Logs = store.Get(keys.logMotion);
    if (s_Logs) LogMotion(nowNs);

    // (the time since the reading before, capped as the filter caps it: a stalled pad's next reading is no jump)
    constexpr int64_t kLongestNs = static_cast<int64_t>(MotionFilter::kLongestInterval * 1e9);
    const int64_t sinceNs = isNew ? 5000000 : nowNs - m_ReadingNs;
    m_ReadingNs = nowNs;
    const MotionSample sample{m_Filter.GetState(), ++m_Readings, sinceNs > kLongestNs ? kLongestNs : sinceNs};
    const ScopedWriteLock lock(m_StateLock);
    m_MotionHead = (m_MotionHead + 1) % kMotionHistory;
    m_Motion[m_MotionHead] = sample;
    if (isNew) m_MotionCount = 0;
    if (m_MotionCount < kMotionHistory) ++m_MotionCount;
}

}  // namespace host::media
