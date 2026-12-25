#pragma once

#include <cstdint>
#include <cstdlib>

namespace ounce {

/// The Switch's buttons by their bit in an npad state (HOS_SW_* is the same order)
enum class Button : uint8_t { A, B, X, Y, LeftStick, RightStick, L, R, ZL, ZR, Plus, Minus, Left, Up, Right, Down };
constexpr uint64_t ToBit(Button button) { return uint64_t{1} << static_cast<int>(button); }

/// What the game reads of a controller
struct PadState {
    static constexpr int32_t kMost = 32767;

    uint64_t buttons = 0;
    int32_t sticks[4] = {};   ///< left x, left y, right x, right y; up and right positive

    /// Another device's: its buttons too, and of each axis the larger deflection
    void Merge(const PadState& other) {
        buttons |= other.buttons;
        for (int i = 0; i < 4; ++i) {
            if (std::abs(other.sticks[i]) > std::abs(sticks[i])) sticks[i] = other.sticks[i];
        }
    }
    bool operator==(const PadState&) const = default;
};

}  // namespace ounce
