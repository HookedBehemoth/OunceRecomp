#pragma once

#include <algorithm>
#include <cmath>

#include "nn/hid/hid_Vibration.h"

/// A vibration value as the strengths of a PC controller's two motors, the heavy (low-frequency) one and the light one
namespace nn::hid::detail {

struct MotorStrengths {
    f32 heavy, light;   ///< 0 to 1
};

/// An HD rumble amplitude is not a motor's: OoT asks for 0.02 to 0.06 for most effects, a few percent of a DualSense's or an Xbox
/// pad's motor, nothing you feel. Eden's SDL driver's mapping (Eglantine src/input_common/drivers/sdl_driver.cpp, GPL-3.0):
/// (a + a^0.35) / 2, then less for higher frequencies, to give some feel of them
inline f32 GetMotorStrength(f32 amplitude, f32 frequency, f32 start, f32 width) {
    if (amplitude <= 0) return 0;
    const f32 scale = frequency > start ? std::max(1 - (frequency - start) / width, 0.3f) : 1;
    return std::min((amplitude + std::pow(amplitude, 0.35f)) * 0.5f * scale, 1.0f);
}

/// How much of a band at this frequency the heavy motor plays; the light one plays the rest. The bands of HD rumble overlap (low
/// about 41 to 626 Hz, high about 82 to 1253 Hz, 160 and 320 Hz by default; OoT asks for 100 to 130 Hz low and 250 to 300 Hz
/// high), so the band that a value came in says less than its frequency: up to 160 Hz all heavy, from 200 Hz all light, between
/// them a crossfade on a log scale
inline f32 GetHeavyShare(f32 frequency) {
    constexpr f32 kHeavyTop = 160, kLightBottom = 200;
    if (!(frequency > kHeavyTop)) return 1;   // (also a NaN)
    if (frequency >= kLightBottom) return 0;
    return std::clamp(1 - std::log2(frequency / kHeavyTop) / std::log2(kLightBottom / kHeavyTop), 0.0f, 1.0f);
}

/// Each band keeps its strength and is split between the motors with constant power, so that a band in the crossfade is not felt
/// weaker; each motor takes the stronger of the two bands' parts
inline MotorStrengths ToMotors(const VibrationValue& value) {
    const f32 low = GetMotorStrength(value.amplitudeLow, value.frequencyLow, 140, 400);
    const f32 high = GetMotorStrength(value.amplitudeHigh, value.frequencyHigh, 200, 700);
    const f32 lowShare = GetHeavyShare(value.frequencyLow), highShare = GetHeavyShare(value.frequencyHigh);
    return {std::max(low * std::sqrt(lowShare), high * std::sqrt(highShare)), std::max(low * std::sqrt(1 - lowShare), high * std::sqrt(1 - highShare))};
}

}  // namespace nn::hid::detail
