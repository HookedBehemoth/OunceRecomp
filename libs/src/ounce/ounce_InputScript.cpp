#include "ounce_InputScript.h"

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <iterator>

#include "host/host_Log.h"

namespace ounce {

namespace {

enum class Kind : uint8_t { Button, Stick, Yaw, Pitch };
/// Button: `index` its bit; Stick: the axis; `direction`: 1 or -1
constexpr struct {
    std::string_view name;
    Kind kind;
    int8_t index, direction;
} kNames[] = {{"A", Kind::Button, 0, 0},      {"B", Kind::Button, 1, 0},     {"X", Kind::Button, 2, 0},      {"Y", Kind::Button, 3, 0},
              {"LS", Kind::Button, 4, 0},     {"RS", Kind::Button, 5, 0},    {"L", Kind::Button, 6, 0},      {"R", Kind::Button, 7, 0},
              {"ZL", Kind::Button, 8, 0},     {"ZR", Kind::Button, 9, 0},    {"PLUS", Kind::Button, 10, 0},  {"MINUS", Kind::Button, 11, 0},
              {"LEFT", Kind::Button, 12, 0},  {"UP", Kind::Button, 13, 0},   {"RIGHT", Kind::Button, 14, 0}, {"DOWN", Kind::Button, 15, 0},
              {"LUP", Kind::Stick, 1, 1},     {"LDOWN", Kind::Stick, 1, -1}, {"LLEFT", Kind::Stick, 0, -1},  {"LRIGHT", Kind::Stick, 0, 1},
              {"RUP", Kind::Stick, 3, 1},     {"RDOWN", Kind::Stick, 3, -1}, {"RLEFT", Kind::Stick, 2, -1},  {"RRIGHT", Kind::Stick, 2, 1},
              {"GYL", Kind::Yaw, 0, 1},       {"GYR", Kind::Yaw, 0, -1},     {"GYU", Kind::Pitch, 0, 1},     {"GYD", Kind::Pitch, 0, -1}};

constexpr int64_t kDefaultHoldMs = 200;
constexpr std::string_view kSpace = " \t\r\n", kBetween = " \t\r\n,";
constexpr float kTurnRate = 0.5f;

/// The number at the text's start, taken off it
template <typename T>
bool TakeNumber(std::string_view& text, T* pOut) {
    const auto [pEnd, error] = std::from_chars(text.data(), text.data() + text.size(), *pOut);
    if (error != std::errc{}) return false;
    text.remove_prefix(static_cast<size_t>(pEnd - text.data()));
    return true;
}

}  // namespace

int InputScript::FindButton(std::string_view name) {
    for (const auto& known : kNames) {
        if (known.kind == Kind::Button && known.name == name) return known.index;
    }
    return -1;
}

int InputScript::Add(std::string_view text, int64_t baseMs, std::string* pProblem) {
    const std::string_view whole = text;
    std::vector<Press> presses;
    const auto skip = [&](std::string_view characters) { text.remove_prefix(std::min(text.find_first_not_of(characters), text.size())); };
    const auto take = [&](char character) {
        skip(kSpace);
        if (text.empty() || text.front() != character) return false;
        text.remove_prefix(1);
        skip(kSpace);
        return true;
    };
    const auto fail = [&](const char* pWhat) {
        if (pProblem) *pProblem = std::string(pWhat) + " at character " + std::to_string(whole.size() - text.size() + 1) + ", \"" + std::string(text.substr(0, 20)) + "\"";
        return -1;
    };
    for (skip(kBetween); !text.empty(); skip(kBetween)) {
        take('+');
        double seconds;
        if (const std::string_view at = text; !TakeNumber(text, &seconds) || !(seconds >= 0 && seconds < 1e9)) return text = at, fail("no time in seconds");
        if (!take(':')) return fail("no \":\" after the time");
        Press press;
        do {
            const std::string_view name = text.substr(0, text.find_first_of("+/, \t\r\n"));
            const auto* pKnown = std::ranges::find(kNames, name, [](const auto& known) { return known.name; });
            if (pKnown == std::end(kNames)) return fail("no button");
            switch (pKnown->kind) {
            case Kind::Button: press.buttons |= uint64_t{1} << pKnown->index; break;
            case Kind::Stick: press.sticks[pKnown->index] = pKnown->direction * PadState::kMost; break;
            case Kind::Yaw: press.yaw = pKnown->direction; break;
            case Kind::Pitch: press.pitch = pKnown->direction; break;
            }
            text.remove_prefix(name.size());
        } while (take('+'));
        int64_t holdMs = kDefaultHoldMs;
        if (take('/')) {
            take('+');
            if (const std::string_view at = text; !TakeNumber(text, &holdMs) || holdMs <= 0) return text = at, fail("no time to hold in ms");
            if (!text.empty() && kBetween.find(text.front()) == kBetween.npos) return fail("not a whole number of ms to hold");
        }
        press.startMs = baseMs + static_cast<int64_t>(seconds * 1000), press.endMs = press.startMs + holdMs;
        presses.push_back(press);
    }
    for (const Press& press : presses) m_EndMs = std::max(m_EndMs, press.endMs);
    m_Presses.insert(m_Presses.end(), presses.begin(), presses.end());
    return static_cast<int>(presses.size());
}

void InputScript::Drop(int64_t beforeMs) {
    std::erase_if(m_Presses, [&](const Press& press) { return press.endMs < beforeMs; });
}

void InputScript::Apply(int64_t ms, PadState* pState) const {
    for (const Press& press : m_Presses) {
        if (!press.IsHeld(ms)) continue;
        pState->buttons |= press.buttons;
        for (int i = 0; i < 4; ++i) {
            if (press.sticks[i] != 0) pState->sticks[i] = press.sticks[i];
        }
    }
}

bool InputScript::GetTurn(int64_t ms, Turn* pOut) const {
    bool isHeld = false;
    *pOut = {};
    for (const Press& press : m_Presses) {
        if ((press.yaw == 0 && press.pitch == 0) || !press.IsHeld(ms)) continue;
        if (press.yaw != 0) pOut->yaw = kTurnRate * press.yaw;
        if (press.pitch != 0) pOut->pitch = kTurnRate * press.pitch;
        isHeld = true;
    }
    return isHeld;
}

void LiveInput::Read(const char* pPath, int64_t nowNs, int64_t scriptMs, InputScript* pScript) {
    constexpr int64_t kEveryNs = 30000000;
    if (*pPath == 0 || nowNs < m_NextNs) return;
    m_NextNs = nowNs + kEveryNs;
    std::FILE* pFile = std::fopen(pPath, "rb");
    if (!pFile) return;
    std::string added;
    if (std::fseek(pFile, static_cast<long>(m_Offset), SEEK_SET) == 0) {
        char part[4096];
        for (size_t count; (count = std::fread(part, 1, sizeof(part), pFile)) > 0;) added.append(part, count);
    }
    std::fclose(pFile);
    // (a line without its end is still being written)
    for (size_t start = 0, end; (end = added.find('\n', start)) != std::string::npos; start = end + 1) {
        const std::string line = added.substr(start, end - start);
        m_Offset += static_cast<int64_t>(line.size()) + 1;
        pScript->Drop(scriptMs);
        std::string problem;
        const int count = pScript->Add(line, scriptMs, &problem);
        if (count < 0) host::Log("hid: live input at %.1f s: the line is not used: %s", static_cast<double>(scriptMs) / 1000, problem.c_str());
        else host::Log("hid: live input at %.1f s: %d presses (%s)", static_cast<double>(scriptMs) / 1000, count, line.c_str());
    }
}

}  // namespace ounce
