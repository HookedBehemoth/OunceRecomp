#pragma once

#include <cstdint>

/// The guest's floating-point mode on the PC. Lifted code computes natively, so MXCSR is the guest's FPCR on every thread while
/// guest code runs (docs/lifter-output.md, "FP and NEON"): FPCR.FZ is MXCSR's DAZ and FTZ, RMode its RC, and every exception
/// stays masked. It is set where FPCR changes or a context starts to run on a thread of the PC's:
///   - MSR FPCR, which the lifted code hands to a64_fpcr_write;
///   - a thread's start and both sides of a fiber's switch: neither reliably starts from, or keeps, the MXCSR its context needs.
///
/// Lifted code keeps no cumulative flags per instruction: MRS FPSR is the context's with MXCSR's sticky bits, MSR FPSR clears
/// those. FRECPE and FRSQRTE are inline there (ounce/lift) and read FZ and RMode from the context's FPCR.
namespace guest {

/// MXCSR for a guest FPCR
constexpr uint32_t ToMxcsr(uint64_t fpcr) {
    constexpr uint32_t kMasked = 0x1F80, kZeros = 0x8040;
    constexpr uint32_t kRounding[4] = {0, 2, 1, 3};   // (nearest, up, down, toward zero)
    return kMasked | ((fpcr >> 24 & 1) != 0 ? kZeros : 0) | kRounding[fpcr >> 22 & 3] << 13;
}
/// The sticky exception bits
inline constexpr uint32_t kMxcsrFlags = 0x3F;

/// log.fp: told of each change of a thread's mode
using FpChangeLog = void (*)(uint64_t fpcr, uint32_t from, uint32_t to);
void SetFpChangeLog(FpChangeLog log);

/// log.fp: the calling thread's guest FPCR and its MXCSR, at a present
void LogFpMode(int64_t present);

}  // namespace guest
