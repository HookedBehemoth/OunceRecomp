// Verified against 0x85750910 .. 0x857509e8 (+ tails 0x85750aa0, 0x85750ac0) by exhaustive differential test on 2026-11-27: 0 deviations fixed (all 2^32 inputs bitwise, qemu FPCR = 0; hr/port/tests/logf/)
// math_logf 0x85750910..0x857509e8 and its tails f_85750aa0 / f_85750ac0: the sdk module's libm (likely Arm
// optimized-routines' logf.c, I). Exactness: every fused step is std::fma in double, as the fmadd's; the one
// float rounding is the final fcvt.
#include "port/math/logf.h"

#include <bit>
#include <cmath>
#include <cstdint>

namespace hr::port::math {
namespace {

constexpr uint32_t kOneBits = 0x3f800000;         // 1.0f
constexpr uint32_t kMinNormalBits = 0x00800000;   // the smallest normal
constexpr uint32_t kInfBits = 0x7f800000;
constexpr uint32_t kTableOffset = 0x3f330000;     // the sub-interval origin (about 0.7)
constexpr uint32_t kTableBitsShift = 19;          // 23 - 4: the table index's 4 bits under the exponent
constexpr uint32_t kTableSize = 16;
constexpr uint32_t kExponentMask = 0xff800000;
constexpr uint32_t kDenormalScaleBits = 0x4b000000;   // 2^23
constexpr uint32_t kDenormalExponentFix = 23u << 23;
constexpr uint32_t kDefaultNaNBits = 0x7fc00000;  // A64's default NaN

struct LogEntry { double inv_c, log_c; };

// g_85c7e6a0: (1/c, log c) per sub-interval
constexpr LogEntry kTable[kTableSize] = {
    {0x1.661ec79f8f3bep+0, -0x1.57bf7808caadep-2}, {0x1.571ed4aaf883dp+0, -0x1.2bef0a7c06ddbp-2},
    {0x1.49539f0f010b0p+0, -0x1.01eae7f513a67p-2}, {0x1.3c995b0b80385p+0, -0x1.b31d8a68224e9p-3},
    {0x1.30d190c8864a5p+0, -0x1.6574f0ac07758p-3}, {0x1.25e227b0b8ea0p+0, -0x1.1aa2bc79c8100p-3},
    {0x1.1bb4a4a1a343fp+0, -0x1.a4e76ce8c0e5ep-4}, {0x1.12358f08ae5bap+0, -0x1.1973c5a611cccp-4},
    {0x1.0953f419900a7p+0, -0x1.252f438e10c1ep-5}, {0x1.0000000000000p+0, 0x0.0p+0},
    {0x1.e608cfd9a47acp-1, 0x1.aa5aa5df25984p-5},  {0x1.ca4b31f026aa0p-1, 0x1.c5e53aa362eb4p-4},
    {0x1.b2036576afce6p-1, 0x1.526e57720db08p-3},  {0x1.9c2d163a1aa2dp-1, 0x1.bc2860d224770p-3},
    {0x1.886e6037841edp-1, 0x1.1058bc8a07ee1p-2},  {0x1.767dcf5534862p-1, 0x1.4043057b6ee09p-2},
};
constexpr double kLn2 = 0x1.62e42fefa39efp-1;     // g_85c7e7a0
constexpr double kPoly0 = -0x1.00ea348b88334p-2;  // g_85c7e7a8 (the r^2 coefficient's tail term, A[0])
constexpr double kPoly1 = 0x1.5575b0be00b6ap-2;   // g_85c7e7b0 (A[1])
constexpr double kPoly2 = -0x1.ffffef20a4123p-2;  // g_85c7e7b8 (A[2])

/// f_85750ac0: (x - x) / (x - x). On A64 with FPCR.DN = 0 a NaN input comes back quieted, anything else gives the
/// default NaN +0x7fc00000 (an x86 host's default NaN has the sign set, hence the explicit form). U: the engine's
/// FPCR.DN (a64.h assumes 0).
float invalid(float x) {
    const uint32_t b = std::bit_cast<uint32_t>(x);
    if ((b & 0x7fffffffu) > kInfBits) return std::bit_cast<float>(b | 0x00400000u);
    return std::bit_cast<float>(kDefaultNaNBits);
}

}  // namespace

float math_logf(float x) {
    uint32_t ix = std::bit_cast<uint32_t>(x);
    if (ix == kOneBits) return 0.0f;                                     // 0x8575091c
    if (ix - kMinNormalBits >= kInfBits - kMinNormalBits) {              // b.lo 0x857509a0 (unsigned)
        // ---- 0x857509a0..0x857509e4: zero, inf, negative, NaN, denormal ----
        if (ix * 2 == 0) return -1.0f / 0.0f;                            // f_85750aa0 with sign 1: -inf
        if (ix == kInfBits) return x;
        if ((ix >> 31) != 0 || (ix * 2 >> 24) >= 0xff) return invalid(x);
        ix = std::bit_cast<uint32_t>(x * std::bit_cast<float>(kDenormalScaleBits)) - kDenormalExponentFix;
    }
    // ---- 0x85750934..0x85750994: x = 2^k z, log x = k ln2 + log c + log1p(z/c - 1) ----
    const uint32_t tmp = ix - kTableOffset;
    const uint32_t i = (tmp >> kTableBitsShift) % kTableSize;            // ubfx #19, #4
    const int32_t k = (int32_t)tmp >> 23;                                // asr (sign kept)
    const uint32_t iz = ix - (tmp & kExponentMask);
    const double z = (double)std::bit_cast<float>(iz);
    const double r = std::fma(z, kTable[i].inv_c, -1.0);                 // fmadd d0, d2, d0, d3
    const double y0 = std::fma((double)k, kLn2, kTable[i].log_c);        // fmadd d1, d2, d3, d1
    double y = std::fma(kPoly1, r, kPoly2);                              // fmadd d2, d2, d0, d3
    const double r2 = r * r;
    const double y1 = y0 + r;                                            // fadd d0, d1, d0
    y = std::fma(kPoly0, r2, y);                                         // fmadd d2, d4, d3, d2
    y = std::fma(y, r2, y1);                                             // fmadd d0, d2, d3, d0
    return (float)y;                                                     // fcvt s0, d0
}

}  // namespace hr::port::math
