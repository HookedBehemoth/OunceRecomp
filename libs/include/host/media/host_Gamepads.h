#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <span>

#include "host/host_Mutex.h"
#include "host/media/host_Motion.h"
#include "host/media/host_Rumble.h"

struct SDL_Gamepad;

namespace host::media {

/// A pad's inputs by position, SDL's order: the bottom face button first (A on an Xbox pad, cross on a DualSense)
enum class PadInput : uint8_t {
    South, East, West, North, Back, Guide, Start, LeftStick, RightStick, LeftShoulder, RightShoulder,
    Up, Down, Left, Right,
    LeftTrigger, RightTrigger,
};
constexpr uint64_t ToBit(PadInput input) { return uint64_t{1} << static_cast<int>(input); }

/// Left x, left y, right x, right y; up and right positive, 32767 the most
struct StickState {
    int32_t axes[4];
};

/// An axis cut at the dead zone: zone 0 is 7849 (about 24%, XInput's own), 1 to 5 are 5, 10, 15, 20 and 30%
int32_t CutStickAxis(int16_t value, int zone);

/// Whether an axis steers: only once it was seen at rest since its pad was opened. The sticks are the strongest of all the
/// pads', so a device whose axis reads held for good (a mapping that puts a trigger on a stick, a second virtual pad) would
/// turn the camera on its own. A real stick rests at the start; a worn one that rests just past a small dead zone counts once
/// it is pushed the other way, as it went past its rest
class RestGate {
public:
    /// The axes that do not steer yet at 0
    void Filter(StickState& sticks);

private:
    uint8_t m_Rested = 0;       ///< a bit an axis
    int8_t m_Held[4] = {};   ///< the way each was last held: -1, 0 or 1
};

/// Every controller SDL knows (DualSense, DualShock 4, Switch Pro, Xbox and most others, over USB or Bluetooth), opened as it
/// is plugged in and polled every 4 ms: their inputs merged, the game's rumble to each, the motion of the one used last.
///
/// The thread that polls is the window's, as SDL's event queue is not for two threads (two that pumped it corrupted the heap
/// once a controller was attached); without a window, one of their own.
class Gamepads {
public:
    constexpr Gamepads() = default;
    Gamepads(const Gamepads&) = delete;
    Gamepads& operator=(const Gamepads&) = delete;

    /// The pads' inputs ORed into *pButtons (ToBit), the larger stick deflections kept: how many pads are open. The first call
    /// starts them
    int Read(uint64_t* pButtons, StickState* pSticks);
    /// The inputs that were pressed since the last call, also those let go again: a tap between two reads of the game
    uint64_t TakePresses() { return m_Presses.exchange(0, std::memory_order_relaxed); }
    /// The motion's last readings, newest first: how many; 0 without motion
    int ReadMotion(std::span<MotionSample> out) const;
    /// The first open pad's, "" with none
    void CopyFirstName(char* pOut, size_t capacity) const;

    /// The game's vibration as two motors, 0 to 1. It plays while the game goes on sending (it does so all the time, silence too:
    /// about 200 a second) and its window is in front
    void SetMotors(float heavy, float light);
    /// The same as it is, a side
    enum class Side { Left, Right };
    void SetVibration(Side side, const Vibration& vibration);

    /// The process ends: every pad's motors stopped and the pads closed, by the thread that polls them; waits for it a short time
    void Stop();

    /// The window's thread, between its events
    void Pump();
    /// One poll at that time: the pads plugged in or gone (each second), then every open one
    void Poll(int64_t nowNs);

private:
    static constexpr int kMostPads = 8;

    struct Pad {
        SDL_Gamepad* pGamepad;
        uint32_t id;
        uint32_t serial;   ///< which opening it is: a pad that reconnects into the slot is a new one
        MotorRumble motors;
        HdRumble hdRumble;
        RestGate rest;
        uint64_t inputs;   ///< the buttons and which way each stick is pushed
        int64_t usedNs;    ///< when that last changed
        bool hasMotion;
        bool isMotionOn;
        int64_t motionRetryNs;
        MotionFilter::Bias bias;
    };

    static bool StartSdlPads();
    void ThreadMain();

    void Scan(int64_t nowNs);
    void OpenPad(Pad& pad, uint32_t id, int64_t nowNs);
    bool MayRumble(int64_t nowNs);
    RumbleRequest GetRumbleRequest() const;
    void ClosePads();
    void PollRumble(Pad& pad, const RumbleRequest& request, int64_t nowNs);
    bool PollHdRumble(Pad& pad, const RumbleRequest& request, int64_t nowNs);
    void PollMotion(int64_t nowNs);
    void SwitchMotion(Pad& pad, bool isWanted, int64_t nowNs);
    void KeepBias(const Pad* pNext);
    void LogMotion(int64_t nowNs);

    // The polling thread's
    Pad m_Pads[kMostPads]{};
    uint32_t m_Opened = 0;
    int64_t m_NextScanNs = 0;
    MotionFilter m_Filter;
    Pad* m_pMotionPad = nullptr;
    uint32_t m_MotionSerial = 0;
    int64_t m_MotionNs = 0, m_ReadingNs = 0, m_MotionLogNs = 0, m_MotionStartNs = 0, m_Readings = 0;
    bool m_IsDriftReported = false;
    uint32_t m_HeardVibrations = 0;   ///< m_Vibrations when it was last another
    int64_t m_HeardNs = 0;
    enum class PumpState { NotStarted, Polling, Unavailable };
    PumpState m_Pump = PumpState::NotStarted;

    std::atomic<uint64_t> m_Presses{0};
    std::atomic<bool> m_IsStarted{false};
    std::atomic<bool> m_IsPumpAsked{false};
    std::atomic<int32_t> m_Heavy{0}, m_Light{0};   ///< 0 to 65535
    std::atomic<uint32_t> m_Vibrations{0};         ///< how many the game has sent

    std::atomic<uint32_t> m_PollThread{0};   ///< 0: no pads
    std::atomic<bool> m_IsStopping{false};
    Event m_HasStopped{EventReset::Manual};

    mutable ReaderWriterLock m_VibrationLock;
    Vibration m_Vibration[2] = {kNoVibration, kNoVibration};

    /// What the game reads
    mutable ReaderWriterLock m_StateLock;
    uint64_t m_Buttons = 0;
    StickState m_Sticks{};
    int m_Count = 0;
    char m_FirstName[128] = {};
    MotionSample m_Motion[kMotionHistory]{};   ///< (the newest at m_MotionHead)
    int m_MotionHead = 0, m_MotionCount = 0;
};

/// The process's
Gamepads& GetGamepads();

}  // namespace host::media
