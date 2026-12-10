#pragma once

#include <bit>

#include "nn/types.h"
#include "nn/util/util_Math.h"

namespace nn::util {

/// The SDK's acosf: the bits of its result (a host's library may round the last one the other way)
inline f32 Acos(f32 x) {
    constexpr f32 kHalfPiHigh = std::bit_cast<f32>(0x3fc90fdau);
    constexpr f32 kHalfPiLow = std::bit_cast<f32>(0x33a22168u);
    constexpr f32 kPi = std::bit_cast<f32>(0x40490fdbu);
    constexpr f32 kHalfPi = std::bit_cast<f32>(0x3fc90fdbu);
    constexpr u32 kOne = 0x3f800000u;
    constexpr u32 kHalf = 0x3f000000u;
    constexpr u32 kSmall = 0x32800001u;        // below it the result is pi / 2
    constexpr u32 kUpperBits = 0xfffff000u;
    const auto calcRatio = [](f32 z) {
        constexpr f32 kP0 = std::bit_cast<f32>(0x3e2aaa75u);
        constexpr f32 kP1 = std::bit_cast<f32>(0xbd2f13bau);
        constexpr f32 kP2 = std::bit_cast<f32>(0xbc0dd36bu);
        constexpr f32 kQ1 = std::bit_cast<f32>(0xbf34e5aeu);
        return z * nn::util::math::fma(z, nn::util::math::fma(z, kP2, kP1), kP0) / nn::util::math::fma(z, kQ1, 1.0f);
    };

    const u32 magnitude = std::bit_cast<u32>(x) & 0x7fffffffu;
    if (magnitude == kOne) return x > 0.0f ? 0.0f : kPi;
    if (magnitude > kOne) return 0.0f / (x - x);
    if (magnitude < kSmall) return kHalfPi;
    if (magnitude < kHalf) return kHalfPiHigh + (nn::util::math::fma(-x, calcRatio(x * x), kHalfPiLow) - x);
    if (x < 0.0f) {
        const f32 z = (x + 1.0f) * 0.5f;
        const f32 root = nn::util::math::sqrt(z);
        return 2.0f * (kHalfPiHigh - (root + nn::util::math::fma(calcRatio(z), root, -kHalfPiLow)));
    }
    const f32 z = (1.0f - x) * 0.5f;
    const f32 root = nn::util::math::sqrt(z);
    const f32 upper = std::bit_cast<f32>(std::bit_cast<u32>(root) & kUpperBits);
    const f32 rest = nn::util::math::fma(-upper, upper, z) / (root + upper);
    return 2.0f * (nn::util::math::fma(calcRatio(z), root, rest) + upper);
}

}  // namespace nn::util
