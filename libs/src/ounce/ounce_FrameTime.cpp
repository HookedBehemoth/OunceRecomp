#include "ounce/ounce_FrameTime.h"

#include <algorithm>
#include <atomic>
#include <iterator>

#include "agl/agl_DisplayFrame.h"
#include "host/host_Log.h"
#include "nn/util/util_Hash.h"

namespace ounce {

namespace {

constexpr s32 kEngineRate = 60, kLeastRate = 15;

constinit FrameTime s_FrameTime;
constinit MovieFrames s_MovieFrames;
constinit std::atomic<agl::DisplayFrame*> s_pFrame{nullptr};
constinit std::atomic<const f64*> s_pClock{nullptr};

}  // namespace

s32 FrameTime::GetRate(f64 sixtieths, s32 most, f64* pCarry) {
    constexpr f64 kMostCarried = 4;
    const f64 wanted = std::min(sixtieths + *pCarry, 60.0 / kLeastRate);
    const f64 bounded = std::max(wanted, 60.0 / most);
    const s32 rate = std::clamp(static_cast<s32>(60.0 / bounded + 0.5), kLeastRate, most);
    // (below 0 after a frame shorter than the shortest step: with it forgotten, a short and a long frame in turn made more game time
    // than they took)
    *pCarry = std::max(wanted - 60.0 / rate, -kMostCarried);
    return rate;
}

void FrameTime::OnPresent(s64 nowNs, const Pace& pace, agl::FrameRateController& controller) {
    const s32 most = std::max(pace.cap, kEngineRate);
    const bool isRateKnown = controller.rate >= kLeastRate && controller.rate <= most;
    if (pace.fixed != 0) {
        m_Seconds.store(pace.fixed > kEngineRate ? 1.0f / static_cast<f32>(pace.fixed) : 0.0f, nn::os::MemoryOrder_Relaxed);
        if (isRateKnown) controller.rate = std::min(pace.fixed, kEngineRate);
        // (it goes to 30 after some slow frames in a row by the PC's clock: a frame then stepped twice as far until the next present)
        controller.isLocked |= 1;
        return;
    }

    const f64 seconds = static_cast<f64>(nowNs - m_LastNs) / 1e9;
    m_LastNs = nowNs;
    constexpr f64 kLoad = 0.25;   // (a longer frame is a load: the mean starts again)
    if (seconds <= 0 || seconds > kLoad) {
        m_SampleCount = m_NextSample = 0;
        m_Carry = 0;
        return;
    }
    m_Samples[m_NextSample++ % kSamples] = seconds;
    m_SampleCount = std::min(m_SampleCount + 1, kSamples);
    f64 mean = 0;
    for (u32 i = 0; i < m_SampleCount; ++i) mean += m_Samples[i];
    mean /= m_SampleCount;

    const bool isTimed = pace.cap > kEngineRate;
    constexpr f64 kShortest = 1.0 / 240, kLongest = 1.0 / kLeastRate;
    m_Seconds.store(isTimed ? static_cast<f32>(std::clamp(mean, kShortest, kLongest)) : 0.0f, nn::os::MemoryOrder_Relaxed);
    if (!isRateKnown) {
        if (!m_IsOtherRateLogged) host::Log("vi: the engine's frame rate is %d: its steps do not follow the clock", controller.rate);
        m_IsOtherRateLogged = true;
        return;
    }
    // (timed, the rate steps nothing and only follows the frame)
    if (isTimed) m_Carry = 0;
    f64 carry = m_Carry;
    controller.rate = GetRate(mean * 60, isTimed ? kEngineRate : pace.cap, &carry);
    m_Carry = isTimed ? 0 : carry;
}

FrameTime& GetFrameTime() { return s_FrameTime; }

u32 MovieFrames::Take(u64 player, f32 seconds) {
    if (seconds == 0.0f) return 1;   // (the game's own)
    const host::ScopedLock lock(m_Mutex);
    Carry* pCarry = std::ranges::find(m_Carries, player, &Carry::player);
    if (pCarry == std::end(m_Carries)) {
        // The place used longest ago, so that a movie that plays keeps its own while others come and go. It starts at a drawn part of
        // a frame: with more players than places every update is a first one, and from 0 no count would ever move
        pCarry = std::ranges::min_element(m_Carries, {}, &Carry::lastUse);
        *pCarry = {.player = player, .lastUse = 0, .part = nn::util::CalculateMurmur3Hash32(&m_Made, sizeof(m_Made), 0) / 4294967296.0};
        ++m_Made;
    }
    pCarry->lastUse = ++m_Uses;
    pCarry->part += static_cast<f64>(seconds) * 60;
    const u32 frames = static_cast<u32>(pCarry->part);
    pCarry->part -= frames;
    return frames;
}

u32 TakeMovieFrames(u64 player) { return s_MovieFrames.Take(player, s_FrameTime.GetSeconds()); }

void UpdateFrameTime(s64 nowNs, const FrameTime::Pace& pace) {
    agl::DisplayFrame* const pFrame = s_pFrame.load(std::memory_order_acquire);
    if (pFrame != nullptr) s_FrameTime.OnPresent(nowNs, pace, pFrame->rateController);
}
void SetDisplayFrame(agl::DisplayFrame& frame) { s_pFrame.store(&frame, std::memory_order_release); }

f64 GetGameClock() {
    const f64* const pClock = s_pClock.load(std::memory_order_relaxed);
    return pClock != nullptr ? *pClock : 0;
}
void SetGameClock(const f64* pClock) { s_pClock.store(pClock, std::memory_order_relaxed); }

}  // namespace ounce
