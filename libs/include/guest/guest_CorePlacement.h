#pragma once

#include <bit>
#include <cstdint>

#include "guest/guest_KernelResult.h"

namespace guest {

/// The cores the game is told about: the console's number, not the PC's. A Switch 2 application has six, the game's per-core
/// arrays have six entries (indexed by the number a thread caches at its start; core 6 and up share entry 0), and its
/// threads' masks stay within 0x3f. Its threads run on all of the PC's CPUs whatever this says
inline constexpr int kCoreCount = 6;
inline constexpr uint64_t kCoreMask = (uint64_t{1} << kCoreCount) - 1;

/// The process's default core (main.npdm): a thread made without one of its own runs there and nowhere else
inline constexpr int kDefaultCore = 0;

/// What an ideal core of less than 0 means to the kernel
inline constexpr int kNoIdealCore = -1, kDefaultIdealCore = -2, kSameIdealCore = -3;

/// Where the game put a thread, as the kernel keeps it. Most have no ideal core and a mask of one core, so the mask decides;
/// the engine keys per-core resources on the core number, so threads pinned to different cores must be told different ones
class CorePlacement {
public:
    constexpr CorePlacement() = default;
    /// A new thread's: its ideal core alone, or the default one
    explicit constexpr CorePlacement(int idealCore) { Set(idealCore, idealCore >= 0 ? uint64_t{1} << idealCore : 0); }

    /// svcSetThreadCoreMask, its checks in the kernel's order. Nothing changes when it is refused: a core that the program may
    /// not use, no core at all, or an ideal core outside the mask (for kSameIdealCore also when there is none)
    constexpr KernelResult Set(int idealCore, uint64_t mask) {
        if (idealCore == kDefaultIdealCore) {
            idealCore = kDefaultCore, mask = uint64_t{1} << kDefaultCore;   // (whatever mask was given)
        } else {
            if ((mask & ~kCoreMask) != 0) return KernelResult::InvalidCoreId;
            if (mask == 0) return KernelResult::InvalidCombination;
            if (idealCore < kSameIdealCore || idealCore >= 64) return KernelResult::InvalidCoreId;
            const bool isNone = idealCore == kNoIdealCore;
            if (idealCore == kSameIdealCore) idealCore = m_IdealCore;
            if (!isNone && (idealCore < 0 || !Has(mask, idealCore))) return KernelResult::InvalidCombination;
        }
        m_IdealCore = idealCore, m_Mask = mask;
        // (the kernel's scheduler moves a thread of several cores about: this one is told one core until it is placed anew)
        if (idealCore >= 0) m_Core = idealCore;
        else if (!Has(mask, m_Core)) m_Core = std::countr_zero(mask);
        return KernelResult::Success;
    }
    /// -1: none
    constexpr int GetIdealCore() const { return m_IdealCore; }
    constexpr uint64_t GetMask() const { return m_Mask; }
    /// The core the thread is told it runs on
    constexpr int GetCore() const { return m_Core; }

private:
    static constexpr bool Has(uint64_t mask, int core) { return (mask >> core & 1) != 0; }

    int m_IdealCore = kDefaultCore;
    uint64_t m_Mask = uint64_t{1} << kDefaultCore;
    int m_Core = kDefaultCore;
};

/// The calling thread's, as it last set it itself; a thread of the PC's: none, core 0
extern constinit thread_local CorePlacement t_CorePlacement;

}  // namespace guest
