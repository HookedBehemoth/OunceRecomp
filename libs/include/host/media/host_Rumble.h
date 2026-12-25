#pragma once

#include <cstdint>

/// Rumble on the PC's controllers: two motors, or HD rumble on Nintendo's Switch Pro Controllers and Joy-Cons.
///
/// The game's vibration values are what the Switch sends its controllers, so a Switch controller can play them, both bands
/// at their own frequency and on their own side. SDL's Switch driver (SDL_hidapi_switch.c, HIDAPI_DriverSwitch_
/// SendJoystickEffect) takes a whole rumble output report, 0x10, packet number, then 4 bytes a side, and writes it in place of
/// its own rumble. SDL's other drivers (Switch 2 controllers, the kernel's hid-nintendo, a Joy-Con pair SDL combined) refuse
/// it: those pads keep the motors.
///
/// The encoding is the one the community's reverse engineering documents (Switchbrew's HID "Rumble data" page; dekuNukem's
/// Nintendo_Switch_Reverse_Engineering rumble_data_table.md, written from its formulas and tables):
/// - a frequency's code is round(log2(Hz / 10) * 32); the high band takes code - 0x60 times 4 (0x004 to 0x1FC, 9 bits: 81.75
///   to 1252.57 Hz), the low band code - 0x40 (0x01 to 0x7F: 40.88 to 626.29 Hz);
/// - an amplitude's code, 0 to 100 (0 to 1.003), is round(log2(8.7 a) * 32) from 32 up, round(log2(17 a) * 16) from 16 to 31,
///   and below that the table's 2^(1/4) steps (a = 2^(code / 4) / 119.6, code 1 = 0.0078); the high band takes code * 2, the
///   low band code / 2 + 0x40 with the code's odd bit as its 9th bit (0x8000). Codes over 100 are past what the table calls
///   safe for the actuators, and SDL's own table stops there too;
/// - the 4 bytes of a side: the high frequency's low 8 bits; the high amplitude | the high frequency's 9th bit; the low
///   frequency | the low amplitude's 9th bit (0x80); the low amplitude's low 8 bits. Silence is 00 01 40 40, as SDL sends it.
namespace host::media {

/// A side's vibration: nn::hid::VibrationValue. Amplitudes 0 to 1, frequencies in Hz
struct Vibration {
    float lowAmplitude, lowFrequency;
    float highAmplitude, highFrequency;
};
inline constexpr Vibration kNoVibration{0.0f, 160.0f, 0.0f, 320.0f};

/// What kind of Switch controller a pad is
enum class SwitchPad : uint8_t { None, Pro, JoyConLeft, JoyConRight, JoyConPair };
/// By SDL_GetGamepadType's number
SwitchPad ToSwitchPad(int sdlType);

/// The game's amplitudes as a Switch controller is to play them. OoT scales its rumble files by small gains (romfs
/// RSDB/RumbleCall: 0.015 to 0.5), so what it asks for is mostly 0.02 to 0.1, which hardly moves a Pro Controller's actuators.
/// Each band goes through the motors' curve (hid_VibrationMotors.h's GetMotorStrength, from Eden's SDL driver): (a + a^0.35) / 2, which keeps
/// 0, 1 and the order of the strengths. What is below the encoding's smallest step stays silent; frequencies are kept
Vibration ToFelt(const Vibration& vibration);
/// Both sides as one, for a single Joy-Con: each band at the stronger side's amplitude and frequency. The game always sees a
/// whole Pro Controller and may send an effect to one side only
Vibration Merge(const Vibration& left, const Vibration& right);

/// A side's bytes in the report
struct RumbleBytes {
    uint8_t bytes[4] = {0x00, 0x01, 0x40, 0x40};   ///< (silence)

    bool operator==(const RumbleBytes&) const = default;
};
/// The amplitudes scaled by `percent`. Over 100 both bands get the same factor and the stronger stops at 1
RumbleBytes Encode(const Vibration& vibration, int percent);

/// The report SDL's effect call takes
struct RumbleReport {
    uint8_t id = 0x10;
    uint8_t number = 0;   ///< (SDL numbers them itself)
    RumbleBytes left, right;

    /// A Pro Controller and a pair play each side on its own; a single Joy-Con's own side is in both places
    static RumbleReport Make(SwitchPad pad, const RumbleBytes& left, const RumbleBytes& right);
    bool IsSilent() const { return left == RumbleBytes{} && right == RumbleBytes{}; }
    bool operator==(const RumbleReport&) const = default;
};
static_assert(sizeof(RumbleReport) == 10);

/// What the game asks for at a moment, as the pads take it
struct RumbleRequest {
    uint16_t heavy, light;                ///< the motors', scaled by the setting
    RumbleBytes left, right, merged;      ///< HD rumble's
};

/// The motors' strength at `percent`: up to 100 each on its own; above it, when the stronger would pass the top, both by the
/// factor that takes it there, so that their balance stays
struct MotorStrength {
    uint16_t heavy, light;
};
MotorStrength ScaleMotors(unsigned heavy, unsigned light, int percent);

/// The motors of one pad. SDL plays a rumble for the time it is given (1 s) and then stops: one that goes on is sent again
class MotorRumble {
public:
    /// Whether the strength is to be sent now
    bool IsDue(const MotorStrength& strength, int64_t nowNs) const;
    void NoteSent(const MotorStrength& strength, int64_t nowNs);
    void Forget() { *this = {}; }

private:
    MotorStrength m_Sent{};
    int64_t m_SentNs = 0;
};

/// HD rumble of one pad: whether SDL's driver takes it shows with the first report, and one that refuses it once has motors
/// for as long as it is open (SDL queues the write, so a refusal means the driver, not a write that failed)
class HdRumble {
public:
    enum class State : uint8_t { Off, Unknown, On };

    HdRumble() = default;
    HdRumble(SwitchPad pad, bool isWanted) : m_Pad(pad), m_State(pad != SwitchPad::None && isWanted ? State::Unknown : State::Off) {}

    State GetState() const { return m_State; }
    RumbleReport MakeReport(const RumbleRequest& request) const;
    /// Never sooner than 32 ms after the last (SDL: 30 ms; faster can turn a Bluetooth controller off). A change goes at once,
    /// then the latest when the gap is over; a rumble that goes on again every 40 ms, or the controller stops it; silence once
    bool IsDue(const RumbleReport& report, int64_t nowNs) const;
    void NoteSent(const RumbleReport& report, bool isTaken, int64_t nowNs);

private:
    SwitchPad m_Pad = SwitchPad::None;
    State m_State = State::Off;
    bool m_HasSent = false;
    RumbleReport m_Sent{};
    int64_t m_SentNs = 0;
};

}  // namespace host::media
