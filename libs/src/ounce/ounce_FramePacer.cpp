#include "ounce_FramePacer.h"

#include <algorithm>
#include <iterator>

namespace ounce {

int GetFrameRateCap(int choice, int displayMhz) {
    constexpr int kCaps[] = {30, 60, 120}, kSlowest = 30, kFastest = 240;
    if (choice < static_cast<int>(std::size(kCaps))) return kCaps[choice];
    const int rate = (displayMhz + 500) / 1000;
    return rate >= kSlowest ? std::min(rate, kFastest) : 60;
}

int GetPaceRate(int cap, int displayMhz) {
    const int rate = (displayMhz + 500) / 1000;
    return cap > 60 && rate > 60 ? std::min(rate, cap) : cap;
}

int64_t FramePacer::GetTextureFreeNs(int activeCount) {
    const host::ScopedLock lock(m_Mutex);
    if (activeCount < 2) return m_NextFrameNs;
    const int64_t frame = m_ShownCount - activeCount + 1;   // (the one whose showing frees the texture)
    return frame >= 0 ? m_ShownAt[frame % kKept] : 0;
}

void FramePacer::Present(int64_t nowNs, int64_t periodNs, bool isHeld) {
    const host::ScopedLock lock(m_Mutex);
    // (behind by more than a frame, or not held: the next one is paced from now, with no burst to catch up)
    m_NextFrameNs = isHeld && m_NextFrameNs != 0 && nowNs - m_NextFrameNs < periodNs ? m_NextFrameNs + periodNs : nowNs + periodNs;
    const int64_t last = m_ShownCount != 0 ? m_ShownAt[(m_ShownCount - 1) % kKept] : 0;
    m_ShownAt[m_ShownCount % kKept] = isHeld ? std::max(last + periodNs, nowNs) : nowNs;
    ++m_ShownCount;
}

}  // namespace ounce
