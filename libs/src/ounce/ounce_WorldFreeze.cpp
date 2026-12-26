#include "ounce/ounce_WorldFreeze.h"

#include <cstdio>

#include "hos.h"
#include "host/host_Log.h"
#include "ounce/ounce_FrameTime.h"
#include "ounce/ounce_SettingKeys.h"
#include "ounce_PresentNumber.h"
#include "ounce_Scenario.h"

namespace ounce {

namespace {

constinit WorldFreeze s_WorldFreeze;

struct Averages {
    f32 values[2];
};
Averages ReadAverages() {
    Averages averages{{1.0f, 1.0f}};
    const char* const pText = host::GetSettings().Get(setting::DBG_FREEZE_EXPOSURE);
    if (*pText != 0 && std::sscanf(pText, "%f,%f", &averages.values[0], &averages.values[1]) != 2) hos_fatal(nullptr, "debug.freeze_exposure %s: <A>,<B> wanted", pText);
    return averages;
}

}  // namespace

void WorldFreeze::Ask(bool isFrozen) {
    m_Early.store(Early::None);
    m_IsAsked.store(isFrozen);
}

void WorldFreeze::AskEarly(int updates, bool isFirstInPlay) {
    m_EarlyUpdates = updates;
    m_UpdatesLeft = isFirstInPlay ? updates - 1 : updates;
    m_IsEarlyTaken.store(true);
    m_Early.store(isFirstInPlay ? Early::CountsUpdates : Early::WaitsForPlay);
}

bool WorldFreeze::OnPlayerUpdate(bool isInPlay) {
    const bool isFirst = isInPlay && !m_WasInPlay;
    m_WasInPlay = isInPlay;
    const Early early = m_Early.load();
    bool isStarted = false;
    if (early == Early::WaitsForPlay && isFirst) {
        m_UpdatesLeft = m_EarlyUpdates;
        m_Early.store(Early::CountsUpdates);
        isStarted = true;
    } else if (early != Early::None && !isInPlay) {
        m_Early.store(Early::WaitsForPlay);   // (a load or an event between: from its end again)
    }
    if (m_Early.load() == Early::CountsUpdates && m_UpdatesLeft-- <= kClockFrames) {
        // The last of them in frames: an update that a frame leaves out or makes twice would give the clocks one more or less
        m_EarlyFrames.store(kClockFrames);
        m_Early.store(Early::CountsFrames);
    }
    return isStarted;
}

// (from the run's start: a scenario that has the command, whether or not its turn has come)
bool WorldFreeze::IsPending() const { return m_Early.load() != Early::None || (!m_IsEarlyTaken.load() && GetScenario().HasGameCommand("freeze early")); }

void WorldFreeze::StartFrame() {
    GetScenario().StartFrame();
    if (m_Early.load() == Early::CountsFrames && m_EarlyFrames.fetch_sub(1) <= 0) {
        Ask(true);
        m_ResetIn = kResetFrames;
        host::Log("scenario: freeze early: from this frame on (present %lld)", static_cast<long long>(GetPresentNumber() + 1));
    }
    const bool isFrozen = m_IsAsked.load();
    m_IsFrozen.store(isFrozen);
    m_Frames.store(isFrozen ? m_Frames.load() + 1 : 0);
    if (!isFrozen) {
        m_ResetIn = 0;
    } else if (m_ResetIn > 0 && --m_ResetIn == 0) {
        m_IsResetAsked.store(true);
    }
    const bool isPending = IsPending();
    m_HoldsWorld.store(isFrozen || isPending);
    m_HoldsClocks.store(!isFrozen && isPending && m_Early.load() != Early::CountsFrames);
}

f32 WorldFreeze::Step(f32 base, f32 quotient) const { return IsFrozen() ? 0.0f : GetFrameTime().Step(base, quotient); }

f32 WorldFreeze::GetAverage(int which, f32 average) {
    if (!HoldsWorld()) return average;
    static const Averages s_Held = ReadAverages();
    const f32 held = s_Held.values[which];
    if (IsFrozen() && !m_IsAverageLogged[which].exchange(true)) {
        host::Log("freeze: the eye adaptation's average %c is held at %g (the game's now: %g)", 'A' + which, static_cast<double>(held), static_cast<double>(average));
    }
    return held;
}

WorldFreeze& GetWorldFreeze() { return s_WorldFreeze; }

}  // namespace ounce
