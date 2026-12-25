#pragma once

#include "nn/types.h"

/// The effects' arithmetic: 14 bits of fraction, cut at each product, as the SDK's own processing of them has it. A port in any other
/// arithmetic could not be compared with it sample by sample
namespace nn::audio::detail::q14 {

constexpr s32 kOne = 1 << 14;

constexpr s32 FromFloat(f32 value) {
    const f32 scaled = value * 16384.0f;
    if (!(scaled > -2147483000.0f && scaled < 2147483000.0f)) return 0;   // (none of the game's: such a cast has no result)
    return static_cast<s32>(scaled);
}
constexpr f32 ToFloat(s32 value) { return static_cast<f32>(value) / 16384.0f; }
constexpr s32 Multiply(s64 a, s64 b) { return static_cast<s32>((a * b) >> 14); }
/// To the next whole number, a half upwards
constexpr s32 Round(s64 value) { return static_cast<s32>((value >> 14) + ((value >> 13) & 1)); }
/// The nearest, a half away from 0; by 0: 0
constexpr s32 Divide(s32 a, s32 b) {
    if (b == 0) return 0;
    const s64 top = (a < 0 ? -static_cast<s64>(a) : a) << 15, bottom = b < 0 ? -static_cast<s64>(b) : b;
    const s64 result = (top / bottom + 1) >> 1;
    return static_cast<s32>((a < 0) != (b < 0) ? -result : result);
}


/// 10^x for x below 0 (from about -5.3 on 0), 1 from 0 on
s32 PowerOf10(s32 x);
/// Of an angle of which 256 make a turn
s32 Sine(s32 angle);
constexpr s32 kQuarterTurn = 64 << 14;
/// Newton's, seven steps at most; of values below 4
s32 SquareRoot(s32 value);

}  // namespace nn::audio::detail::q14
