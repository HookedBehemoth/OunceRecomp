#pragma once

#include <bit>
#include <cstdint>

namespace guest {

/// The cores the game is told about: the console's number, not the PC's. A Switch 2 application has six, the game's per-core
/// arrays have six entries (indexed by the number a thread caches at its start; core 6 and up share entry 0), and its
/// threads' masks stay within 0x3f. Its threads run on all of the PC's CPUs whatever this says
inline constexpr int kCoreCount = 6;
inline constexpr uint64_t kCoreMask = (uint64_t{1} << kCoreCount) - 1;

/// Where the game put a thread. Most have no ideal core and a mask of one core, so the mask decides; the engine keys
/// per-core resources on the core number, so threads pinned to different cores must be told different ones
struct CorePlacement {
    int idealCore = -2;   ///< negative: none ("use the default")
    uint64_t mask = 0;    ///< 0: none set

    /// The core the thread is told it runs on
    constexpr int GetCore() const {
        const bool isOneCore = mask != 0 && (mask & (mask - 1)) == 0;
        if (!isOneCore && idealCore >= 0 && (mask == 0 || ((mask >> idealCore) & 1) != 0)) return idealCore % kCoreCount;
        return mask != 0 ? std::countr_zero(mask) % kCoreCount : 0;
    }
};

/// The calling thread's, as it last set it itself; a thread of the PC's: none, core 0
extern constinit thread_local CorePlacement t_CorePlacement;

}  // namespace guest
