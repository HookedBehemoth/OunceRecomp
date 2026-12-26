#include "ounce_Scenario.h"

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>

#include "host/host_File.h"
#include "host/host_Log.h"
#include "host/host_Settings.h"
#include "ounce/ounce_SettingKeys.h"
#include "ounce/ounce_WorldFreeze.h"
#include "ounce_Player.h"
#include "ounce_PresentNumber.h"
#include "ounce_Scene.h"
#include "vk_Renderer.h"

extern "C" {
volatile int hos_code_game;   // (ounce_Twin.cpp: this frame runs the game's bodies)
}

namespace ounce {

namespace {

constinit Scenario s_Scenario;
constinit VfxCounts s_Counts;

const char* GetCountName(VfxCount count) {
    static const char* const kNames[kVfxCounts] = {"sets_created", "sets_drawn", "renderer_draws", "particles", "stripes", "computes"};
    return kNames[static_cast<int>(count)];
}

bool Holds(int64_t value, ScenarioScript::Compare compare, int64_t wanted) {
    using Compare = ScenarioScript::Compare;
    switch (compare) {
        case Compare::More: return value > wanted;
        case Compare::AtLeast: return value >= wanted;
        case Compare::Less: return value < wanted;
        case Compare::AtMost: return value <= wanted;
        case Compare::Equal: return value == wanted;
        case Compare::Different: break;
    }
    return value != wanted;
}

}  // namespace

// ---- the counts ----

VfxCounts& GetVfxCounts() { return s_Counts; }

int VfxCounts::Watch(std::string_view name) {
    const int count = m_WatchedCount.load(std::memory_order_relaxed);
    for (int i = 1; i < count; ++i) {
        if (name == m_Watched[i].name) return i;
    }
    if (count == kWatchedMost || name.size() >= sizeof(Watched::name)) return -1;
    name.copy(m_Watched[count].name, name.size());
    m_WatchedCount.store(count + 1, std::memory_order_release);
    return count;
}
void VfxCounts::Add(VfxCount count, int64_t amount, const char* pEffect) {
    const int kind = static_cast<int>(count);
    m_Watched[0].counts[kind].fetch_add(amount, std::memory_order_relaxed);
    if (!pEffect) return;
    if (count == VfxCount::SetsCreated && m_ListsNames.load(std::memory_order_relaxed)) ListName(pEffect);
    const int watched = m_WatchedCount.load(std::memory_order_acquire);
    for (int i = 1; i < watched; ++i) {
        if (std::string_view(pEffect).starts_with(m_Watched[i].name)) m_Watched[i].counts[kind].fetch_add(amount, std::memory_order_relaxed);
    }
}
VfxCounts::Values VfxCounts::Get(int watched) const {
    Values values;
    for (int i = 0; i < kVfxCounts; ++i) values.of[i] = m_Watched[watched].counts[i].load(std::memory_order_relaxed);
    return values;
}
void VfxCounts::ListName(const char* pEffect) {
    const host::ScopedLock lock(m_NamesMutex);
    if (std::ranges::find(m_Names, pEffect) != m_Names.end()) return;
    m_Names.emplace_back(pEffect);
    host::Log("scenario: effect %s made at present %lld", pEffect, static_cast<long long>(GetPresentNumber()));
}

// ---- the game's commands: one at a time ----

bool Scenario::TakeGameCommand(char* pOut, size_t capacity) {
    GameCommand passed = GameCommand::Passed;
    if (m_GameCommand.load(std::memory_order_relaxed) != passed) return false;
    if (!m_GameCommand.compare_exchange_strong(passed, GameCommand::Taken, std::memory_order_acquire)) return false;
    std::snprintf(pOut, capacity, "%s", m_GameText.c_str());
    return true;
}
/// (an answer that nobody waits for any more is dropped)
void Scenario::AnswerGameCommand(bool isOk, const char* pAnswer) {
    const host::ScopedLock lock(m_Mutex);
    if (m_GameCommand.load(std::memory_order_relaxed) != GameCommand::Taken) return;
    m_IsGameOk = isOk, m_GameAnswer = pAnswer;
    m_GameCommand.store(GameCommand::Answered, std::memory_order_relaxed);
}

// ---- the script ----

Scenario& GetScenario() { return s_Scenario; }

void Scenario::Start(ScenarioScript script, VfxCounts& counts) {
    m_Script = std::move(script);
    m_pCounts = &counts;
    m_State.store(m_Script.steps.empty() ? State::None : State::Loaded, std::memory_order_release);   // (without a command the devices are the player's)
}
/// input.scenario's file, once; with the mutex held
void Scenario::Load() {
    if (m_State.load(std::memory_order_relaxed) != State::NotRead) return;
    const char* pPath = host::GetSettings().Get(setting::INPUT_SCENARIO);
    if (*pPath == 0) {
        m_State.store(State::None, std::memory_order_release);
        return;
    }
    host::Result<host::File> file = host::File::Open(pPath, host::OpenMode::Read);
    std::string text(file ? static_cast<size_t>(std::max<int64_t>(file->GetSize(), 0)) : 0, 0);
    if (!file || file->ReadAt(std::as_writable_bytes(std::span(text)), 0) != static_cast<int64_t>(text.size())) host::Fatal("scenario: input.scenario=%s cannot be read", pPath);
    ScenarioScript script;
    if (const int bad = script.Parse(text, s_Counts); bad != 0) host::Fatal("scenario: %s: %d lines not understood (the log names them)", pPath, bad);
    host::Log("scenario: %s: %zu commands", pPath, script.steps.size());
    Start(std::move(script), s_Counts);
}

bool Scenario::HasGameCommand(std::string_view start) {
    if (m_State.load(std::memory_order_acquire) == State::NotRead) {
        const host::ScopedLock lock(m_Mutex);
        Load();
    }
    return std::ranges::any_of(m_Script.steps, [&](const Step& step) { return step.command == ScenarioScript::Command::Game && step.text.starts_with(start); });
}

void Scenario::Fail(const Step& step, const char* pFormat, ...) {
    char why[512];
    va_list arguments;
    va_start(arguments, pFormat);
    std::vsnprintf(why, sizeof(why), pFormat, arguments);
    va_end(arguments);
    ++m_Failed;
    host::Log("scenario: FAIL line %d: %s", step.line, why);
}

void Scenario::Enter(const Step& step, const World& world) {
    using Command = ScenarioScript::Command;
    m_IsEntered = true, m_StepStart = world.present, m_RunStart = -1;
    const bool isFirstRound = std::ranges::all_of(m_Loops, &Loop::isFirst);   // (the later ones are not logged line by line)
    if (step.command != Command::End && step.command != Command::Assert && isFirstRound) {
        host::Log("scenario: line %d at present %lld: %s", step.line, static_cast<long long>(world.present), step.text.c_str());
    }
    if (step.command == Command::Game) {
        m_GameText = step.text;
        m_GameCommand.store(GameCommand::Passed, std::memory_order_release);
    }
}

Scenario::Progress Scenario::RunWaitUntil(const Step& step, const World& world) {
    const int64_t present = world.present;
    if (step.until == ScenarioScript::Until::Frozen) {
        if (world.frozenFrames < step.n) return Progress::Waits;
        if (present == m_StepStart && world.frozenFrames > step.n) Fail(step, "the world stood still for %d frames already, past %lld", world.frozenFrames, static_cast<long long>(step.n));
        host::Log("scenario: line %d: frozen for %d frames at present %lld", step.line, world.frozenFrames, static_cast<long long>(present));
        return Progress::Ends;
    }
    if (!(step.until == ScenarioScript::Until::Settled ? world.isSettled : world.isInPlay)) {
        m_RunStart = -1;
        return Progress::Waits;
    }
    if (m_RunStart < 0) m_RunStart = present;
    return present - m_RunStart + 1 < step.n ? Progress::Waits : Progress::Ends;
}

Scenario::Progress Scenario::RunGame(const Step& step, const World& world) {
    constexpr int kLongest = 600;
    const GameCommand state = m_GameCommand.load(std::memory_order_acquire);
    if (state == GameCommand::Answered) {
        if (m_IsGameOk) host::Log("scenario: line %d: %s", step.line, m_GameAnswer.c_str());
        else Fail(step, "%s: %s", step.text.c_str(), m_GameAnswer.c_str());
    } else {
        if (world.present - m_StepStart < kLongest) return Progress::Waits;
        GameCommand passed = GameCommand::Passed;
        if (m_GameCommand.compare_exchange_strong(passed, GameCommand::None)) Fail(step, "%s: no part of the game took it in %d presents", step.text.c_str(), kLongest);
        else if (state == GameCommand::Taken) Fail(step, "%s: the game took it but did not answer in %d presents", step.text.c_str(), kLongest);
        else return Progress::Waits;   // (taken just now: the answer comes)
    }
    m_GameCommand.store(GameCommand::None, std::memory_order_relaxed);
    return Progress::Ends;
}

void Scenario::RunAssert(const Step& step, const World& world) {
    static const char* const kCompares[] = {">", ">=", "<", "<=", "==", "!="};
    const int kind = static_cast<int>(step.count);
    const auto value = static_cast<long long>(m_pCounts->Get(step.watched).of[kind] - m_Marked[step.watched].of[kind]), wanted = static_cast<long long>(step.n);
    const std::string what = std::string(GetCountName(step.count)) + (step.watched == 0 ? "" : std::string("[") + m_pCounts->GetName(step.watched) + "]");
    const char* pCompare = kCompares[static_cast<int>(step.compare)];
    if (Holds(value, step.compare, wanted)) {
        ++m_Held;
        host::Log("scenario: assert line %d held at present %lld: %s = %lld %s %lld", step.line, static_cast<long long>(world.present), what.c_str(), value, pCompare, wanted);
    } else {
        Fail(step, "%s = %lld, wanted %s %lld (present %lld)", what.c_str(), value, pCompare, wanted, static_cast<long long>(world.present));
    }
}

Scenario::Progress Scenario::Run(const Step& step, const World& world) {
    using Command = ScenarioScript::Command;
    const int64_t passed = world.present - m_StepStart;
    switch (step.command) {
        case Command::WaitUntil: return RunWaitUntil(step, world);
        case Command::Wait: return passed < step.n ? Progress::Waits : Progress::Ends;
        case Command::Press:
            m_PressedButtons = passed < step.n ? step.buttons : 0;
            return passed <= step.n ? Progress::Waits : Progress::Ends;   // (let go for a present)
        case Command::Hold: m_HeldButtons |= step.buttons; break;
        case Command::Release:
            m_HeldButtons &= ~step.buttons;
            if (step.buttons == ~uint64_t{0}) std::ranges::fill(m_Sticks, 0.0f);
            break;
        case Command::Stick: {
            const bool isOver = step.n != 0 && passed >= step.n;
            const int axis = step.isRight ? 2 : 0;
            m_Sticks[axis] = isOver ? 0 : step.x, m_Sticks[axis + 1] = isOver ? 0 : step.y;
            return step.n != 0 && !isOver ? Progress::Waits : Progress::Ends;
        }
        case Command::Repeat: m_Loops.push_back({step.n}); break;
        case Command::End:
            if (--m_Loops.back().left > 0) {
                m_Loops.back().isFirst = false;
                return Progress::Jumps;
            }
            m_Loops.pop_back();
            break;
        case Command::Mark:
            for (int i = 0; i < VfxCounts::kWatchedMost; ++i) m_Marked[i] = m_pCounts->Get(i);
            break;
        case Command::Assert: RunAssert(step, world); break;
        case Command::Log: break;
        case Command::Effects: m_pCounts->ListNames(); break;
        case Command::Anchor:
            if (GetShotsFrom() == ShotsFrom::Scenario) SetShotsAnchor(world.present);
            break;
        case Command::Shot: vk::TakeShot(step.text.substr(step.text.find_last_of(" \t") + 1)); break;
        case Command::Code: m_IsGameCodeAsked.store(step.isGame, std::memory_order_relaxed); break;
        case Command::Game: return RunGame(step, world);
    }
    return Progress::Ends;
}

void Scenario::StartFrame() {
    const bool isAsked = m_IsGameCodeAsked.load(std::memory_order_relaxed);
    if (isAsked != (hos_code_game != 0)) {
        host::Log("code: %s from the frame of present %lld", isAsked ? "the game's bodies" : "libs' ports", static_cast<long long>(GetPresentNumber() + 1));
    }
    hos_code_game = isAsked;
}

void Scenario::Advance(const World& world) {
    if (world.present == m_LastPresent || GetDonePresent() >= 0) return;
    m_LastPresent = world.present;
    while (m_Next < m_Script.steps.size()) {
        const Step& step = m_Script.steps[m_Next];
        if (!m_IsEntered) Enter(step, world);
        const Progress progress = Run(step, world);
        if (progress == Progress::Waits) return;
        m_Next = progress == Progress::Jumps ? step.other + 1 : m_Next + 1;
        m_IsEntered = false;
    }
    m_DonePresent.store(world.present, std::memory_order_relaxed);
    host::Log("scenario: done at present %lld: %d asserts held, %d failed", static_cast<long long>(world.present), m_Held, m_Failed);
}

void Scenario::Apply(PadState* pState) const {
    pState->buttons |= m_HeldButtons | m_PressedButtons;
    for (int i = 0; i < 4; i += 2) {
        if (m_Sticks[i] == 0 && m_Sticks[i + 1] == 0) continue;
        pState->sticks[i] = static_cast<int32_t>(m_Sticks[i] * PadState::kMost), pState->sticks[i + 1] = static_cast<int32_t>(m_Sticks[i + 1] * PadState::kMost);
    }
}

bool Scenario::Read(PadState* pState) {
    if (m_State.load(std::memory_order_acquire) == State::None) return false;
    const host::ScopedLock lock(m_Mutex);
    Load();
    if (m_State.load(std::memory_order_relaxed) == State::None) return false;
    const int64_t present = GetPresentNumber();
    Advance({.present = present, .isInPlay = GetPlayer().IsInPlay(present), .isSettled = GetScene().IsSettled(), .frozenFrames = GetWorldFreeze().GetFrames()});
    Apply(pState);
    return true;
}

}  // namespace ounce

// (games/oot/patches/scenario.cpp)
extern "C" {
int hos_scenario_take(char* pOut, size_t capacity) { return ounce::GetScenario().TakeGameCommand(pOut, capacity); }
void hos_scenario_answer(int ok, const char* pFormat, ...) {
    char answer[512];
    va_list arguments;
    va_start(arguments, pFormat);
    std::vsnprintf(answer, sizeof(answer), pFormat, arguments);
    va_end(arguments);
    ounce::GetScenario().AnswerGameCommand(ok != 0, answer);
}
}
