#include "host/media/host_Rumble.h"

#include <cmath>

namespace host::media {

namespace {

constexpr int kTopAmplitudeCode = 100;       ///< 1.003: the top the table calls safe
constexpr float kLeastAmplitude = 0.0039f;   ///< half of code 1's: less is silence

constexpr int64_t kLeastGapNs = 32000000;
constexpr int64_t kRefreshNs = 40000000;
constexpr int64_t kMotorRefreshNs = 500000000;   ///< half of the 1 s effect, so that it does not lapse

double Round(double value) { return std::floor(value + 0.5); }

/// A frequency's code, kept to [low, high]; `otherwise` for one that is none (0, NaN)
int ToFrequencyCode(float hz, int low, int high, int otherwise) {
    if (!(hz > 0.0f)) return otherwise;
    const double code = Round(std::log2(static_cast<double>(hz) / 10.0) * 32.0);
    return code < low ? low : code > high ? high : static_cast<int>(code);
}

int ToAmplitudeCode(float amplitude) {
    double code;
    if (amplitude > 0.2275f) {   // (between codes 31 and 32: 0.225, 0.230)
        code = Round(std::log2(8.7 * amplitude) * 32.0);
    } else if (amplitude > 0.1150f) {   // (15 and 16: 0.112, 0.117)
        code = Round(std::log2(17.0 * amplitude) * 16.0);
    } else if (amplitude >= kLeastAmplitude) {
        code = Round(4.0 * std::log2(119.6 * amplitude));
    } else {   // (also NaN)
        return 0;
    }
    if (code < 1) code = 1;   // (0.0078 is off the 2^(1/4) steps: the smallest that plays)
    return code > kTopAmplitudeCode ? kTopAmplitudeCode : static_cast<int>(code);
}

float ToFelt(float amplitude) {
    if (!(amplitude >= kLeastAmplitude)) return 0.0f;   // (also NaN)
    const float felt = (amplitude + std::pow(amplitude, 0.35f)) * 0.5f;
    return felt > 1.0f ? 1.0f : felt;
}

}  // namespace

SwitchPad ToSwitchPad(int sdlType) {
    constexpr int kFirst = 7;   // (SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO, then JOYCON_LEFT, JOYCON_RIGHT, JOYCON_PAIR)
    return sdlType >= kFirst && sdlType <= kFirst + 3 ? static_cast<SwitchPad>(sdlType - kFirst + 1) : SwitchPad::None;
}

Vibration ToFelt(const Vibration& vibration) {
    return {ToFelt(vibration.lowAmplitude), vibration.lowFrequency, ToFelt(vibration.highAmplitude), vibration.highFrequency};
}

Vibration Merge(const Vibration& left, const Vibration& right) {
    const Vibration& low = right.lowAmplitude > left.lowAmplitude ? right : left;   // (NaN: not stronger)
    const Vibration& high = right.highAmplitude > left.highAmplitude ? right : left;
    return {low.lowAmplitude, low.lowFrequency, high.highAmplitude, high.highFrequency};
}

RumbleBytes Encode(const Vibration& vibration, int percent) {
    float scale = percent > 0 ? static_cast<float>(percent) / 100.0f : 0.0f;
    const float top = vibration.lowAmplitude > vibration.highAmplitude ? vibration.lowAmplitude : vibration.highAmplitude;
    if (scale > 1.0f && top * scale > 1.0f) scale = top > 1.0f ? 1.0f : 1.0f / top;
    const int low = ToAmplitudeCode(vibration.lowAmplitude * scale), high = ToAmplitudeCode(vibration.highAmplitude * scale);
    if (low == 0 && high == 0) return {};
    const int lowFrequency = ToFrequencyCode(vibration.lowFrequency, 0x41, 0xBF, 0x80) - 0x40;          // (160 Hz when it has none)
    const int highFrequency = (ToFrequencyCode(vibration.highFrequency, 0x61, 0xDF, 0xA0) - 0x60) * 4;   // (320 Hz)
    return {{static_cast<uint8_t>(highFrequency & 0xFF), static_cast<uint8_t>((high * 2) | ((highFrequency >> 8) & 0x01)),
             static_cast<uint8_t>(lowFrequency | ((low & 1) << 7)), static_cast<uint8_t>(low / 2 + 0x40)}};
}

RumbleReport RumbleReport::Make(SwitchPad pad, const RumbleBytes& left, const RumbleBytes& right) {
    RumbleReport report;
    report.left = pad == SwitchPad::JoyConRight ? right : left;
    report.right = pad == SwitchPad::JoyConLeft ? left : right;
    return report;
}

MotorStrength ScaleMotors(unsigned heavy, unsigned light, int percent) {
    constexpr unsigned long long kTop = 0xFFFF;
    if (percent <= 0) return {0, 0};
    unsigned long long h = static_cast<unsigned long long>(heavy) * static_cast<unsigned>(percent) / 100u;
    unsigned long long l = static_cast<unsigned long long>(light) * static_cast<unsigned>(percent) / 100u;
    if (h > kTop || l > kTop) {   // (from the motors' own values: the same factor for both)
        const unsigned long long stronger = heavy > light ? heavy : light;
        h = heavy * kTop / stronger;
        l = light * kTop / stronger;
    }
    return {static_cast<uint16_t>(h), static_cast<uint16_t>(l)};
}

bool MotorRumble::IsDue(const MotorStrength& strength, int64_t nowNs) const {
    if (strength.heavy != m_Sent.heavy || strength.light != m_Sent.light) return true;
    return (strength.heavy != 0 || strength.light != 0) && nowNs - m_SentNs >= kMotorRefreshNs;
}

void MotorRumble::NoteSent(const MotorStrength& strength, int64_t nowNs) {
    m_Sent = strength;
    m_SentNs = nowNs;
}

RumbleReport HdRumble::MakeReport(const RumbleRequest& request) const {
    const bool isSingle = m_Pad == SwitchPad::JoyConLeft || m_Pad == SwitchPad::JoyConRight;
    return RumbleReport::Make(m_Pad, isSingle ? request.merged : request.left, isSingle ? request.merged : request.right);
}

bool HdRumble::IsDue(const RumbleReport& report, int64_t nowNs) const {
    if (m_HasSent && nowNs - m_SentNs < kLeastGapNs) return false;
    if (report != m_Sent) return true;
    return m_HasSent && !m_Sent.IsSilent() && nowNs - m_SentNs >= kRefreshNs;
}

void HdRumble::NoteSent(const RumbleReport& report, bool isTaken, int64_t nowNs) {
    m_State = isTaken ? State::On : State::Off;
    if (!isTaken) return;
    m_Sent = report;
    m_SentNs = nowNs;
    m_HasSent = true;
}

}  // namespace host::media
