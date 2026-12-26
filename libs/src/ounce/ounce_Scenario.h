#pragma once

#include <atomic>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "host/host_Mutex.h"
#include "ounce_PadState.h"

namespace ounce {

/// What libs makes and draws of the effects (CountVfx, in its order)
enum class VfxCount { SetsCreated, SetsDrawn, RendererDraws, Particles, Stripes, Computes };
inline constexpr int kVfxCounts = 6;

/// The counts since the start, of every effect and of those that a scenario asks for by the start of their names. Any thread
class VfxCounts {
public:
    struct Values {
        int64_t of[kVfxCounts]{};
    };
    /// Counts the effects whose names start so on their own from now on: their number, which is 1 or more; -1: there is no more room
    int Watch(std::string_view name);
    const char* GetName(int watched) const { return m_Watched[watched].name; }
    void Add(VfxCount count, int64_t amount, const char* pEffect);
    /// 0: of every effect
    Values Get(int watched) const;
    /// From now on the log has each effect's name when its first set is made
    void ListNames() { m_ListsNames.store(true, std::memory_order_relaxed); }

    static constexpr int kWatchedMost = 9;

private:
    struct Watched {
        char name[64];
        std::atomic<int64_t> counts[kVfxCounts];
    };
    void ListName(const char* pEffect);

    Watched m_Watched[kWatchedMost]{};
    std::atomic<int> m_WatchedCount{1};
    std::atomic<bool> m_ListsNames{false};
    host::Mutex m_NamesMutex;
    std::vector<std::string> m_Names;
};
VfxCounts& GetVfxCounts();

/// What the player does in a test run and what must hold afterwards (input.scenario=<file>; docs/testing.md "Drive a scene with a
/// scenario"). A command a line; '#' starts a comment. Times are in presents:
///
///   wait_until in_play [<n>]      until the player is in play (ounce_Player.h); with n: for n presents in a row
///   wait_until settled [<n>]      until the scene is settled (ounce_Scene.h: what streams in has come); with n: for n in a row
///   wait_until frozen <n>         until the world has stood still for n frames (ounce_WorldFreeze.h), so that what
///                                 still moves a share a frame has moved as often in every run; a failure when it stood still
///                                 longer already as the line starts
///   wait <n>                      n presents
///   press <button>[+<button>...] [<n>]   held for n presents (6), then let go for one
///   hold <button>[+...]           held until released
///   release <button>[+...] | all
///   stick L|R <x> <y> [<n>]       the stick at x, y (-1 to 1, y up); with n: for n presents, then back at rest; without: until the
///                                 next command for that stick
///   repeat <n> ... end            the lines between, n times (nested up to 8 deep)
///   mark                          the counts start again from 0
///   assert <count>[<effect>] <op> <n>   a count since the start or the last mark against n (op: > >= < <= == !=): sets_created,
///                                 sets_drawn, renderer_draws, particles, stripes, computes (a compute emitter queued for its
///                                 frame's dispatch); [<effect>] counts only the emitter sets whose name starts so
///   log <text>
///   effects                       from now on the log has each emitter set's name the first time that one is made
///   code game|ports               (test-only, a twin build) the frames from the next on run the game's bodies of the replaced
///                                 functions that debug.orig names, or libs' ports again (ounce_Twin.cpp)
///   anchor                        the shots' anchor (shots_from=scenario): the first that a run reaches counts
///   shot <name>                   a picture of the next present, compared with the golden runs' of that name
///   anything else                 a command of the game's patches (OoT: games/oot/patches/scenario.cpp), which take it on their
///                                 own thread and answer; the scenario waits for that, at most 600 presents
///
/// The buttons are InputScript's. The player's devices count for nothing meanwhile. The log says what ran: "scenario: line N at present
/// P: <command>", each assert, "scenario: FAIL line N: <why>", and at the end "scenario: done at present P: <a> asserts held, <f>
/// failed", which ounce test's verdict requires (ounce/builder/src/smoke.rs)
struct ScenarioScript {
    enum class Command { WaitUntil, Wait, Press, Hold, Release, Stick, Repeat, End, Mark, Assert, Log, Effects, Anchor, Shot, Code, Game };
    enum class Until { InPlay, Settled, Frozen };
    enum class Compare { More, AtLeast, Less, AtMost, Equal, Different };

    struct Step {
        Command command = Command::Log;
        int line = 0;
        std::string text;   ///< the line, without the space around it
        int64_t n = 0;      ///< presents, a repeat's count, an assert's value; 0: a stick that stays
        uint64_t buttons = 0;
        bool isRight = false;   ///< the stick
        float x = 0, y = 0;
        Until until{};
        VfxCount count{};
        int watched = 0;   ///< an assert's effect (VfxCounts::Get)
        Compare compare{};
        bool isGame = false;   ///< code game
        size_t other = 0;      ///< a repeat's end, an end's repeat
    };
    std::vector<Step> steps;

    /// How many lines are not understood; the log names each
    int Parse(std::string_view text, VfxCounts& counts);
};

/// A scenario that runs
class Scenario {
public:
    /// How the game stands at a present
    struct World {
        int64_t present;
        bool isInPlay, isSettled;
        int frozenFrames;   ///< -1: it moves
    };

    /// Each controller's read: the scenario's buttons and sticks. False: there is no scenario
    bool Read(PadState* pState);
    /// Each frame of the game: whether it runs the game's own bodies (code game|ports). So a frame never runs both
    void StartFrame();
    /// One of the game's commands starts so, whether or not its turn has come. (OoT's freeze early holds the clocks from the first
    /// frame on, which starts before the first read of a controller: the file is read here then)
    bool HasGameCommand(std::string_view start);
    /// The present at which it reached its end; -1: not yet, or there is none
    int64_t GetDonePresent() const { return m_DonePresent.load(std::memory_order_relaxed); }

    // The game's side of a command, on its own thread
    bool TakeGameCommand(char* pOut, size_t capacity);
    void AnswerGameCommand(bool isOk, const char* pAnswer);

    // A test's
    void Start(ScenarioScript script, VfxCounts& counts);
    /// The steps that end at this present, up to the next that waits
    void Advance(const World& world);
    void Apply(PadState* pState) const;
    int GetHeld() const { return m_Held; }
    int GetFailed() const { return m_Failed; }

private:
    using Step = ScenarioScript::Step;
    enum class Progress { Waits, Ends, Jumps };
    enum class GameCommand { None, Passed, Taken, Answered };
    struct Loop {
        int64_t left;
        bool isFirst = true;
    };

    void Load();
    void Enter(const Step& step, const World& world);
    Progress Run(const Step& step, const World& world);
    Progress RunWaitUntil(const Step& step, const World& world);
    Progress RunGame(const Step& step, const World& world);
    void RunAssert(const Step& step, const World& world);
    void Fail(const Step& step, const char* pFormat, ...) __attribute__((format(printf, 3, 4)));

    host::Mutex m_Mutex;
    enum class State { NotRead, None, Loaded };
    std::atomic<State> m_State{State::NotRead};
    ScenarioScript m_Script;
    VfxCounts* m_pCounts = nullptr;

    // Where it is
    size_t m_Next = 0;
    bool m_IsEntered = false;
    int64_t m_StepStart = 0, m_RunStart = -1;   ///< the step's first present, and the first of those in a row
    int64_t m_LastPresent = -1;
    std::atomic<bool> m_IsGameCodeAsked{false};
    std::vector<Loop> m_Loops;
    int m_Held = 0, m_Failed = 0;
    std::atomic<int64_t> m_DonePresent{-1};
    VfxCounts::Values m_Marked[VfxCounts::kWatchedMost]{};

    uint64_t m_HeldButtons = 0, m_PressedButtons = 0;
    float m_Sticks[4]{};

    std::atomic<GameCommand> m_GameCommand{GameCommand::None};
    std::string m_GameText, m_GameAnswer;
    bool m_IsGameOk = false;
};
Scenario& GetScenario();

}  // namespace ounce
