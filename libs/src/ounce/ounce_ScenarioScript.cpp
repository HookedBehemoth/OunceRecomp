#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <iterator>

#include "host/host_Log.h"
#include "ounce_InputScript.h"
#include "ounce_Scenario.h"

namespace ounce {

namespace {

using Step = ScenarioScript::Step;
using Command = ScenarioScript::Command;

constexpr std::string_view kSpace = " \t\r\n";
constexpr size_t kLoopsMost = 8;

std::string_view Trim(std::string_view text) {
    const size_t start = text.find_first_not_of(kSpace);
    return start == text.npos ? std::string_view{} : text.substr(start, text.find_last_not_of(kSpace) - start + 1);
}
std::vector<std::string_view> Split(std::string_view text) {
    std::vector<std::string_view> words;
    while (!(text = Trim(text)).empty()) {
        const size_t length = std::min(text.find_first_of(kSpace), text.size());
        words.push_back(text.substr(0, length));
        text.remove_prefix(length);
    }
    return words;
}

bool ReadNumber(std::string_view text, int64_t least, int64_t* pOut) {
    const auto [pEnd, error] = std::from_chars(text.data(), text.data() + text.size(), *pOut);
    return error == std::errc() && pEnd == text.data() + text.size() && *pOut >= least;
}
/// -1 to 1
bool ReadAxis(std::string_view text, float* pOut) {
    const std::string copy(text);
    char* pEnd;
    *pOut = std::strtof(copy.c_str(), &pEnd);
    return !copy.empty() && *pEnd == 0 && *pOut >= -1 && *pOut <= 1;
}
bool ReadButtons(std::string_view text, uint64_t* pOut) {
    *pOut = 0;
    while (true) {
        const size_t length = std::min(text.find('+'), text.size());
        const int button = InputScript::FindButton(text.substr(0, length));
        if (button < 0) return false;
        *pOut |= uint64_t{1} << button;
        if (length == text.size()) return true;
        text.remove_prefix(length + 1);
    }
}
/// The place of a word in a list; -1: it is not there
template <size_t N>
int Find(const std::string_view (&words)[N], std::string_view word) {
    const auto* const pFound = std::ranges::find(words, word);
    return pFound == std::end(words) ? -1 : static_cast<int>(pFound - words);
}

/// <count>[<effect>] <op> <n>
bool ReadAssert(std::string_view what, std::string_view compare, std::string_view value, VfxCounts& counts, Step* pOut) {
    constexpr std::string_view kCounts[] = {"sets_created", "sets_drawn", "renderer_draws", "particles", "stripes", "computes"};
    static_assert(std::size(kCounts) == kVfxCounts);
    constexpr std::string_view kCompares[] = {">", ">=", "<", "<=", "==", "!="};
    const size_t bracket = what.find('[');
    const int count = Find(kCounts, what.substr(0, bracket)), op = Find(kCompares, compare);
    if (count < 0 || op < 0 || !ReadNumber(value, INT64_MIN, &pOut->n)) return false;
    pOut->count = static_cast<VfxCount>(count), pOut->compare = static_cast<ScenarioScript::Compare>(op);
    if (bracket == what.npos) return true;
    const std::string_view effect = what.substr(bracket + 1);
    if (effect.size() < 2 || effect.find(']') != effect.size() - 1) return false;
    pOut->watched = counts.Watch(effect.substr(0, effect.size() - 1));
    return pOut->watched > 0;
}

/// A line's words into its step, whose text is set; false: it is not understood
bool ReadStep(const std::vector<std::string_view>& words, VfxCounts& counts, Step* pOut) {
    constexpr std::string_view kCommands[] = {"wait_until", "wait", "press", "hold", "release", "stick", "repeat", "end",
                                              "mark", "assert", "log", "effects", "anchor", "shot", "code"};
    constexpr std::string_view kUntil[] = {"in_play", "settled", "frozen"};
    const int found = Find(kCommands, words[0]);
    const size_t count = words.size() - 1;
    const auto get = [&](size_t i) { return i <= count ? words[i] : std::string_view{}; };
    pOut->command = found < 0 ? Command::Game : static_cast<Command>(found);
    switch (pOut->command) {
        case Command::WaitUntil: {
            const int until = Find(kUntil, get(1));
            pOut->until = static_cast<ScenarioScript::Until>(until), pOut->n = 1;
            if (until < 0 || count > 2 || (count < 2 && pOut->until == ScenarioScript::Until::Frozen)) return false;
            return count < 2 || ReadNumber(get(2), 1, &pOut->n);
        }
        case Command::Wait: return count == 1 && ReadNumber(get(1), 0, &pOut->n);
        case Command::Press: pOut->n = 6; return count >= 1 && count <= 2 && ReadButtons(get(1), &pOut->buttons) && (count < 2 || ReadNumber(get(2), 1, &pOut->n));
        case Command::Hold: return count == 1 && ReadButtons(get(1), &pOut->buttons);
        case Command::Release:
            if (count == 1 && get(1) == "all") {
                pOut->buttons = ~uint64_t{0};
                return true;
            }
            return count == 1 && ReadButtons(get(1), &pOut->buttons);
        case Command::Stick:
            pOut->isRight = get(1) == "R";
            return count >= 3 && count <= 4 && (pOut->isRight || get(1) == "L") && ReadAxis(get(2), &pOut->x) && ReadAxis(get(3), &pOut->y) && (count < 4 || ReadNumber(get(4), 1, &pOut->n));
        case Command::Repeat: return count == 1 && ReadNumber(get(1), 1, &pOut->n);
        case Command::Assert: return count == 3 && ReadAssert(get(1), get(2), get(3), counts, pOut);
        case Command::Code: pOut->isGame = get(1) == "game"; return count == 1 && (pOut->isGame || get(1) == "ports");
        case Command::End:
        case Command::Mark:
        case Command::Effects:
        case Command::Anchor: return count == 0;
        case Command::Shot: {
            constexpr std::string_view kLetters = "abcdefghijklmnopqrstuvwxyz0123456789_";
            return count == 1 && get(1).find_first_not_of(kLetters) == std::string_view::npos;
        }
        case Command::Log:
        case Command::Game: break;
    }
    return true;
}

}  // namespace

int ScenarioScript::Parse(std::string_view text, VfxCounts& counts) {
    int bad = 0, line = 0;
    std::vector<size_t> open;
    while (!text.empty()) {
        const size_t length = std::min(text.find('\n'), text.size());
        const std::string_view all = text.substr(0, length);
        text.remove_prefix(std::min(length + 1, text.size()));
        ++line;
        const std::string_view command = Trim(all.substr(0, all.find('#')));
        if (command.empty()) continue;
        Step step;
        step.line = line, step.text = command;
        bool isGood = ReadStep(Split(command), counts, &step);
        if (isGood && step.command == Command::Repeat) {
            isGood = open.size() < kLoopsMost;
            if (isGood) open.push_back(steps.size());
        } else if (isGood && step.command == Command::End) {
            isGood = !open.empty();
            if (isGood) {
                step.other = open.back();
                steps[open.back()].other = steps.size();
                open.pop_back();
            }
        }
        if (!isGood) {
            host::Log("scenario: line %d: what is \"%s\"? (libs/src/ounce/ounce_Scenario.h lists the commands)", line, step.text.c_str());
            ++bad;
            continue;
        }
        steps.push_back(std::move(step));
    }
    for (const size_t start : open) host::Log("scenario: line %d: the repeat has no end", steps[start].line);
    return bad + static_cast<int>(open.size());
}

}  // namespace ounce
