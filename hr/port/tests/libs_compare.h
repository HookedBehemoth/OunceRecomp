// Test support for the libs/ variants (host_libs.cpp): libs is readable code, judged functionally equal to the engine,
// not bit-exact. A word is compared exactly unless the host says that it is a float. Two floats match within a relative
// tolerance, or near zero, or both NaN (a non-zero denormal must be equal).
#pragma once

#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>

namespace libs_compare {

inline float tolerance = 1e-4f;   // relative
inline float absolute = 1e-5f;    // near zero

inline bool is_float_like(uint32_t w) {
    const float f = std::bit_cast<float>(w);
    return f == 0.0f || std::isnormal(f) || std::isnan(f) || std::isinf(f);
}

/// The test regions' addresses: as floats they are all tiny, so any two would be near. Never floats, unless a host whose
/// floats get that small and are all named clears hasAddresses.
inline bool hasAddresses = true;
inline bool is_address(uint32_t w) { return hasAddresses && w >= 0x10000000 && w < 0x11000000; }

/// Two words known to be floats: never for a word of unknown type (two negative integers read as NaN)
inline bool near(uint32_t a, uint32_t b, float relative, float nearZero) {
    if (a == b) return true;
    if (!is_float_like(a) || !is_float_like(b) || is_address(a) || is_address(b)) return false;
    const float x = std::bit_cast<float>(a), y = std::bit_cast<float>(b);
    if (std::isnan(x) || std::isnan(y)) return std::isnan(x) && std::isnan(y);
    if (std::isinf(x) || std::isinf(y)) return x == y;
    const float d = std::fabs(x - y), m = std::fmax(std::fabs(x), std::fabs(y));
    return d <= nearZero || d <= relative * m;
}
inline bool near(uint32_t a, uint32_t b) { return near(a, b, tolerance, absolute); }

/// The words of one case: 0 equal, 1 within tolerance (not bitwise), 2 beyond tolerance. Every word is compared exactly but
/// the ones isFloat(index) names.
template <class V, class F>
int compare(const V& got, const V& want, F&& isFloat) {
    if (got.size() != want.size()) return 2;
    int r = 0;
    for (size_t i = 0; i < got.size(); i++) {
        if (got[i] == want[i]) continue;
        if (!isFloat(i) || !near(got[i], want[i])) return 2;
        r = 1;
    }
    return r;
}
template <class V>
int compare(const V& got, const V& want) {
    return compare(got, want, [](size_t) { return false; });
}
/// Words that are all floats
template <class V>
int compare_floats(const V& got, const V& want) {
    return compare(got, want, [](size_t) { return true; });
}

/// The summary run.sh reads ("N cases, X differ": beyond tolerance) and the bitwise count on its own line.
inline void summary(uint32_t cases, uint32_t beyond, uint32_t inexact) {
    std::printf("%u cases, %u differ\n", cases, beyond);
    std::printf("bitwise: %u of %u not bitwise equal (within tolerance)\n", inexact, cases);
}

}  // namespace libs_compare
