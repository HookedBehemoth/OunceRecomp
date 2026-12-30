#pragma once

#include <cstdint>
#include <span>
#include <type_traits>

#include "guest/hos_guest.h"

/// The host's calls of the game's functions: calls of their pointers, as the lifter's convention has it (hos_guest.h). The
/// boundary's generated code (guest_BoundaryCode.h) makes them; a call that is written by hand is a GUEST_CALL declaration
/// (docs/boundary.md)
namespace guest {

/// The guest's code has called the host (HosCallSite)
[[gnu::always_inline]] inline void NoteCall(uint64_t sp, uint64_t lr) { hos_call_site.sp = sp, hos_call_site.lr = lr; }

/// A call that is being made (hos_guest.h, hos_call_begin), on the guest's stack below its frames
class CallScope {
public:
    CallScope(const char* pLabel, uint64_t code, uint32_t stackSize = 0) : m_Sp(hos_call_begin(&m_Call, pLabel, code, stackSize)) {}
    ~CallScope() { hos_call_end(&m_Call); }
    CallScope(const CallScope&) = delete;
    CallScope& operator=(const CallScope&) = delete;

    uint64_t GetSp() const { return m_Sp; }

private:
    HosCall m_Call;
    uint64_t m_Sp;
};

/// The code as a guest function whose result is an R: void, uint64_t (x0), WordPair (x0, x1) or hos_v (v0)
template <typename R>
using EntryOf = R(HOS_GUEST_CC*)(HOS_GUEST_PARAMS);
template <typename R>
EntryOf<R> Entry(uint64_t code) { return reinterpret_cast<EntryOf<R>>(code); }

#ifdef _WIN32
/// guest_Call.windows.S: calls the code given in x30's place, with x30 0, and hands back its x0 and x1 as one vector. (Win64
/// returns a struct of two words in memory, whose address would take SP's register: no C++ type of a result is x0 and x1)
extern "C" HOS_GUEST_CC void guest_EnterPair();
#endif

/// The code called at `sp` with its arguments: x0 on, then v0 on, each to the last that the callee has. A register after those is
/// undefined for it, as AAPCS64 leaves it. x30 is 0, which ends the guest's frames
template <typename R, typename... Args>
[[gnu::always_inline]] inline R Enter(uint64_t code, uint64_t sp, Args... args) {
    static_assert(((std::is_same_v<Args, uint64_t> || std::is_same_v<Args, hos_v>) && ...), "whole registers only");
#ifdef _WIN32
    if constexpr (std::is_class_v<R>) {
        const hos_v words = reinterpret_cast<hos_v(HOS_GUEST_CC*)(uint64_t, uint64_t, Args...)>(&guest_EnterPair)(sp, code, args...);
        return R{words[0], words[1]};
    } else
#endif
    return reinterpret_cast<R(HOS_GUEST_CC*)(uint64_t, uint64_t, Args...)>(code)(sp, 0, args...);
}

/// Runs the function `code` with x0 the argument; its x0
uint64_t Run(const char* pLabel, uint64_t code, uint64_t argument);

/// Runs the code a thread, a fiber or the boot starts, x0 the argument, from the top of its stack; its x0. Code that is no
/// host function ends the process
uint64_t RunFromTop(uint64_t code, uint64_t argument, uint64_t top);

/// A display-list capture's issuers (hos_guest.h, hos_issuer_armed): whether the patches' entries push their labels
void KeepIssuers(bool keeps);
/// The calling thread's: the labels innermost first (null: no more), and the guest's frames, at most *pFrameCount, set to their number
void CopyIssuers(std::span<const char*> labels, uint64_t* pFrames, int* pFrameCount);

}  // namespace guest
