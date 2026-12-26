// The window's turns (hos_window.h, which nn::gfx::Window calls): a frame waits for its texture, and what runs at each
// present. On the console the acquire blocks while every texture waits for the display
#include <algorithm>
#include <atomic>

#include "agl/agl_DynamicTexturePlaces.h"
#include "game_hooks.h"
#include "guest/guest_CallCounts.h"
#include "hos.h"
#include "hos_window.h"
#include "host/host_Clock.h"
#include "host/host_Log.h"
#include "host/media/host_Window.h"
#include "nn/vi/vi_Display.h"
#include "ounce/ounce_Diagnostics.h"
#include "ounce/ounce_FrameTime.h"
#include "ounce/ounce_LoadHold.h"
#include "ounce/ounce_RenderScale.h"
#include "ounce/ounce_SettingKeys.h"
#include "ounce/ounce_TextureWatch.h"
#include "ounce_Bench.h"
#include "ounce_FramePacer.h"
#include "ounce_FrameReport.h"
#include "ounce_Player.h"
#include "ounce_PresentNumber.h"
#include "ounce_Scenario.h"
#include "ounce_Scene.h"
#include "ounce_WriteWatch.h"

extern "C" {
volatile int64_t hos_present_count;
int hos_input_fixed_step(void);     // (ounce_PlayerInput.cpp)
void hos_display_presented(void);   // (ounce_Window.cpp: a settled resize sizes the game's frame)
}

namespace ounce {

namespace {

constexpr int64_t kSecond = 1000000000;

constinit FramePacer s_Pacer;
constinit std::atomic<int> s_Interval{1};
constinit std::atomic<bool> s_IsHeld{true};   ///< the frame acquired last waited for its texture

// The settings and the display are read at each use: the game's Options screen changes the rate, and the window moves
int GetDisplayMhz() { return host::media::GetWindow().GetRefreshMhz(); }
int GetCap() { return GetFrameRateCap(host::GetSettings().Get(setting::FRAME_RATE), GetDisplayMhz()); }

}  // namespace

int GetPace() { return GetPaceRate(GetCap(), GetDisplayMhz()); }

namespace {

/// A frame's display time: the rate the game asks for under a variable refresh, else its interval's vsyncs
int64_t GetPeriodNs() {
    const int rate = GetPace(), asked = nn::vi::GetLayerFrameRate();
    return asked > 0 ? kSecond / std::min(asked, rate) : kSecond / rate * s_Interval.load(std::memory_order_relaxed);
}

/// stop_at, with stop_anchor and stop_scenario: the frame after that present waits for good, once the log says so, until the
/// run ends the game (ounce test: the last present its verdict needs)
void StopWhenAsked() {
    const host::Settings& settings = host::GetSettings();
    const int64_t stopAt = settings.Get(setting::STOP_AT);
    const int64_t present = GetPresentNumber();
    if (stopAt == 0 || present < stopAt) return;
    // (these presents vary from run to run: the one after Link is first in play, or the scenario's anchor, and its end)
    const auto isPast = [&](int64_t frames, int64_t since) { return frames == 0 || (since >= 0 && present >= since + frames); };
    const int64_t anchor = GetShotsAnchor();
    if (!isPast(settings.Get(setting::STOP_ANCHOR), anchor >= 0 ? anchor + 1 : -1)) return;
    if (!isPast(settings.Get(setting::STOP_SCENARIO), GetScenario().GetDonePresent())) return;
    host::Log("stop_at: present %lld reached: the game waits here for the run to end it", static_cast<long long>(present));
    host::FlushLog();
    for (;;) host::SleepNs(kSecond);
}

/// pacing=off: as fast as it can. settled: while the scene is (ounce_Scene.h: the player in play, no load, no texture, shader, file or
/// resource work). A test run steps a fixed 1/60 s a frame, so where nothing waits for the wall clock its frames are the same
/// however fast they come; the boot, a load, an event and streaming keep the display's pace, so they take the presents they
/// take in a paced run
bool IsPaced() {
    enum Pacing { Pacing_On, Pacing_Off, Pacing_Settled };
    if (Bench::IsOn()) return false;
    switch (host::GetSettings().Get(setting::PACING)) {
        case Pacing_Off: return false;
        case Pacing_Settled: return !GetScene().IsSettled();
        default: return true;
    }
}

void OnPresented() {
    const int64_t periodNs = GetPeriodNs(), now = host::NowNs();
    UpdateRenderScale();
    UpdateFrameTime(now, {.cap = GetCap(), .fixed = Bench::IsOn() ? 60 : hos_input_fixed_step()});
    const int64_t shown = GetPresentNumber();
    if (Scene::IsWatched() && !AreLoadsHeld()) GetScene().OnPresent(shown);   // (held: HoldForLoads tells)
    if (Bench::IsOn()) GetBench().OnPresent(shown, now);
    s_Pacer.Present(now, periodNs, s_IsHeld.load(std::memory_order_relaxed));
    const int64_t present = AddPresent();
    hos_debug_crash(present);
    ReportPresent(present, now, {periodNs, GetCap(), nn::vi::GetLayerFrameRate(), s_Interval.load(std::memory_order_relaxed)});
}

}  // namespace

}  // namespace ounce

extern "C" {

int hos_fps_max(void) { return ounce::GetCap(); }

void hos_window_acquire(int active) {
    ounce::StopWhenAsked();
    const bool isPaced = ounce::IsPaced();
    ounce::s_IsHeld.store(isPaced, std::memory_order_relaxed);
    if (!isPaced) return;
    const int64_t wait = ounce::s_Pacer.GetTextureFreeNs(active) - host::NowNs();
    if (wait > 0) host::SleepNs(wait);
}

/// OoT's frame-rate controller asks for 2, 3 or 4 vsyncs a frame whenever one runs long (480 changes a minute in Kokiri), and
/// frames held to them snap to 33, 50 and 67 ms. The game's time follows the clock, so a frame is shown as soon as it is
/// ready. A benchmark steps a 60th a frame: held to the game's interval
void hos_window_interval(int requested) { ounce::s_Interval.store(ounce::Bench::IsOn() ? std::clamp(requested, 1, 4) : 1, std::memory_order_relaxed); }

void hos_window_presented(void) {
    game_frame();
    guest::CountCallsAtPresent(hos_present_count);
    agl::GetDynamicTexturePlaces().BeginPresent();
    ounce::UpdateWriteWatch();
    ounce::ReportTextureWatch();
    __atomic_add_fetch(&hos_present_count, 1, __ATOMIC_SEQ_CST);
    ounce::ReportGlyphs(ounce::GetPresentNumber());
    ounce::OnPresented();
    hos_display_presented();
}

}  // extern "C"
