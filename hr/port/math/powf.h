// UNVERIFIED (no independent line verifier yet). Differential test hr/port/tests/powf/ (the image's math_powf run
// in the emulator, PAC patched): see hr/port/tests/README.md for its coverage, seeds and mutations.
// The engine's single-precision power, math_powf 0x85751000..0x8575138c (228 instructions; the sdk module's libm
// powf, Arm optimized-routines' powf.c shape, I), whole, with its callees inline: math_round 0x85754d40 (frinta,
// twice), f_8571f880 (the 1 / x of y = -1: fdiv), f_85750a90 / f_85750a60 through f_85750a70 (overflow 2^97 · ±2^97,
// underflow 2^-95 · ±2^-95), f_85750ac0 ((x - x) / (x - x), the invalid result). Tables: g_85c7f808 (16 (1/c,
// 32·log2 c) pairs, then the log2 polynomial A0..A4 at +0x100..+0x120), g_85c80a10 (32 exp2 words, the exp2
// polynomial C0..C2 at +0x130..+0x140), g_85b58070 (the overflow bound 0x40afffffffd1d571).
//
// It reads no game state: a pure function of (x, y). No errno, no TLS (the error tails only compute).
#pragma once

namespace hr::port::math {

/// math_powf 0x85751000: x^y as the engine computes it, bitwise (NaN sign and payload as A64 with FPCR.DN = 0;
/// |y| == 1 returns x itself (y = 1) or 1 / x (y = -1) before any other case)
float math_powf(float x, float y);

}  // namespace hr::port::math
