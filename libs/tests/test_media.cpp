// host's pads and sound over a stand-in SDL (the SDL_ functions below), without a controller or a device: HD rumble's
// encoding against rows of the community's documented tables (dekuNukem's rumble_data_table.md, Switchbrew's HID "Rumble
// data"), the motors, which axis steers, the setting each key names, a pad polled from its opening to its end, and the sound's whole sample frames.
#include <SDL3/SDL.h>
#include <unistd.h>

#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <map>
#include <string>
#include <thread>
#include <vector>

#include "host/media/host_Gamepads.h"
#include "host/media/host_Sdl.h"
#include "host/media/host_Sound.h"
#include "ounce/ounce_MediaSettings.h"
#include "test_harness.h"

using namespace host;
using namespace host::media;

// ---- the stand-in SDL ----

struct SDL_Gamepad {
    SDL_JoystickID id = 0;
    SDL_GamepadType type = SDL_GAMEPAD_TYPE_STANDARD;
    bool isConnected = true, isOpen = false;
    uint32_t buttons = 0;
    Sint16 axes[SDL_GAMEPAD_AXIS_COUNT] = {};
    bool hasSensors = false, areSensorsOn = false;
    float accel[3] = {0, 9.80665f, 0}, gyro[3] = {};
    bool takesEffects = true;
    std::vector<std::vector<uint8_t>> effects;
    struct Rumble {
        int heavy, light;
        uint32_t ms;
    };
    std::vector<Rumble> rumbles;
};

namespace {

std::map<SDL_JoystickID, SDL_Gamepad> g_Pads;
std::map<std::string, std::string> g_Hints;
std::vector<uint32_t> g_Started;   ///< the parts of SDL, in order
bool g_HadFrameHint = false;       ///< (when the sound started)

struct FakeStream {
    SDL_AudioSpec spec;
    SDL_AudioStreamCallback callback;
    void* pUser;
    std::vector<int> pieces;
    std::vector<uint8_t> bytes;
} g_Stream;
bool g_IsResumed = true;
int g_Destroyed = 0;

}  // namespace

extern "C" {

int SDL_GetVersion() { return SDL_VERSION; }
const char* SDL_GetError() { return "refused"; }
bool SDL_SetHint(const char* name, const char* value) {
    g_Hints[name] = value;
    return true;
}
bool SDL_InitSubSystem(SDL_InitFlags flags) {
    g_Started.push_back(flags);
    if (flags == SDL_INIT_AUDIO && g_Hints.count(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES)) g_HadFrameHint = true;
    return true;
}
bool SDL_ShowSimpleMessageBox(SDL_MessageBoxFlags, const char*, const char*, SDL_Window*) { return true; }

void SDL_UpdateGamepads() {}
SDL_JoystickID* SDL_GetGamepads(int* count) {
    SDL_JoystickID* ids = static_cast<SDL_JoystickID*>(std::calloc(g_Pads.size() + 1, sizeof(SDL_JoystickID)));
    *count = 0;
    for (auto& [id, pad] : g_Pads) {
        if (pad.isConnected) ids[(*count)++] = id;
    }
    return ids;
}
void SDL_free(void* p) { std::free(p); }
SDL_Gamepad* SDL_OpenGamepad(SDL_JoystickID id) {
    g_Pads[id].id = id;
    g_Pads[id].isOpen = true;
    return &g_Pads[id];
}
void SDL_CloseGamepad(SDL_Gamepad* pad) { pad->isOpen = false; }
bool SDL_GamepadConnected(SDL_Gamepad* pad) { return pad->isConnected; }
SDL_JoystickID SDL_GetGamepadID(SDL_Gamepad* pad) { return pad->id; }
const char* SDL_GetGamepadName(SDL_Gamepad* pad) { return pad->id == 1 ? "first" : "other"; }
SDL_GamepadType SDL_GetGamepadType(SDL_Gamepad* pad) { return pad->type; }
bool SDL_GetGamepadButton(SDL_Gamepad* pad, SDL_GamepadButton button) { return (pad->buttons >> button & 1) != 0; }
Sint16 SDL_GetGamepadAxis(SDL_Gamepad* pad, SDL_GamepadAxis axis) { return pad->axes[axis]; }
bool SDL_GamepadHasSensor(SDL_Gamepad* pad, SDL_SensorType) { return pad->hasSensors; }
bool SDL_SetGamepadSensorEnabled(SDL_Gamepad* pad, SDL_SensorType, bool enabled) {
    pad->areSensorsOn = enabled;
    return true;
}
bool SDL_GetGamepadSensorData(SDL_Gamepad* pad, SDL_SensorType type, float* data, int) {
    std::memcpy(data, type == SDL_SENSOR_ACCEL ? pad->accel : pad->gyro, 3 * sizeof(float));
    return pad->areSensorsOn;
}
bool SDL_RumbleGamepad(SDL_Gamepad* pad, Uint16 heavy, Uint16 light, Uint32 ms) {
    pad->rumbles.push_back({heavy, light, ms});
    return true;
}
bool SDL_SendGamepadEffect(SDL_Gamepad* pad, const void* data, int size) {
    const uint8_t* bytes = static_cast<const uint8_t*>(data);
    pad->effects.emplace_back(bytes, bytes + size);
    return pad->takesEffects;
}

SDL_AudioStream* SDL_OpenAudioDeviceStream(SDL_AudioDeviceID, const SDL_AudioSpec* spec, SDL_AudioStreamCallback callback, void* user) {
    g_Stream = {*spec, callback, user, {}, {}};
    return reinterpret_cast<SDL_AudioStream*>(&g_Stream);
}
bool SDL_ResumeAudioStreamDevice(SDL_AudioStream*) { return g_IsResumed; }
bool SDL_PutAudioStreamData(SDL_AudioStream*, const void* data, int size) {
    g_Stream.pieces.push_back(size);
    const uint8_t* bytes = static_cast<const uint8_t*>(data);
    g_Stream.bytes.insert(g_Stream.bytes.end(), bytes, bytes + size);
    return true;
}
void SDL_DestroyAudioStream(SDL_AudioStream*) { ++g_Destroyed; }
int SDL_GetAudioStreamAvailable(SDL_AudioStream*) { return 960; }
int SDL_GetAudioStreamData(SDL_AudioStream*, void* data, int size) {
    std::memset(data, 5, static_cast<size_t>(size));
    return size;
}
bool SDL_GetAudioDeviceFormat(SDL_AudioDeviceID, SDL_AudioSpec* spec, int* frames) {
    *spec = {SDL_AUDIO_F32LE, 6, 48000};
    *frames = 480;
    return true;
}

}  // extern "C"

namespace {

// ---- the settings the pads read ----

enum Row { Headless, NoPads, Rumble, Hd, Zone, InvertX, InvertY, Motion, PercentX, PercentY, MotionX, MotionY, Drift, LogMotion, Background, Rows };
constexpr SettingInfo Switch(const char* pKey, double value) {
    return {pKey, SettingType::Bool, SettingScope::User, value, 0, 1, nullptr, nullptr, ""};
}
constexpr SettingInfo Number(const char* pKey, double value, double low, double high) {
    return {pKey, SettingType::Int, SettingScope::User, value, low, high, nullptr, nullptr, ""};
}
constexpr SettingInfo kInfos[Rows] = {
    Switch("headless", 0), Switch("no_pads", 0), Number("rumble", 100, 0, 150), Switch("hd", 1), Number("zone", 1, 0, 5),
    Switch("ix", 0), Switch("iy", 0), Switch("motion", 1), Number("px", 100, 10, 400), Number("py", 100, 10, 400),
    Switch("mx", 0), Switch("my", 0), Number("drift", 1, 0, 2), Switch("log", 0), Switch("background", 1),
};
SettingValue g_Values[Rows];

void SetUpSettings() {
    GetSettings().Register(kInfos, g_Values);
    MediaSettings keys{};
    keys.headless = {Headless};
    keys.noPads = {NoPads};
    keys.padsInBackground = {Background};
    keys.rumblePercent = {Rumble};
    keys.hdRumble = {Hd};
    keys.stickDeadZone = {Zone};
    keys.stickInvertX = {InvertX};
    keys.stickInvertY = {InvertY};
    keys.motion = {Motion};
    keys.motionPercentX = {PercentX};
    keys.motionPercentY = {PercentY};
    keys.motionInvertX = {MotionX};
    keys.motionInvertY = {MotionY};
    keys.motionDeadZone = {Drift};
    keys.logMotion = {LogMotion};
    SetMediaSettings(keys);
}

/// Each of the settings boot hands over is the one of its meaning: two keys of one type swapped would compile
void TestKeys() {
    static constexpr const char* kKeys[SET_COUNT] = {
#define KEY_(id, key, ...) key,
        OUNCE_SETTINGS(KEY_, KEY_, KEY_, KEY_, KEY_)
#undef KEY_
    };
    const auto is = [](const auto& key, const char* pName) { return key.index >= 0 && std::strcmp(kKeys[key.index], pName) == 0; };
    const auto& [headless, fullscreen, windowSize, displayHz, noPads, padsInBackground, rumblePercent, hdRumble, stickDeadZone, stickInvertX, stickInvertY, motion,
                 motionPercentX, motionPercentY, motionInvertX, motionInvertY, motionDeadZone, logMotion] = ounce::kMediaSettings;
    NN_TEST_CHECK(is(headless, "headless") && is(fullscreen, "fullscreen") && is(windowSize, "window_size") && is(displayHz, "display_hz"));
    NN_TEST_CHECK(is(noPads, "no_sdl") && is(padsInBackground, "pads_in_background") && is(rumblePercent, "rumble") && is(hdRumble, "hd_rumble") && is(stickDeadZone, "stick_dead_zone"));
    NN_TEST_CHECK(is(stickInvertX, "stick_invert_x") && is(stickInvertY, "stick_invert_y") && is(motion, "motion"));
    NN_TEST_CHECK(is(motionPercentX, "motion_sensitivity_x") && is(motionPercentY, "motion_sensitivity_y"));
    NN_TEST_CHECK(is(motionInvertX, "motion_invert_x") && is(motionInvertY, "motion_invert_y"));
    NN_TEST_CHECK(is(motionDeadZone, "motion_dead_zone") && is(logMotion, "log.motion"));
}

// ---- HD rumble's encoding ----

bool Is(const Vibration& vibration, int percent, int b0, int b1, int b2, int b3) {
    const RumbleBytes bytes = Encode(vibration, percent);
    return bytes.bytes[0] == b0 && bytes.bytes[1] == b1 && bytes.bytes[2] == b2 && bytes.bytes[3] == b3;
}
/// The code of an amplitude, from the high band's byte
int GetCode(float amplitude) { return Encode({0, 160, amplitude, 320}, 100).bytes[1] >> 1; }

void TestEncoding() {
    struct Amplitude {
        double value;
        int high, low;
    };
    constexpr Amplitude kAmplitudes[] = {
        {0.0, 0, 64},         {0.007843, 2, 32832}, {0.011823, 4, 65},    {0.019885, 10, 32834}, {0.033442, 16, 68},  {0.047296, 20, 69},
        {0.079542, 26, 32838}, {0.112491, 30, 32839}, {0.117471, 32, 72},   {0.189185, 54, 32845}, {0.224982, 62, 32847}, {0.229908, 64, 80},
        {0.395124, 114, 32860}, {0.501433, 136, 98},  {0.773316, 176, 108}, {1.002867, 200, 114}};
    for (const Amplitude& row : kAmplitudes) {
        const float value = static_cast<float>(row.value);
        const RumbleBytes both = Encode({value, 160, value, 320}, 100);
        NN_TEST_CHECK((both.bytes[1] & 0xFE) == row.high);
        NN_TEST_CHECK(((both.bytes[2] & 0x80) << 8 | both.bytes[3]) == row.low);
    }
    struct Frequency {
        double hz;
        int high, low;   ///< -1: outside that band
    };
    constexpr Frequency kFrequencies[] = {{40.875885, -1, 1},    {59.073048, -1, 18},    {140.500168, 104, 58},  {160.0, 128, 64},
                                          {299.866821, 244, 93}, {320.0, 256, 96},       {626.286133, 380, 127}, {640.0, 384, -1},
                                          {1099.916382, 484, -1}, {1252.572266, 508, -1}};
    for (const Frequency& row : kFrequencies) {
        const float hz = static_cast<float>(row.hz);
        const RumbleBytes both = Encode({0.5f, hz, 0.5f, hz}, 100);
        if (row.high >= 0) NN_TEST_CHECK(((both.bytes[1] & 1) << 8 | both.bytes[0]) == row.high);
        if (row.low >= 0) NN_TEST_CHECK((both.bytes[2] & 0x7F) == row.low);
    }
    // Every code comes back from its own amplitude (the three ranges' formulas), and the codes grow to 100
    for (int code = 1; code <= 100; ++code) {
        const double value = code >= 32   ? std::pow(2.0, code / 32.0) / 8.7
                             : code >= 16 ? std::pow(2.0, code / 16.0) / 17.0
                             : code >= 2  ? std::pow(2.0, code / 4.0) / 119.6
                                          : 0.007843;
        NN_TEST_CHECK(GetCode(static_cast<float>(value)) == code);
    }
    int last = 0;
    for (float value = 0; value <= 1.2f; value += 0.0005f) {
        const int code = GetCode(value);
        NN_TEST_CHECK(code >= last && code <= 100);
        last = code;
    }

    // Silence is 00 01 40 40, as SDL sends it
    constexpr float kNan = std::numeric_limits<float>::quiet_NaN(), kInfinity = std::numeric_limits<float>::infinity();
    NN_TEST_CHECK(Is({0, 160, 0, 320}, 100, 0x00, 0x01, 0x40, 0x40) && Is({0, 0, 0, 0}, 100, 0x00, 0x01, 0x40, 0x40));
    NN_TEST_CHECK(Is({0.002f, 100, 0.001f, 300}, 100, 0x00, 0x01, 0x40, 0x40) && Is({kNan, 100, -1, 300}, 100, 0x00, 0x01, 0x40, 0x40));
    NN_TEST_CHECK(Is({0.5f, 100, 0.5f, 300}, 0, 0x00, 0x01, 0x40, 0x40) && Is(kNoVibration, 100, 0x00, 0x01, 0x40, 0x40));
    // The reverse engineering notes' example: high 0x01a8 at 0x88, low 0x63 at 0x804d
    NN_TEST_CHECK(Is({0.189185f, 10 * std::pow(2.0f, 163.0f / 32), 0.501433f, 10 * std::pow(2.0f, 202.0f / 32)}, 100, 0xa8, 0x89, 0xe3, 0x4d));
    NN_TEST_CHECK(Is({0.501433f, 160, 0.395124f, 320}, 100, 0x00, 0x73, 0x40, 0x62));
    // One band alone: the other at 0 amplitude, its frequency kept (or 160 and 320 Hz when it has none)
    NN_TEST_CHECK(Is({0, 0, 0.229908f, 320}, 100, 0x00, 0x41, 0x40, 0x40) && Is({0.229908f, 160, 0, kNan}, 100, 0x00, 0x01, 0x40, 0x50));
    // The frequencies end at their bands, the amplitude at code 100
    const RumbleBytes low = Encode({0.5f, 10, 0.5f, 20}, 100), high = Encode({0.5f, 5000, 0.5f, kInfinity}, 100);
    NN_TEST_CHECK(low.bytes[0] == 0x04 && (low.bytes[1] & 1) == 0 && (low.bytes[2] & 0x7F) == 0x01);
    NN_TEST_CHECK(high.bytes[0] == 0xFC && (high.bytes[1] & 1) == 1 && (high.bytes[2] & 0x7F) == 0x7F);
    NN_TEST_CHECK(Is({3, 160, 3, 320}, 100, 0x00, 0xc9, 0x40, 0x72) && Is({0.9f, 160, 0.9f, 320}, 150, 0x00, 0xc9, 0x40, 0x72));
    // Over 100% the bands keep their balance: 0.9 and 0.45 at 150% are 1.0 and 0.5
    NN_TEST_CHECK(Is({0.9f, 160, 0.45f, 320}, 150, 0x00, 0x89, 0x40, 0x72));
    NN_TEST_CHECK(Encode({0.2f, 160, 0.1f, 320}, 150) == Encode({0.3f, 160, 0.15f, 320}, 100));
    NN_TEST_CHECK(Is({0.459817f, 160, 0.459817f, 320}, 50, 0x00, 0x41, 0x40, 0x50));
}

/// (a + a^0.35) / 2: 0 and 1 kept, the order kept, the frequencies kept
void TestFelt() {
    const auto felt = [](float amplitude) { return ToFelt({amplitude, 160, 0, 320}).lowAmplitude; };
    NN_TEST_CHECK(felt(0) == 0 && felt(-1) == 0 && felt(std::numeric_limits<float>::quiet_NaN()) == 0);
    NN_TEST_CHECK(felt(0.0038f) == 0 && felt(0.004f) > 0.07f && felt(3) == 1);
    NN_TEST_NEAR(felt(1), 1, 1e-6);
    NN_TEST_NEAR(felt(0.06f), 0.2165, 0.001);
    NN_TEST_NEAR(felt(0.03f), 0.1615, 0.001);
    float last = 0;
    for (float amplitude = 0.004f; amplitude <= 1; amplitude += 0.001f) {
        const float value = felt(amplitude);
        NN_TEST_CHECK(value > last && value >= amplitude && value <= 1);
        last = value;
    }
    const Vibration heart = ToFelt({0.06f, 55, 0.02f, 231});   // (OoT's heart caught)
    NN_TEST_CHECK(heart.lowFrequency == 55 && heart.highFrequency == 231 && heart.lowAmplitude > 0.2f && heart.highAmplitude > 0.12f);
    NN_TEST_CHECK(GetCode(heart.lowAmplitude) == 30 && Encode(heart, 100).bytes[1] >> 1 == 20);
    NN_TEST_CHECK(Encode(ToFelt({0, 160, 0.002f, 320}), 150) == RumbleBytes{});
}

bool Same(const Vibration& a, const Vibration& b) { return std::memcmp(&a, &b, sizeof(a)) == 0; }

/// Each band the stronger side's amplitude with that side's frequency; equal ones: the left's
void TestMerge() {
    const Vibration left{0.2f, 100, 0.6f, 300}, right{0.5f, 140, 0.1f, 250}, both{0.5f, 140, 0.6f, 300};
    NN_TEST_CHECK(Same(Merge(left, right), both) && Same(Merge(right, left), both));
    NN_TEST_CHECK(Same(Merge(left, kNoVibration), left) && Same(Merge(kNoVibration, right), right));
    NN_TEST_CHECK(Same(Merge(kNoVibration, kNoVibration), kNoVibration));
    const Vibration merged = Merge({0.3f, 120, 0.3f, 280}, {0.3f, 90, 0.3f, 330});
    NN_TEST_CHECK(merged.lowFrequency == 120 && merged.highFrequency == 280);
}

void TestReport() {
    const RumbleBytes left{{1, 2, 3, 4}}, right{{5, 6, 7, 8}};
    const auto is = [&](SwitchPad pad, const RumbleBytes& a, const RumbleBytes& b) {
        const RumbleReport report = RumbleReport::Make(pad, left, right);
        return report.id == 0x10 && report.number == 0 && report.left == a && report.right == b;
    };
    NN_TEST_CHECK(is(SwitchPad::Pro, left, right) && is(SwitchPad::JoyConPair, left, right));
    NN_TEST_CHECK(is(SwitchPad::JoyConLeft, left, left) && is(SwitchPad::JoyConRight, right, right));

    // SDL's Switch Pro and Joy-Con types, nothing else (Xbox, PlayStation, GameCube, virtual)
    NN_TEST_CHECK(ToSwitchPad(SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO) == SwitchPad::Pro);
    NN_TEST_CHECK(ToSwitchPad(SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT) == SwitchPad::JoyConLeft);
    NN_TEST_CHECK(ToSwitchPad(SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT) == SwitchPad::JoyConRight);
    NN_TEST_CHECK(ToSwitchPad(SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR) == SwitchPad::JoyConPair);
    for (int type = 0; type < 16; ++type) {
        if (type < 7 || type > 10) NN_TEST_CHECK(ToSwitchPad(type) == SwitchPad::None);
    }
    NN_TEST_CHECK(HdRumble(SwitchPad::Pro, true).GetState() == HdRumble::State::Unknown);
    NN_TEST_CHECK(HdRumble(SwitchPad::Pro, false).GetState() == HdRumble::State::Off);
    NN_TEST_CHECK(HdRumble(SwitchPad::None, true).GetState() == HdRumble::State::Off);

    // When one is sent
    constexpr int64_t kGapNs = 32000000, kAgainNs = 40000000, kNow = 5000000000;
    const RumbleBytes on{{0x00, 0x41, 0x40, 0x50}}, other{{0x00, 0x43, 0x40, 0x50}};
    const RumbleReport quiet = RumbleReport::Make(SwitchPad::Pro, {}, {}), loud = RumbleReport::Make(SwitchPad::Pro, on, on),
                       changed = RumbleReport::Make(SwitchPad::Pro, other, on);
    HdRumble pad(SwitchPad::Pro, true);
    NN_TEST_CHECK(!pad.IsDue(quiet, kNow) && pad.IsDue(loud, kNow));   // (a new pad: silence is nothing, a rumble goes at once)
    pad.NoteSent(loud, true, kNow);
    NN_TEST_CHECK(pad.GetState() == HdRumble::State::On);
    NN_TEST_CHECK(!pad.IsDue(changed, kNow + kGapNs - 1) && pad.IsDue(changed, kNow + kGapNs));
    NN_TEST_CHECK(!pad.IsDue(loud, kNow + kAgainNs - 1) && pad.IsDue(loud, kNow + kAgainNs));
    NN_TEST_CHECK(!pad.IsDue(quiet, kNow + kGapNs - 1) && pad.IsDue(quiet, kNow + kGapNs));
    pad.NoteSent(quiet, true, kNow);
    NN_TEST_CHECK(!pad.IsDue(quiet, kNow + 10 * kAgainNs));   // (silence that was sent)
}

// ---- the motors ----

void TestMotors() {
    const auto is = [](unsigned heavy, unsigned light, int percent, int outHeavy, int outLight) {
        const MotorStrength out = ScaleMotors(heavy, light, percent);
        return out.heavy == outHeavy && out.light == outLight;
    };
    constexpr int kPercents[] = {0, 25, 50, 75, 100, 125, 150};
    constexpr unsigned kValues[] = {0, 1, 300, 6880, 20000, 43690, 50000, 65535};
    for (const unsigned heavy : kValues) {
        for (const unsigned light : kValues) {
            NN_TEST_CHECK(is(heavy, light, 0, 0, 0) && is(heavy, light, -5, 0, 0));
            MotorStrength last{};
            for (const int percent : kPercents) {
                const MotorStrength out = ScaleMotors(heavy, light, percent);
                NN_TEST_CHECK(out.heavy >= last.heavy && out.light >= last.light);   // (it grows with the percentage)
                last = out;
                const uint64_t fullHeavy = uint64_t{heavy} * static_cast<unsigned>(percent) / 100;
                const uint64_t fullLight = uint64_t{light} * static_cast<unsigned>(percent) / 100;
                if (percent <= 100 || (fullHeavy <= 0xFFFF && fullLight <= 0xFFFF)) {   // (each motor on its own)
                    NN_TEST_CHECK(out.heavy == fullHeavy && out.light == fullLight);
                    continue;
                }
                NN_TEST_CHECK((out.heavy > out.light ? out.heavy : out.light) == 0xFFFF);
                if (heavy == 0 || light == 0) continue;
                const f64 balance = static_cast<f64>(heavy) / light, least = out.heavy < out.light ? out.heavy : out.light;
                NN_TEST_NEAR(static_cast<f64>(out.heavy) / out.light, balance, balance * 2 / least + 1e-9);
            }
        }
    }
    NN_TEST_CHECK(is(20000, 10000, 50, 10000, 5000) && is(20000, 10000, 150, 30000, 15000));
    NN_TEST_CHECK(is(50000, 30000, 150, 0xFFFF, 39321) && is(30000, 50000, 150, 39321, 0xFFFF));   // (5:3, not 65535:45000)
    NN_TEST_CHECK(is(65535, 65535, 150, 0xFFFF, 0xFFFF) && is(43690, 0, 150, 65535, 0));

    constexpr int64_t kHalfNs = 500000000;   // (SDL's effect ends after a second)
    MotorRumble motors;
    NN_TEST_CHECK(motors.IsDue({1000, 0}, 1000) && !motors.IsDue({0, 0}, 1000 + kHalfNs));
    motors.NoteSent({1000, 0}, 1000);
    NN_TEST_CHECK(!motors.IsDue({1000, 0}, 1000) && !motors.IsDue({1000, 0}, 1000 + kHalfNs - 1) && motors.IsDue({1000, 0}, 1000 + kHalfNs));
    NN_TEST_CHECK(motors.IsDue({0, 0}, 1000));   // (a stop)
}

// ---- the sticks ----

void TestSticks() {
    NN_TEST_CHECK(CutStickAxis(7849, 0) == 0 && CutStickAxis(7850, 0) == 7850 && CutStickAxis(-7849, 0) == 0 && CutStickAxis(-7850, 0) == -7850);
    NN_TEST_CHECK(CutStickAxis(-32768, 0) == -32767 && CutStickAxis(1639, 1) == 1639 && CutStickAxis(1638, 1) == 0);
    NN_TEST_CHECK(CutStickAxis(9830, 5) == 0 && CutStickAxis(9831, 5) == 9831 && CutStickAxis(7850, 6) == 7850);

    const auto filter = [](RestGate& gate, StickState sticks) {
        gate.Filter(sticks);
        return sticks;
    };
    {   // An axis held from the start, never at rest; the others are free
        RestGate gate;
        for (int i = 0; i < 100; ++i) NN_TEST_CHECK(filter(gate, {{0, 0, -32767, 0}}).axes[2] == 0);
        const StickState out = filter(gate, {{20000, 0, -32767, 0}});
        NN_TEST_CHECK(out.axes[0] == 20000 && out.axes[2] == 0);
    }
    {   // A stick at rest at the start steers either way
        RestGate gate;
        filter(gate, {});
        const StickState out = filter(gate, {{-30000, 12000, 0, 0}});
        NN_TEST_CHECK(out.axes[0] == -30000 && out.axes[1] == 12000);
    }
    {   // A worn stick that rests past the dead zone: not until it was pushed the other way
        RestGate gate;
        for (int i = 0; i < 10; ++i) NN_TEST_CHECK(filter(gate, {{9000, 0, 0, 0}}).axes[0] == 0);
        NN_TEST_CHECK(filter(gate, {{-25000, 0, 0, 0}}).axes[0] == -25000);
        NN_TEST_CHECK(filter(gate, {{9000, 0, 0, 0}}).axes[0] == 9000);
    }
}

// ---- the pads, polled ----

constexpr int64_t kPollNs = 4000000, kSecond = 1000000000;
int64_t g_Now = kSecond;
bool g_IsGameSending = true;   ///< its vibration thread's silence and strengths, without a pause
struct {
    Vibration left = kNoVibration;
    float heavy = 0, light = 0;
} g_Vibration;

struct Input {
    int count;
    uint64_t buttons;
    StickState sticks;
};
/// Polls for that long, then reads as the game does
Input Run(Gamepads& pads, int64_t ns) {
    for (const int64_t end = g_Now + ns; g_Now < end; g_Now += kPollNs) {
        if (g_IsGameSending) {
            pads.SetVibration(Gamepads::Side::Left, g_Vibration.left);
            pads.SetMotors(g_Vibration.heavy, g_Vibration.light);
        }
        pads.Poll(g_Now);
    }
    Input input{};
    input.count = pads.Read(&input.buttons, &input.sticks);
    return input;
}

void TestStop() {
    for (const bool isPollThread : {true, false}) {
        static Gamepads s_Two[2];
        Gamepads& pads = s_Two[isPollThread ? 0 : 1];
        g_Values[Headless].number = 1;   // (Read starts no thread: this test polls)
        uint64_t none = 0;
        StickState rest{};
        pads.Read(&none, &rest);
        g_Values[Headless].number = 0;
        SDL_Gamepad& pad = g_Pads[4];
        pad = {};
        g_Vibration = {{0.5f, 120, 0.3f, 280}, 1.0f, 0.5f};
        g_Now += 2 * kSecond;
        std::atomic<bool> isPolled{false};
        std::thread polling([&] {
            Run(pads, kPollNs);
            isPolled = true;
            if (isPollThread) return pads.Stop();
            for (int i = 0; i < 500 && pad.isOpen; ++i) Run(pads, kPollNs), usleep(1000);
        });
        while (!isPolled) usleep(100);
        if (!isPollThread) pads.Stop();
        else polling.join();
        NN_TEST_CHECK(!pad.isOpen && pad.rumbles.size() == 2 && pad.rumbles[0].heavy == 65535 && pad.rumbles[1].heavy == 0);
        if (polling.joinable()) polling.join();
        NN_TEST_CHECK(pad.rumbles.size() == 2);
        g_Vibration = {};
        g_Pads.erase(4);
    }
}

void TestPads() {
    // (as a headless run's: Read opens nothing by itself, the test polls)
    g_Values[Headless].number = 1;
    static Gamepads s_Pads;
    uint64_t none = 0;
    StickState rest{};
    NN_TEST_CHECK(s_Pads.Read(&none, &rest) == 0 && Run(s_Pads, kPollNs).count == 0);
    g_Values[Headless].number = 0;

    SDL_Gamepad& pro = g_Pads[1];
    pro.type = SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO;
    pro.hasSensors = true;
    SDL_Gamepad& xbox = g_Pads[2];
    xbox.type = SDL_GAMEPAD_TYPE_XBOXONE;
    Input input = Run(s_Pads, kSecond + kPollNs);
    char name[32];
    s_Pads.CopyFirstName(name, sizeof(name));
    NN_TEST_CHECK(input.count == 2 && input.buttons == 0 && std::strcmp(name, "first") == 0);

    // The buttons of both, a trigger as a button, the larger deflection of each axis; SDL's y points down
    pro.buttons = 1u << SDL_GAMEPAD_BUTTON_SOUTH;
    pro.axes[SDL_GAMEPAD_AXIS_LEFTX] = 10000;
    pro.axes[SDL_GAMEPAD_AXIS_LEFTY] = -20000;
    pro.axes[SDL_GAMEPAD_AXIS_RIGHT_TRIGGER] = 8001;
    xbox.buttons = 1u << SDL_GAMEPAD_BUTTON_DPAD_RIGHT;
    xbox.axes[SDL_GAMEPAD_AXIS_LEFTX] = -30000;
    xbox.axes[SDL_GAMEPAD_AXIS_RIGHTX] = 1000;   // (in the dead zone)
    xbox.axes[SDL_GAMEPAD_AXIS_LEFT_TRIGGER] = 8000;
    input = Run(s_Pads, kPollNs);
    NN_TEST_CHECK(input.buttons == (ToBit(PadInput::South) | ToBit(PadInput::Right) | ToBit(PadInput::RightTrigger)));
    NN_TEST_CHECK(input.sticks.axes[0] == -30000 && input.sticks.axes[1] == 20000 && input.sticks.axes[2] == 0);
    xbox.axes[SDL_GAMEPAD_AXIS_RIGHTX] = 5000;
    xbox.axes[SDL_GAMEPAD_AXIS_RIGHTY] = 6000;
    input = Run(s_Pads, kPollNs);
    NN_TEST_CHECK(input.sticks.axes[2] == 5000 && input.sticks.axes[3] == -6000);
    g_Values[InvertX].number = g_Values[InvertY].number = 1;
    input = Run(s_Pads, kPollNs);
    NN_TEST_CHECK(input.sticks.axes[2] == -5000 && input.sticks.axes[3] == 6000);

    // The vibration: HD rumble to the Switch pad, about every 40 ms while it goes on; the motors to the other, twice a second
    NN_TEST_CHECK(pro.effects.empty() && pro.rumbles.empty() && xbox.rumbles.empty());
    g_Vibration = {{0.5f, 120, 0.3f, 280}, 1.0f, 0.5f};
    Run(s_Pads, kSecond);
    NN_TEST_CHECK(pro.effects.size() >= 1000 / 41 && pro.effects.size() <= 1 + 1000 / 32 && pro.rumbles.empty());
    const RumbleReport expected = RumbleReport::Make(SwitchPad::Pro, Encode(ToFelt({0.5f, 120, 0.3f, 280}), 100), {});
    NN_TEST_CHECK(pro.effects[0].size() == sizeof(expected) && std::memcmp(pro.effects[0].data(), &expected, sizeof(expected)) == 0);
    NN_TEST_CHECK(xbox.effects.empty() && xbox.rumbles.size() == 2 && xbox.rumbles[0].heavy == 65535 && xbox.rumbles[0].light == 32767);
    g_Vibration = {kNoVibration, 0, 0};
    const size_t before = pro.effects.size();
    Run(s_Pads, kSecond);
    NN_TEST_CHECK(pro.effects.size() == before + 1 && xbox.rumbles.size() == 3 && xbox.rumbles[2].heavy == 0 && xbox.rumbles[2].ms == 0);

    // It ends behind another window, and when the game has stopped sending; and goes on after
    const auto isSounding = [&] { return xbox.rumbles.back().heavy != 0; };
    g_Vibration = {{0.5f, 120, 0.3f, 280}, 1.0f, 0.5f};
    Run(s_Pads, kPollNs);
    NN_TEST_CHECK(isSounding());
    g_Values[Background].number = 0;
    Run(s_Pads, kPollNs);
    NN_TEST_CHECK(!isSounding());
    g_Values[Background].number = 1;
    Run(s_Pads, kPollNs);
    NN_TEST_CHECK(isSounding());
    g_IsGameSending = false;
    Run(s_Pads, 280000000);
    NN_TEST_CHECK(isSounding());
    Run(s_Pads, 40000000);
    const RumbleReport silence;
    NN_TEST_CHECK(!isSounding() && std::memcmp(pro.effects.back().data(), &silence, sizeof(silence)) == 0);
    const size_t stopped = xbox.rumbles.size();
    Run(s_Pads, 2 * kSecond);
    NN_TEST_CHECK(xbox.rumbles.size() == stopped);
    g_IsGameSending = true;
    Run(s_Pads, kPollNs);
    NN_TEST_CHECK(isSounding());
    g_Vibration = {};
    Run(s_Pads, kSecond);
    pro.effects.resize(before + 1), xbox.rumbles.resize(3);

    // The strength the player set: half of it to both kinds, from a pad's next poll
    g_Values[Rumble].number = 50;
    g_Vibration = {{0.5f, 120, 0.3f, 280}, 1.0f, 0.5f};
    Run(s_Pads, kPollNs);
    const RumbleReport half = RumbleReport::Make(SwitchPad::Pro, Encode(ToFelt({0.5f, 120, 0.3f, 280}), 50), {});
    NN_TEST_CHECK(!(half == expected) && pro.effects.size() == before + 2 && std::memcmp(pro.effects.back().data(), &half, sizeof(half)) == 0);
    NN_TEST_CHECK(xbox.rumbles.size() == 4 && xbox.rumbles[3].heavy == 32767 && xbox.rumbles[3].light == 16383);
    g_Vibration = {kNoVibration, 0, 0};
    Run(s_Pads, kSecond);
    g_Values[Rumble].number = 100;

    // One whose SDL refuses the report: the motors, for good, with what plays at once
    SDL_Gamepad& joyCon = g_Pads[3];
    joyCon.type = SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT;
    joyCon.takesEffects = false;
    Run(s_Pads, kSecond + kPollNs);
    g_Vibration = {{0.5f, 120, 0.3f, 280}, 1.0f, 0};
    Run(s_Pads, kPollNs);
    NN_TEST_CHECK(joyCon.effects.size() == 1 && joyCon.rumbles.size() == 1 && joyCon.rumbles[0].heavy == 65535);
    // (a single Joy-Con plays both sides merged: the left's effect on a right one)
    NN_TEST_CHECK(joyCon.effects[0].size() == 10 && std::memcmp(&joyCon.effects[0][2], &expected.left, 4) == 0 &&
                  std::memcmp(&joyCon.effects[0][6], &expected.left, 4) == 0);
    joyCon.takesEffects = true;
    Run(s_Pads, kSecond);
    NN_TEST_CHECK(joyCon.effects.size() == 1);

    // The motion of the pad with sensors: a turn about the vertical at one turn a second; none once the setting is off
    pro.gyro[1] = 6.28318531f;
    for (int i = 0; i < 40; ++i) {   // (a sensor never repeats a reading to the bit)
        pro.accel[0] = i % 2 != 0 ? 1e-4f : 0;
        Run(s_Pads, kPollNs);
    }
    MotionSample samples[kMotionHistory];
    NN_TEST_CHECK(pro.areSensorsOn && s_Pads.ReadMotion(samples) == kMotionHistory);
    NN_TEST_NEAR(samples[0].state.gyro[2], 1, 1e-3);
    NN_TEST_CHECK(samples[0].number == samples[1].number + 1 && samples[0].intervalNs == kPollNs);
    g_Values[Motion].number = 0;
    Run(s_Pads, kPollNs);
    NN_TEST_CHECK(!pro.areSensorsOn && s_Pads.ReadMotion(samples) == 0);

    // A tap between two reads is told once, a button that is held too
    pro.buttons = xbox.buttons = 0;
    Run(s_Pads, kPollNs);
    s_Pads.TakePresses();
    pro.buttons = 1u << SDL_GAMEPAD_BUTTON_EAST;
    Run(s_Pads, 3 * kPollNs);
    pro.buttons = 0;
    input = Run(s_Pads, kPollNs);
    NN_TEST_CHECK((input.buttons & ToBit(PadInput::East)) == 0 && s_Pads.TakePresses() == ToBit(PadInput::East) && s_Pads.TakePresses() == 0);
    xbox.buttons = 1u << SDL_GAMEPAD_BUTTON_WEST;
    Run(s_Pads, kPollNs);
    NN_TEST_CHECK(s_Pads.TakePresses() == ToBit(PadInput::West));
    Run(s_Pads, 4 * kPollNs);
    NN_TEST_CHECK(s_Pads.TakePresses() == 0);

    // The end of the program: silence to each, and closed. By the thread that polls, and by another
    TestStop();

    // Unplugged
    pro.isConnected = xbox.isConnected = joyCon.isConnected = false;
    input = Run(s_Pads, kSecond + kPollNs);
    s_Pads.CopyFirstName(name, sizeof(name));
    NN_TEST_CHECK(input.count == 0 && input.buttons == 0 && name[0] == 0);
}

// ---- the sound ----

void TestSound() {
    unsetenv("SDL_AUDIO_DEVICE_SAMPLE_FRAMES");
    static uint8_t s_Next = 0;
    const auto count = [](void* pUser, std::span<uint8_t> out) {
        NN_TEST_CHECK(pUser == &s_Next);
        for (uint8_t& byte : out) byte = s_Next++;
    };
    // 5.1's sample frames are 12 bytes, which do not divide a power of two; stereo's, and floats
    struct Case {
        int channels;
        SampleFormat format;
        int frameSize;
    };
    for (const Case& c : {Case{6, SampleFormat::S16, 12}, Case{2, SampleFormat::S16, 4}, Case{6, SampleFormat::Float, 24}}) {
        s_Next = 0;
        NN_TEST_CHECK(OpenSoundOutput(48000, c.channels, c.format, count, &s_Next));
        NN_TEST_CHECK(g_Stream.spec.channels == c.channels && g_Stream.spec.freq == 48000);
        NN_TEST_CHECK(g_Stream.spec.format == (c.format == SampleFormat::S16 ? SDL_AUDIO_S16LE : SDL_AUDIO_F32LE));
        const int wanted = 480 * c.frameSize;
        g_Stream.callback(g_Stream.pUser, reinterpret_cast<SDL_AudioStream*>(&g_Stream), wanted, wanted);
        NN_TEST_CHECK(g_Stream.bytes.size() == static_cast<size_t>(wanted));
        for (const int piece : g_Stream.pieces) NN_TEST_CHECK(piece > 0 && piece % c.frameSize == 0);
        for (size_t i = 0; i < g_Stream.bytes.size(); ++i) NN_TEST_CHECK(g_Stream.bytes[i] == static_cast<uint8_t>(i));
    }
    NN_TEST_CHECK(g_HadFrameHint && g_Hints[SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES] == "480" && GetSoundOutputChannels() == 6);

    const int destroyed = g_Destroyed;
    {
        Microphone microphone = Microphone::Open(48000, 1, SDL_AUDIO_S16LE);
        std::byte bytes[4]{};
        NN_TEST_CHECK(microphone && microphone.GetAvailable() == 960 && microphone.Read(bytes) == 4 && bytes[3] == std::byte{5});
        Microphone moved = std::move(microphone);
        NN_TEST_CHECK(moved && !microphone && microphone.Read(bytes) == 0);
    }
    NN_TEST_CHECK(g_Destroyed == destroyed + 1);
    g_IsResumed = false;
    NN_TEST_CHECK(!Microphone::Open(48000, 1, SDL_AUDIO_S16LE) && g_Destroyed == destroyed + 2);
}

}  // namespace

/// With the argument "headless": SDL's own SIGTERM handlers are off before its first part starts, as no window reads the quit
/// event they make of it. Without, they stay: a window's close on SIGTERM needs them
int main(int argc, char** argv) {
    SetUpSettings();
    const bool isHeadless = argc > 1 && std::strcmp(argv[1], "headless") == 0;
    if (isHeadless) g_Values[Headless].number = 1;
    NN_TEST_CHECK(StartSdl(SDL_INIT_GAMEPAD) && g_Started.size() == 1);
    NN_TEST_CHECK(g_Hints.count(SDL_HINT_NO_SIGNAL_HANDLERS) == (isHeadless ? 1u : 0u));
    if (isHeadless) return nn::test::g_Failures != 0;
    TestKeys();
    TestEncoding();
    TestFelt();
    TestMerge();
    TestReport();
    TestMotors();
    TestSticks();
    TestPads();
    TestSound();
    return nn::test::g_Failures != 0;
}
