#include "ounce_Controls.h"

#include <cstdlib>
#include <cstring>

#include "host/host_Log.h"
#include "host/host_Settings.h"
#include "host/media/host_Window.h"
#include "host/os.h"
#include "ounce/ounce_Settings.h"

namespace ounce {

namespace {

static_assert(SET_PAD_DOWN - SET_PAD_A + 1 == Controls::kButtonCount && SET_KEY_CAM_RIGHT - SET_KEY_A + 1 == Controls::kKeyCount, "a setting for each control");

constexpr int kDefaultInput = -2;   // (the setting's)
using host::media::Key;
constexpr Key kNoKey{};

constexpr PadInput kPadDefaults[Controls::kButtonCount] = {
    PadInput::East, PadInput::South, PadInput::North, PadInput::West, PadInput::LeftStick, PadInput::RightStick, PadInput::LeftShoulder, PadInput::RightShoulder,
    PadInput::LeftTrigger, PadInput::RightTrigger, PadInput::Start, PadInput::Back, PadInput::Left, PadInput::Up, PadInput::Right, PadInput::Down};
// (the keys of totk-pc-recomp's docs/controls.md, github.com/valentderah/totk-pc-recomp, MIT; plus Enter for Plus, the mouse's
// left button for Y, attack, and its right one for ZL, shield and lock-on)
constexpr Key ToKey(char letterOrDigit) { return static_cast<Key>(letterOrDigit); }
constexpr Key kKeyDefaults[Controls::kKeyCount][2] = {
    {ToKey('E')}, {Key::Shift}, {Key::Space}, {Key::MouseLeft}, {Key::Control}, {ToKey('C')}, {ToKey('Q')}, {ToKey('R')},
    {ToKey('Z'), Key::MouseRight}, {ToKey('X'), ToKey('F')}, {Key::Tab, Key::Return}, {ToKey('M')},
    {ToKey('1')}, {ToKey('2')}, {ToKey('3')}, {ToKey('4')},
    {ToKey('W')}, {ToKey('S')}, {ToKey('A')}, {ToKey('D')},
    {Key::Up, ToKey('I')}, {Key::Down, ToKey('K')}, {Key::Left, ToKey('J')}, {Key::Right, ToKey('L')}};

/// The mouse's buttons among the keys: left, right, middle, 4, 5
constexpr Key kMouseButtons[5] = {Key::MouseLeft, Key::MouseRight, Key::MouseMiddle, Key::Mouse4, Key::Mouse5};
int FindMouseButton(Key key) {
    for (int i = 0; i < 5; ++i) {
        if (kMouseButtons[i] == key) return i;
    }
    return -1;
}

int ParseKey(const char* pText) {
    const int key = std::atoi(pText);
    return key > 0 && key < 256 ? key : 0;
}

constinit Controls s_Controls;

}  // namespace

Controls& GetControls() { return s_Controls; }
bool IsHeld(host::media::Key key) { return hos_key_down(static_cast<int>(key)) != 0; }

void Controls::SetDefaults() {
    for (int i = 0; i < kButtonCount; ++i) m_PadInputs[i] = kPadDefaults[i];
    for (int i = 0; i < kKeyCount; ++i) m_Keys[i][0] = static_cast<int32_t>(kKeyDefaults[i][0]), m_Keys[i][1] = static_cast<int32_t>(kKeyDefaults[i][1]);
}

void Controls::Load() {
    m_Loaded.Run([this] {
        SetDefaults();
        const host::Settings& settings = host::GetSettings();
        int count = 0;
        for (int i = 0; i < kButtonCount; ++i) {
            const int input = static_cast<int>(settings.Read(SET_PAD_A + i));
            if (input == kDefaultInput) continue;
            m_PadInputs[i] = input >= 0 && input < kPadInputCount ? static_cast<PadInput>(input) : PadInput::None;
            ++count;
        }
        for (int i = 0; i < kKeyCount; ++i) {
            const char* pKeys = settings.ReadText(SET_KEY_A + i);
            if (*pKeys == 0) continue;
            const char* pComma = std::strchr(pKeys, ',');
            m_Keys[i][0] = ParseKey(pKeys), m_Keys[i][1] = pComma ? ParseKey(pComma + 1) : 0;
            ++count;
        }
        if (count != 0) host::Log("hid: %d controls from the options file", count);
    });
}

PadInput Controls::GetPadInput(Button button) {
    Load();
    return m_PadInputs[static_cast<int>(button)];
}
int Controls::GetKey(Control control, int slot) {
    Load();
    return m_Keys[static_cast<int>(control)][slot];
}

void Controls::SetPadInput(Button button, PadInput input) {
    Load();
    std::atomic<PadInput>& own = m_PadInputs[static_cast<int>(button)];
    const PadInput old = own;
    for (std::atomic<PadInput>& other : m_PadInputs) {
        if (input != PadInput::None && &other != &own && other == input) other = old;
    }
    own = input;
}
void Controls::SetKey(Control control, int slot, int key) {
    Load();
    for (auto& keys : m_Keys) {
        for (std::atomic<int32_t>& other : keys) {
            if (key != 0 && other == key) other = 0;
        }
    }
    m_Keys[static_cast<int>(control)][slot] = key;
}
void Controls::Reset() {
    Load();
    SetDefaults();
}

uint64_t Controls::MapPad(uint64_t inputs) {
    Load();
    uint64_t buttons = 0;
    for (int i = 0; i < kButtonCount; ++i) {
        const PadInput input = m_PadInputs[i];
        if (input != PadInput::None && (inputs & ToBit(input)) != 0) buttons |= uint64_t{1} << i;
    }
    return buttons;
}

void Controls::TakePresses(bool isUsed) {
    host::media::GetWindow().TakePresses(m_IsPressed);
    if (isUsed) return;
    std::memset(m_IsPressed, 0, sizeof(m_IsPressed));
    ArmMouse(false);
}

void Controls::ArmMouse(bool isCaptured) {
    for (int i = 0; i < 5; ++i) m_IsMouseArmed[i] = isCaptured && (m_IsMouseArmed[i] || !IsKeyDown(kMouseButtons[i]));
}

bool Controls::IsDown(Control control, bool withMouse) {
    for (int slot = 0; slot < 2; ++slot) {
        const Key key = static_cast<Key>(GetKey(control, slot));
        if (key == kNoKey) continue;
        const int mouse = FindMouseButton(key);
        if (mouse >= 0 && !(withMouse && m_IsMouseArmed[mouse])) continue;
        if (IsKeyDown(key) && !(key == Key::Return && IsHeld(Key::Alt))) return true;
    }
    return false;
}

}  // namespace ounce
