#include "ounce_MouseStick.h"

#include <algorithm>
#include <cmath>

namespace ounce {

namespace {

constexpr int64_t kTickNs = 10000000;
constexpr double kPerCount = 0.03, kLeast = 0.2, kMost = 1.5;
constexpr double kDecay = 0.30, kLeastDecay = 0.20;   // (a tick: the deflection's square * kDecay, at least the other)

/// The vector's length brought to `length`
void Scale(double& x, double& y, double from, double to) { x *= to / from, y *= to / from; }

}  // namespace

void MouseStick::Decay() {
    double length = std::hypot(m_X, m_Y);
    if (length > kMost) Scale(m_X, m_Y, length, kMost), length = kMost;
    const double shown = std::min(length, 1.0);
    const double keep = std::clamp(1 - shown * shown * kDecay, 0.0, 1 - kLeastDecay);
    m_X *= keep, m_Y *= keep;
    if (std::fabs(m_X) < 1e-6 && std::fabs(m_Y) < 1e-6) m_X = m_Y = 0;
}

void MouseStick::Move(const Motion& motion, double sensitivity, bool isInverted, bool isPointing, int64_t nowNs) {
    m_IsCaptured = motion.isCaptured;
    if (isPointing != m_WasPointing) m_X = m_Y = 0, m_WasPointing = isPointing;
    if (!motion.isCaptured) {
        m_X = m_Y = 0;
    } else if (isPointing || motion.x != 0 || motion.y != 0) {
        m_X += motion.x * sensitivity * kPerCount;
        m_Y += (isInverted ? motion.y : -motion.y) * sensitivity * kPerCount;
        const double length = std::hypot(m_X, m_Y);
        if (isPointing && length > 1) Scale(m_X, m_Y, length, 1);
        if (!isPointing && length > 0 && length < kLeast) Scale(m_X, m_Y, length, kLeast);
    }
    // (the ticks since the last read: the first shows the deflection, the rest only let it decay; a read after a pause starts
    // afresh)
    constexpr int64_t kMostTicks = 10;
    const int64_t ticks = m_NextTickNs != 0 ? (nowNs - m_NextTickNs) / kTickNs + 1 : 1;
    double x = m_X, y = m_Y;
    if (const double length = std::hypot(x, y); length > 1) Scale(x, y, length, 1);
    m_Shown[0] = static_cast<int32_t>(std::lround(x * PadState::kMost)), m_Shown[1] = static_cast<int32_t>(std::lround(y * PadState::kMost));
    if (!isPointing) {
        for (int64_t i = 0; i < std::min(ticks, kMostTicks); ++i) Decay();
    }
    m_NextTickNs = m_NextTickNs != 0 && ticks <= kMostTicks ? m_NextTickNs + ticks * kTickNs : nowNs + kTickNs;
}

bool MouseStick::Read(PadState* pState) const {
    if (m_IsCaptured) pState->sticks[2] = m_Shown[0], pState->sticks[3] = m_Shown[1];
    return m_IsCaptured;
}

}  // namespace ounce
