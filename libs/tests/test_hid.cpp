// The game's one controller: its controls, the captured mouse as a stick, a test's presses, recordings and their replay, and
// nn::hid's states and vibration over them
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <unistd.h>

#include "child_process.h"
#include "game/game_PlayerCamera.h"
#include "host/media/host_Gamepads.h"
#include "host/media/host_Window.h"
#include "host/os.h"
#include "nn/hid/hid_Npad.h"
#include "nn/hid/hid_SixAxisSensor.h"
#include "nn/hid/hid_Vibration.h"
#include "ounce/ounce_FrameTime.h"
#include "ounce/ounce_MouseCamera.h"
#include "settings_table.h"
#include "src/hid/hid_VibrationMotors.h"
#include "src/ounce/ounce_Version.h"
#include "src/ounce/ounce_Controls.h"
#include "src/ounce/ounce_InputRecording.h"
#include "src/ounce/ounce_InputScript.h"
#include "src/ounce/ounce_MouseStick.h"
#include "src/ounce/ounce_PlayerInput.h"
#include "test_harness.h"

using namespace ounce;

// ---- the window, the game and the runtime around it ----
namespace {
bool g_Held[256];
bool g_IsInFront = true, g_IsLoading = false, g_IsCaptured = true;
double g_Clock = 0;
int g_MouseX = 0, g_MouseY = 0;
uint64_t g_PadInputs = 0;
host::media::StickState g_PadSticks{};
float g_Heavy = -1, g_Light = -1;
uint8_t g_Pressed[256];
}  // namespace

// (one pad, in place of SDL's)
namespace host::media {
Gamepads& GetGamepads() {
    static constinit Gamepads s_Gamepads;
    return s_Gamepads;
}
int Gamepads::Read(uint64_t* pButtons, StickState* pSticks) {
    *pButtons |= g_PadInputs, *pSticks = g_PadSticks;
    return 1;
}
int Gamepads::ReadMotion(std::span<MotionSample>) const { return 0; }
Window& GetWindow() {
    static constinit Window s_Window;
    return s_Window;
}
void Window::TakePresses(std::span<uint8_t, kKeys> out) {
    std::memcpy(out.data(), g_Pressed, sizeof(g_Pressed));
    std::memset(g_Pressed, 0, sizeof(g_Pressed));
}
void Window::GetScreenSize(int* pWidth, int* pHeight) const { *pWidth = *pHeight = 0; }
void Gamepads::SetMotors(float heavy, float light) { g_Heavy = heavy, g_Light = light; }
void Gamepads::SetVibration(Side, const Vibration&) {}
}  // namespace host::media

const char* ounce::GetVersion() { return "test"; }

extern "C" {
int hos_key_down(int key) { return g_Held[key & 255]; }
int hos_window_focused(void) { return g_IsInFront; }
int hos_mouse_take(int32_t* pX, int32_t* pY) {
    *pX = g_MouseX, *pY = g_MouseY;
    g_MouseX = g_MouseY = 0;
    return g_IsCaptured;
}
void hos_mouse_give_back(int32_t x, int32_t y) { g_MouseX += x, g_MouseY += y; }
volatile int64_t hos_present_count = 0;
int hos_fps_max(void) { return 60; }
int hos_display_refresh_mhz(void) { return 60000; }
int game_loading(void) { return g_IsLoading; }
void gpu_shots_anchor(void) {}
int game_textures_settled(void) { return 1; }
}

namespace {

constexpr int kMouseLeft = 1, kMouseRight = 2, kTab = 9, kReturn = 13, kAlt = 18, kLeft = 0x25;   // (host::media::Key)

void Release() { std::memset(g_Held, 0, sizeof(g_Held)); }

void TestControls() {
    ounce_test::g_Values[SET_KEY_MOVE_UP].pText = "90,0";
    Controls& controls = GetControls();
    NN_TEST_CHECK(controls.GetKey(HOS_KEY_MOVE_UP, 0) == 'Z' && controls.GetKey(HOS_KEY_MOVE_LEFT, 0) == 'A');
    NN_TEST_CHECK(controls.GetKey(HOS_SW_Y, 0) == kMouseLeft && controls.GetKey(HOS_SW_ZL, 1) == kMouseRight);
    // (no gamepad input for a control that is keys alone)
    NN_TEST_CHECK(controls.GetPadInput(HOS_KEY_MOVE_UP) == -1);
    Release(), g_Held['Z'] = true;
    NN_TEST_CHECK(controls.IsDown(HOS_KEY_MOVE_UP, false));
    Release(), g_Held[kLeft] = true;
    NN_TEST_CHECK(controls.IsDown(HOS_KEY_CAM_LEFT, false));

    // The mouse's button that is held when the capture begins counts once it was let go, and only while it is captured
    Release(), g_Held[kMouseLeft] = true;
    controls.ArmMouse(true);
    NN_TEST_CHECK(!controls.IsDown(HOS_SW_Y, true));
    Release(), controls.ArmMouse(true), g_Held[kMouseLeft] = true, controls.ArmMouse(true);
    NN_TEST_CHECK(controls.IsDown(HOS_SW_Y, true) && !controls.IsDown(HOS_SW_Y, false));
    controls.ArmMouse(false);
    NN_TEST_CHECK(!controls.IsDown(HOS_SW_Y, true));

    // A key is taken from the control that had it, a gamepad's input changes places
    controls.SetKey(HOS_KEY_CAM_UP, 0, 'E');
    NN_TEST_CHECK(controls.GetKey(HOS_SW_A, 0) == 0 && controls.GetKey(HOS_KEY_CAM_UP, 0) == 'E');
    controls.SetPadInput(HOS_KEY_CAM_UP, HOS_PAD_SOUTH);   // (it has no gamepad input)
    NN_TEST_CHECK(controls.GetPadInput(HOS_SW_B) == HOS_PAD_SOUTH);
    controls.SetPadInput(HOS_SW_A, HOS_PAD_SOUTH);
    NN_TEST_CHECK(controls.GetPadInput(HOS_SW_A) == HOS_PAD_SOUTH && controls.GetPadInput(HOS_SW_B) == HOS_PAD_EAST);
    NN_TEST_CHECK(controls.MapPad(uint64_t{1} << HOS_PAD_SOUTH | uint64_t{1} << HOS_PAD_EAST) == (ToBit(Button::A) | ToBit(Button::B)));

    // Alt+Enter is fullscreen, not Plus
    Release(), g_Held[kReturn] = true;
    NN_TEST_CHECK(controls.IsDown(HOS_SW_PLUS, false));
    g_Held[kAlt] = true;
    NN_TEST_CHECK(!controls.IsDown(HOS_SW_PLUS, false));
    g_Held[kTab] = true;   // (Alt hides no other key)
    NN_TEST_CHECK(controls.IsDown(HOS_SW_PLUS, false));
    controls.Reset();
    NN_TEST_CHECK(controls.GetKey(HOS_KEY_MOVE_UP, 0) == 'W' && controls.GetKey(HOS_SW_A, 0) == 'E' && controls.GetPadInput(HOS_SW_A) == HOS_PAD_EAST);
    Release();
}

void TestMouseStick() {
    constexpr int64_t kTick = 10000000;
    MouseStick stick;
    PadState state;
    stick.Move({0, 0, false}, 1, false, false, kTick);
    NN_TEST_CHECK(!stick.Read(&state));
    // (one count is lifted past the dead zone, to 20%; up is positive)
    stick.Move({0, -1, true}, 1, false, false, 2 * kTick);
    NN_TEST_CHECK(stick.Read(&state) && state.sticks[2] == 0 && state.sticks[3] == std::lround(0.2 * PadState::kMost));
    NN_TEST_CHECK(!stick.IsDue(3 * kTick - 1) && stick.IsDue(3 * kTick));
    stick = {};
    stick.Move({0, -1, true}, 1, true, false, 100 * kTick);
    stick.Read(&state);
    NN_TEST_CHECK(state.sticks[3] < 0);
    // Let go, it settles within 0.1 s
    stick = {};
    stick.Move({1000, 0, true}, 1, false, false, 200 * kTick);
    stick.Read(&state);
    NN_TEST_CHECK(state.sticks[2] == PadState::kMost && state.sticks[3] == 0);
    for (int i = 1; i <= 10; ++i) stick.Move({0, 0, true}, 1, false, false, (200 + i) * kTick);
    stick.Read(&state);
    NN_TEST_CHECK(state.sticks[2] < PadState::kMost / 4);
    // While it points it stays, and is centred when that ends
    stick.Move({20, 0, true}, 1, false, true, 300 * kTick);
    stick.Move({0, 0, true}, 1, false, true, 350 * kTick);
    stick.Read(&state);
    NN_TEST_CHECK(state.sticks[2] == std::lround(0.6 * PadState::kMost));
    stick.Move({0, 0, true}, 1, false, false, 351 * kTick);
    stick.Read(&state);
    NN_TEST_CHECK(state.sticks[2] == 0);
}

void TestScript() {
    InputScript script;
    NN_TEST_CHECK(script.Add("0.5:A+ZR, 1:LUP/1000,1.5:LRIGHT+PLUS/100,2:GYL+GYD/10", 100) == 4 && script.GetEndMs() == 2110);
    const auto at = [&](int64_t ms) {
        PadState state;
        script.Apply(ms, &state);
        return state;
    };
    NN_TEST_CHECK(at(599) == PadState{} && at(600).buttons == (ToBit(Button::A) | ToBit(Button::ZR)) && at(800) == PadState{});
    NN_TEST_CHECK(at(1100).sticks[1] == PadState::kMost && at(1650).sticks[0] == PadState::kMost && at(1650).sticks[1] == PadState::kMost);
    InputScript::Turn turn;
    NN_TEST_CHECK(!script.GetTurn(2099, &turn) && script.GetTurn(2105, &turn) && turn.yaw == 0.5f && turn.pitch == -0.5f);
    NN_TEST_CHECK(script.Add("", 0) == 0 && script.Add(" ,\n", 0) == 0);
    // Spaces, line breaks and a plus before a number; two of them in 10 s
    script = {};
    NN_TEST_CHECK(script.Add("1:A/ 300\n+5 : B + ZR / +50 ,\r\n 7:X\n", 0) == 3 && at(1299).buttons == ToBit(Button::A) && at(1300) == PadState{});
    NN_TEST_CHECK(at(5049).buttons == (ToBit(Button::B) | ToBit(Button::ZR)) && at(5050) == PadState{} && at(7199).buttons == ToBit(Button::X));
    // What is no press is told with its place, and nothing of the text counts
    const auto problem = [&](const char* pText, const char* pSaid) {
        std::string said;
        return script.Add(pText, 0, &said) == -1 && script.GetEndMs() == 7200 && said == pSaid;
    };
    NN_TEST_CHECK(problem("9:B,x:A", "no time in seconds at character 5, \"x:A\"") && problem("9:B,10:Q/5", "no button at character 8, \"Q/5\""));
    NN_TEST_CHECK(problem("9:B/", "no time to hold in ms at character 5, \"\"") && problem("9:B/0", "no time to hold in ms at character 5, \"0\""));
    NN_TEST_CHECK(problem("9:B/5.5", "not a whole number of ms to hold at character 6, \".5\"") && problem("9 B", "no \":\" after the time at character 3, \"B\""));
    NN_TEST_CHECK(problem("-9:B", "no time in seconds at character 1, \"-9:B\"") && problem("9:A+", "no button at character 5, \"\""));
    script.Drop(8000);
    NN_TEST_CHECK(script.IsEmpty());
    NN_TEST_CHECK(InputScript::FindButton("MINUS") == 11 && InputScript::FindButton("LUP") == -1);
}

std::string ReadText(const std::string& path) {
    std::ifstream file(path);
    return (std::stringstream() << file.rdbuf()).str();
}

/// A session of 200 frames, five of them in a load: each frame's pad read twice, and the mouse's camera; what the game was given
std::string Play(bool isLive, int loadStart) {
    std::string given;
    InputRecording& recording = GetInputRecording();
    int played = 0;
    for (int frame = 1; frame <= 200; ++frame) {
        g_Clock = frame, g_IsLoading = frame >= loadStart && frame < loadStart + 5;
        PadState first, second;
        if (isLive) first.buttons = static_cast<uint64_t>(played / 7), first.sticks[0] = played * 10, second.buttons = 0xFFFF;   // (a late press)
        recording.PassPad(&first), recording.PassPad(&second);
        NN_TEST_CHECK(first == second);
        host::media::MotionSample samples[2]{};
        samples[0].number = played + 2, samples[1].number = played + 1, samples[0].state.gyro[1] = static_cast<float>(played) / 3;
        const int count = recording.PassMotion(samples, isLive ? 2 : 0);
        int32_t x = 0, y = 0;
        double sensitivity = isLive ? 1 + played % 5 / 10.0 : 99;
        recording.PassMouse(&x, &y, &sensitivity, [](int32_t* pX, int32_t* pY) {
            *pX = static_cast<int32_t>(g_Clock) % 3, *pY = -1;
            return true;
        });
        if (g_IsLoading) {   // (what comes then reaches the game neither live nor replayed)
            NN_TEST_CHECK(first == PadState{} && count == 0 && x == 0 && y == 0);
            continue;
        }
        ++played;
        char line[200];
        std::snprintf(line, sizeof(line), "%llx %d %d %lld %a %d %d %g\n", static_cast<unsigned long long>(first.buttons), first.sticks[0], count,
                      count != 0 ? static_cast<long long>(samples[0].number) : 0, count != 0 ? static_cast<double>(samples[0].state.gyro[1]) : 0, x, y, sensitivity);
        given += line;
        if (played == 100) recording.NoteResize(800, 600);
    }
    return given;
}

/// What a session was given comes back, a frame out of a load for a frame, wherever the replay's loads are
void TestRecording(const std::string& folder) {
    NN_TEST_CHECK(!InputRecording::IsWanted());
    const std::string file = folder + "/input.rec", live = folder + "/live", replayed = folder + "/replayed";
    const auto play = [](const std::string& out, bool isLive, int loadStart) {
        const std::string given = Play(isLive, loadStart);
        std::ofstream(out) << given;
        _exit(nn::test::g_Failures != 0);
    };
    ounce_test::g_Values[SET_INPUT_RECORD].pText = folder.c_str();
    NN_TEST_CHECK(RunInChild([&] { play(live, true, 50); }).HasExited(0));
    ounce_test::g_Values[SET_INPUT_RECORD].pText = "";
    const std::string text = ReadText(file);
    NN_TEST_CHECK(text.starts_with("# ounce input record 3 build=test") && text.find("\nr 0 800 600\n") != std::string::npos);
    ounce_test::g_Values[SET_INPUT_REPLAY].pText = file.c_str();
    NN_TEST_CHECK(RunInChild([&] { play(replayed, false, 120); }).HasExited(0));
    NN_TEST_CHECK(!ReadText(live).empty() && ReadText(live) == ReadText(replayed));
    // It goes on to its last line of any kind: the pad's is up to a second older
    std::ofstream(file) << "# ounce input record 3 build=x\n1 0 0 1 0 0 0 0 1 0\nc 30 0 5 6 0.5\nc 31 0 7 8\n";
    const ChildEnd end = RunInChild([] {
        InputRecording& recording = GetInputRecording();
        const auto live = [](int32_t* pX, int32_t* pY) {
            *pX = *pY = 99;
            return true;
        };
        for (int frame = 1; frame <= 32; ++frame) {
            g_Clock = frame;
            PadState pad;
            pad.buttons = 0x80;
            recording.PassPad(&pad);
            int32_t x, y;
            double sensitivity = 3;
            recording.PassMouse(&x, &y, &sensitivity, live);
            const bool isRight = frame < 30 ? x == 0 && y == 0 : frame == 30 ? x == 5 && y == 6 && sensitivity == 0.5 : frame == 31 ? x == 7 && y == 8 && sensitivity == 3 : x == 99;
            if (!isRight || pad.buttons != (frame <= 31 ? 1u : 0x80u)) _exit(1);
        }
        _exit(0);
    });
    NN_TEST_CHECK(end.HasExited(0) && end.HasSaid("(31 not in a load)") == false && end.HasSaid("replay over at read 32"));
    // (a format that this build does not know)
    std::ofstream(file) << "# ounce input record 4 build=x\n";
    NN_TEST_CHECK(RunInChild([&] { Play(false, 0); }).HasSaid("is format 4, this build reads up to 3"));
    ounce_test::g_Values[SET_INPUT_REPLAY].pText = "";
}

void TestMotors() {
    using namespace nn::hid;
    using namespace nn::hid::detail;
    const auto near = [](float a, float b) { return std::fabs(a - b) <= 1e-5f; };
    // What the game asks for: the low band the heavy motor's, the high one the light one's, each at its whole strength
    for (const float amplitude : {0.0f, 0.005f, 0.02f, 0.06f, 0.3f, 1.0f}) {
        for (const float low : {40.0f, 102.0f, 126.0f, 160.0f}) {
            for (const float high : {200.0f, 252.0f, 300.0f, 1250.0f}) {
                const MotorStrengths motors = ToMotors({amplitude, low, amplitude / 2, high});
                NN_TEST_CHECK(near(motors.heavy, GetMotorStrength(amplitude, low, 140, 400)) && near(motors.light, GetMotorStrength(amplitude / 2, high, 200, 700)));
            }
        }
    }
    NN_TEST_CHECK(near(GetMotorStrength(0.02f, 100, 140, 400), (0.02f + std::pow(0.02f, 0.35f)) / 2) && GetMotorStrength(1, 100, 140, 400) == 1);
    NN_TEST_CHECK(near(GetMotorStrength(1, 240, 140, 400), 0.75f) && near(GetMotorStrength(1, 5000, 140, 400), 0.3f));
    NN_TEST_CHECK(GetHeavyShare(40) == 1 && GetHeavyShare(160) == 1 && GetHeavyShare(200) == 0 && GetHeavyShare(1250) == 0 && GetHeavyShare(NAN) == 1);
    NN_TEST_CHECK(near(GetHeavyShare(std::sqrt(160.0f * 200.0f)), 0.5f));
    // Between them a band keeps its power
    for (float frequency = 160, last = 1; frequency <= 200; frequency += 0.5f) {
        const float share = GetHeavyShare(frequency), band = GetMotorStrength(0.3f, frequency, 140, 400);
        const MotorStrengths motors = ToMotors({0.3f, frequency, 0, 320});
        NN_TEST_CHECK(share <= last && near(motors.heavy * motors.heavy + motors.light * motors.light, band * band));
        last = share;
    }
}

/// A press that began and ended between two reads is down in one of them
void TestTaps(guest::ReturnAddress caller) {
    using namespace nn::hid;
    const auto read = [&] {
        usleep(3000);
        NpadFullKeyState state;
        GetNpadStates(&state, 1, 0, caller);
        return state.buttons;
    };
    constexpr uint64_t kA = ToBit(Button::A), kY = ToBit(Button::Y);
    read();
    g_Pressed['E'] = 1;
    NN_TEST_CHECK(read() == kA && read() == 0);
    // (held: one press)
    g_Pressed['E'] = 1, g_Held['E'] = true;
    NN_TEST_CHECK(read() == kA && read() == kA);
    Release();
    NN_TEST_CHECK(read() == 0);
    // The mouse's button, armed
    g_Pressed[kMouseLeft] = 1;
    NN_TEST_CHECK(read() == kY && read() == 0);
    // The click that brings the window back does not reach the game, held or tapped, nor does a key pressed before
    for (const bool isHeld : {true, false}) {
        g_IsInFront = false, g_Pressed['E'] = 1;
        NN_TEST_CHECK(read() == 0);
        g_IsInFront = true, g_Held[kMouseLeft] = isHeld, g_Pressed[kMouseLeft] = !isHeld;
        NN_TEST_CHECK(read() == 0);
        Release();
        NN_TEST_CHECK(read() == 0);
        g_Pressed[kMouseLeft] = 1;
        NN_TEST_CHECK(read() == kY && read() == 0);
    }
    // After a long time without a read it is no input any more
    g_Pressed['E'] = 1;
    usleep(1100000);
    NN_TEST_CHECK(read() == 0);
    // The side buttons
    GetControls().SetKey(HOS_SW_A, 1, 5), GetControls().SetKey(HOS_SW_B, 1, 6);
    g_Held[5] = true;
    NN_TEST_CHECK(read() == kA);
    g_Held[6] = true;
    NN_TEST_CHECK(read() == (kA | ToBit(Button::B)));
    Release();

    // - and =: as far as the setting goes, but not in a replay
    const auto tap = [&](int key, int times) {
        for (int i = 0; i < times; ++i) g_Pressed[key] = 1, read(), read();
        return ounce_test::g_Values[SET_MOUSE_SENSITIVITY].number.load();
    };
    constexpr int kMinus = 0xBD, kPlus = 0xBB;
    NN_TEST_CHECK(tap(kMinus, 20) == 0.05 && tap(kPlus, 40) == 20);
    std::ofstream("replay.rec") << "# ounce input record 3 build=x\n1 0 0 0 0 0 0 0 1000 0\n";
    NN_TEST_CHECK(RunInChild([&] {
        ounce_test::g_Values[SET_INPUT_REPLAY].pText = "replay.rec";
        _exit(tap(kMinus, 3) == 20 ? 0 : 1);
    }).HasExited(0));
    ounce_test::g_Values[SET_MOUSE_SENSITIVITY].number = 2.5;
    // The camera's sensitivity is the setting's without any read of the keyboard
    NN_TEST_CHECK(TakeCameraMotion().sensitivity == 2.5);
    ounce_test::g_Values[SET_MOUSE_SENSITIVITY].number = 1;
}

/// The mouse as the player's camera itself: a tenth of a degree a count, the pitch within its limits, the yaw wrapped
void TestMouseCamera() {
    using Owner = MouseCamera::Owner;
    using game::PlayerCamera;
    MouseCamera& mouse = GetMouseCamera();
    PlayerCamera camera;
    camera.pitchMin = -85, camera.pitchMax = 89, camera.pitch = 10, camera.yaw = 30;
    camera.state = PlayerCamera::State_TurnedByPlayer;
    const auto isNear = [](float a, float b) { return std::fabs(a - b) < 1e-3f; };
    const auto turn = [&](int x, int y) { g_MouseX += x, g_MouseY += y, mouse.Turn(camera); };
    char text[192];
    ounce_test::g_Values[SET_MOUSE_CAMERA].number = 1;

    // The stick's until a camera has run, and then the camera's, for which the motion stays
    NN_TEST_CHECK(mouse.GetOwner() == Owner::Stick && !mouse.WriteState(text, sizeof(text)));
    turn(10, 4);
    NN_TEST_CHECK(isNear(camera.yaw, 29) && isNear(camera.pitch, 10.4f));
    g_MouseX = 3;
    NN_TEST_CHECK(mouse.GetOwner() == Owner::Camera && g_MouseX == 3);
    NN_TEST_CHECK(mouse.WriteState(text, sizeof(text)) && std::string(text).starts_with("camera yaw 29.0000 pitch 10.4000 | sum "));
    turn(-3, 100000);
    NN_TEST_CHECK(isNear(camera.pitch, 89));
    turn(0, -100000);
    NN_TEST_CHECK(isNear(camera.pitch, -85));
    camera.yaw = -179.5f;
    turn(10, 0);
    NN_TEST_CHECK(isNear(camera.yaw, 179.5f));
    camera.pitch = 0;
    ounce_test::g_Values[SET_MOUSE_INVERT_Y].number = 1;
    turn(0, 10);
    NN_TEST_CHECK(isNear(camera.pitch, -1));
    ounce_test::g_Values[SET_MOUSE_INVERT_Y].number = 0;

    // An object without a camera's angles, and the setting off: nothing
    PlayerCamera other;
    g_MouseX = 50, mouse.Turn(other);
    NN_TEST_CHECK(g_MouseX == 50 && other.yaw == 0);
    g_MouseX = 0, camera.yaw = 0;
    ounce_test::g_Values[SET_MOUSE_CAMERA].number = 0;
    turn(10, 0);
    NN_TEST_CHECK(camera.yaw == 0 && g_MouseX == 10);
    ounce_test::g_Values[SET_MOUSE_CAMERA].number = 1;
    g_MouseX = 0, turn(0, 0);
    g_IsCaptured = false;
    NN_TEST_CHECK(mouse.GetOwner() == Owner::Nobody);
    g_IsCaptured = true;

    // No update for a while (the pause menu), and first person, where it updates in another state: the stick's, there at once
    usleep(200000);
    NN_TEST_CHECK(mouse.GetOwner() == Owner::Stick);
    turn(0, 0);
    NN_TEST_CHECK(mouse.GetOwner() == Owner::Camera);
    camera.state = {};
    turn(10, 0);
    NN_TEST_CHECK(camera.yaw == 0 && g_MouseX == 10 && mouse.GetOwner() == Owner::Stick);
    g_MouseX = 0, camera.state = PlayerCamera::State_Follows;
    turn(10, 0);
    NN_TEST_CHECK(isNear(camera.yaw, -1) && mouse.GetOwner() == Owner::Camera);
    ounce_test::g_Values[SET_MOUSE_CAMERA].number = 0;
}

void TestNpad() {
    using namespace nn::hid;
    constexpr guest::ReturnAddress kCaller{0x80001234};
    g_Held['E'] = g_Held['W'] = true;
    NpadFullKeyState states[3];
    NN_TEST_CHECK(GetNpadStates(states, 3, 0, kCaller) == 3 && states[0].buttons == 1 && states[2].buttons == 1 && states[0].attributes == 1);
    NN_TEST_CHECK(states[0].leftStick[1] == PadState::kMost && states[0].samplingNumber == states[2].samplingNumber + 2);
    NpadJoyDualState none;
    NN_TEST_CHECK(GetNpadStates(&none, 1, 1, kCaller) == 1 && none.attributes == 0 && none.buttons == 0);
    NN_TEST_CHECK(GetNpadStyleSet(0) == 1 && GetNpadStyleSet(0x20) == 0);
    g_IsInFront = false;   // (the keyboard is another window's)
    NN_TEST_CHECK(GetNpadStates(states, 1, 0, kCaller) == 1 && states[0].buttons == 0);
    g_IsInFront = true;
    Release();
    // The pad beside the keyboard: the larger deflection; Back and Start together are the menu's
    g_Held['D'] = true;
    g_PadInputs = uint64_t{1} << HOS_PAD_EAST, g_PadSticks = {{-1000, 2000, 0, 0}};
    usleep(3000);   // (it is read every 2 ms)
    GetNpadStates(states, 1, 0, kCaller);
    NN_TEST_CHECK(states[0].buttons == 1 && states[0].leftStick[0] == PadState::kMost && states[0].leftStick[1] == 2000);
    g_PadInputs = uint64_t{1} << HOS_PAD_BACK | uint64_t{1} << HOS_PAD_START;
    usleep(3000);
    GetNpadStates(states, 1, 0, kCaller);
    NN_TEST_CHECK(states[0].buttons == 0);
    g_PadInputs = 0, g_PadSticks = {};
    Release();
    TestTaps(kCaller);

    // Three sensors at least, as the game's motion path wants; at rest each reading is a new one
    SixAxisSensorHandle handles[2];
    NN_TEST_CHECK(GetSixAxisSensorHandles(handles, 2, 0, {1}) == 3 && handles[1].value == 0x101);
    SixAxisSensorState motion[4], next[4];
    NN_TEST_CHECK(GetSixAxisSensorStates(motion, 4, handles[0]) == 4 && GetSixAxisSensorStates(next, 4, handles[0]) == 4);
    NN_TEST_CHECK(motion[0].acceleration[2] == -1 && motion[0].direction[1][1] == 1 && motion[0].attributes == 1 && motion[0].deltaTimeNs == 5000000);
    NN_TEST_CHECK(next[0].samplingNumber == motion[0].samplingNumber + 1 && next[1].samplingNumber == motion[0].samplingNumber);

    VibrationDeviceHandle devices[2];
    VibrationDeviceInfo info;
    NN_TEST_CHECK(GetVibrationDeviceHandles(devices, 2, 0, {1}) == 2 && GetVibrationDeviceInfo(&info, devices[1]) == 0 && info.position == VibrationDeviceInfo::Position::Right);
    // (the stronger side of each motor)
    SendVibrationValue(devices[0], {0.5f, 120, 0.1f, 280});
    SendVibrationValue(devices[1], {0.1f, 120, 0.3f, 280});
    NN_TEST_CHECK(g_Heavy == detail::ToMotors({0.5f, 120, 0, 280}).heavy && g_Light == detail::ToMotors({0, 120, 0.3f, 280}).light);
    bool isPermitted = false;
    NN_TEST_CHECK(detail::IsVibrationPermitted(&isPermitted) == 0 && isPermitted);
}

}  // namespace

int main() {
    ounce_test::RegisterSettings();
    SetGameClock(&g_Clock);
    char folder[] = "/tmp/test_hid.XXXXXX";
    if (!mkdtemp(folder) || chdir(folder) != 0) return 1;   // (the options file is written there)
    TestControls();
    TestMouseStick();
    TestScript();
    TestRecording(folder);
    TestMotors();
    TestMouseCamera();
    TestNpad();
    std::filesystem::remove_all(folder);
    if (nn::test::g_Failures == 0) std::printf("test_hid: all passed\n");
    return nn::test::g_Failures != 0;
}
