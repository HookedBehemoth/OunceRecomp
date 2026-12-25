#pragma once

#include <cstdint>

#include "ounce_PadState.h"

namespace ounce {

/// The captured mouse as the right stick, "mouse panning" as MacNativeGames does it (games/totk/runtime/mouse_look.h,
/// github.com/ly05010419/MacNativeGames, MIT; the idea is yuzu's): every movement adds to a held deflection, and a tick every
/// 10 ms shows it to the game and then lets it decay. The camera keeps turning while the mouse moves and settles when it stops,
/// whatever the mouse's report rate, the frame rate or how often the game reads the pad. The decay grows with the deflection;
/// the held length is cut to 1.5, past the stick's edge, so that a steady turn is easy to hold. A movement that leaves less
/// than 20% is lifted to 20%, past the game's dead zone. MacNativeGames' decay suits a trackpad; this one stops within 0.1 s.
/// One count moves the stick by sensitivity * 0.03: at 1 the deflection follows 100 to 700 counts a second and is full from
/// about 1000.
///
/// While the ability wheel is open (L held) the mouse points: the wheel picks the ability that the stick points at, so the
/// stick stays where the mouse put it, and is centred again when L is let go
class MouseStick {
public:
    /// The mouse's motion at that time (y down), taken at most once a tick
    struct Motion {
        int32_t x, y;
        bool isCaptured;
    };

    constexpr MouseStick() = default;

    /// Whether a tick has passed since the last Move
    bool IsDue(int64_t nowNs) const { return nowNs >= m_NextTickNs; }
    void Move(const Motion& motion, double sensitivity, bool isInverted, bool isPointing, int64_t nowNs);
    /// False: the mouse is not captured, and moves no stick
    bool Read(PadState* pState) const;

private:
    void Decay();

    int64_t m_NextTickNs = 0;
    double m_X = 0, m_Y = 0;   ///< the held deflection, y up
    int32_t m_Shown[2]{};
    bool m_IsCaptured = false, m_WasPointing = false;
};

}  // namespace ounce
