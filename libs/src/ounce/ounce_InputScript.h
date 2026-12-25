#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "ounce_PadState.h"

namespace ounce {

/// Timed presses for test runs, "<seconds>:<button>[+<button>...][/<ms held>],...": the buttons A B X Y L R ZL ZR PLUS MINUS LS
/// RS LEFT UP RIGHT DOWN, the sticks pushed to an edge LUP LDOWN LLEFT LRIGHT RUP RDOWN RLEFT RRIGHT, and a pad's gyroscope
/// turned about the up axis or tilted at half a turn a second GYL GYR GYU GYD; held 200 ms unless given. For example
/// "50:A,52:A,80:LUP/4000". Spaces and line breaks may stand between the parts, and also between two presses in place of the comma
class InputScript {
public:
    /// Adds the text's presses, their times counted from `baseMs`: how many. -1, and none added: a part of it is no press, and
    /// *pProblem says which
    int Add(std::string_view text, int64_t baseMs, std::string* pProblem = nullptr);
    bool IsEmpty() const { return m_Presses.empty(); }
    /// Of every press so far, the last one's end
    int64_t GetEndMs() const { return m_EndMs; }
    /// Forgets the presses that ended before
    void Drop(int64_t beforeMs);

    /// What is held at that time, over the state: a stick that is pushed is the script's
    void Apply(int64_t ms, PadState* pState) const;
    struct Turn {
        float yaw = 0, pitch = 0;   ///< turns a second
    };
    /// False: no gyroscope press is held
    bool GetTurn(int64_t ms, Turn* pOut) const;

    /// A button's bit by its name, -1: there is none
    static int FindButton(std::string_view name);

private:
    struct Press {
        int64_t startMs = 0, endMs = 0;
        uint64_t buttons = 0;
        int32_t sticks[4] = {};
        int8_t yaw = 0, pitch = 0;

        bool IsHeld(int64_t ms) const { return ms >= startMs && ms < endMs; }
    };

    std::vector<Press> m_Presses;
    int64_t m_EndMs = 0;
};

/// input.live=<file>: lines appended to that file while the game runs are presses in the script's syntax, their times counted
/// from when the line is read ("0:LUP/2000,2:A"), so that a test can steer the game by its screenshots
class LiveInput {
public:
    /// Adds the whole lines that are new, looking every 30 ms at most
    void Read(const char* pPath, int64_t nowNs, int64_t scriptMs, InputScript* pScript);

private:
    int64_t m_NextNs = 0;
    int64_t m_Offset = 0;
};

}  // namespace ounce
