#include "ounce/ounce_FrameWhole.h"

#include <algorithm>
#include <iterator>

#include "ounce/ounce_FrameTime.h"

namespace ounce {

namespace {

constexpr f32 kMost = 2147483648.0f;

constinit WholeFrameCounts s_Counts;

/// (as the game's conversion: 0 for a NaN and below 0)
u32 Cut(f32 value) {
    if (!(value > 0)) return 0;
    return value >= kMost ? 0x7fffffff : static_cast<u32>(value);
}

}  // namespace

u32 WholeFrameCounts::Take(u64 counter, f32 frames, bool carries) {
    if (!carries || !(frames > 0) || frames >= kMost) return Cut(frames);
    const host::ScopedLock lock(m_Mutex);
    Rest* pRest = std::ranges::find(m_Rests, counter, &Rest::counter);
    if (pRest == std::end(m_Rests)) {
        pRest = std::ranges::min_element(m_Rests, {}, &Rest::lastUse);
        *pRest = {.counter = counter, .lastUse = 0, .rest = 0};
    }
    pRest->lastUse = ++m_Uses;
    const f32 sum = pRest->rest + frames;
    const u32 whole = Cut(sum);
    pRest->rest = sum - static_cast<f32>(whole);
    return whole;
}

u32 WholeFrames(const void* pCounter, f32 frames) { return s_Counts.Take(reinterpret_cast<u64>(pCounter), frames, GetFrameTime().GetSeconds() != 0); }

}  // namespace ounce
