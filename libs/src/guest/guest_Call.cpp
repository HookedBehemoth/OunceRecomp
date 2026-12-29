#include "guest/guest_Call.h"

#include <algorithm>
#include <cstddef>

#include "guest/guest_Memory.h"
#include "guest/guest_Thread.h"
#include "guest_CallStacks.h"
#include "guest_Lifted.h"
#include "host/host_Log.h"

// What the lifted code (ounce/lift/src/sem/int.rs CTX_*) reads and writes by offset
static_assert(offsetof(GuestContext, tpidr_el0) == 0 && offsetof(GuestContext, tpidrro_el0) == 8 && offsetof(GuestContext, excl_hi) == 0x30 &&
              offsetof(GuestContext, excl_valid) == 0x3C);

namespace guest {

namespace {

/// The stacks of the calls. The lifted code keeps its SP as an SSA value, so a host function cannot know where the running
/// guest frames end: each call has a stack of its own, and one below it another. A call may come back on another thread (a
/// fiber's switch): its stack goes to that thread's free ones
class CallStacks {
public:
    static constexpr uint32_t kMostArguments = 0x80000;

    uint64_t Take() {
        return m_Count != 0 ? m_Tops[--m_Count] : GetMemory().AllocateRegion(kSize, 0x1000) + kSize - kRoom;
    }
    void Give(uint64_t top) {
        if (m_Count < kKept) m_Tops[m_Count++] = top;
        else GetMemory().FreeRegion(top + kRoom - kSize);
    }
    void FreeAll() {
        while (m_Count != 0) GetMemory().FreeRegion(m_Tops[--m_Count] + kRoom - kSize);
    }
    int CopyRanges(uint64_t (*pOut)[2], int capacity) const {
        const int count = m_Count < capacity ? m_Count : capacity;
        for (int i = 0; i < count; ++i) {
            pOut[i][0] = m_Tops[i] + kRoom - kSize;
            pOut[i][1] = kSize - kRoom;
        }
        return count;
    }

private:
    static constexpr uint64_t kSize = 0x100000;
    static constexpr uint64_t kRoom = 0x400;   ///< (left free above the first frame)
    static constexpr int kKept = 64;

    uint64_t m_Tops[kKept];
    int m_Count = 0;
};
constinit thread_local CallStacks t_Stacks{};
// (the thread looked up at each: a compiler that keeps its address over the call would give the stack to the wrong one)
[[gnu::noinline]] uint64_t TakeStack() { return t_Stacks.Take(); }
[[gnu::noinline]] void GiveStack(uint64_t top) { t_Stacks.Give(top); }

/// (the thread looked up at each, as for the stacks)
[[gnu::noinline]] HosCallSite GetSite() { return hos_call_site; }
[[gnu::noinline]] void SetSite(const HosCallSite& site) { hos_call_site = site; }

/// (every code pointer is a host function's: one below 4 GB is a guest address, which the game is never given)
void CheckCode(const char* pLabel, uint64_t code) {
    if (code >> 32 == 0) host::Fatal("%s: %#llx is no host function", pLabel, static_cast<unsigned long long>(code));
}

/// debug.dlist's issuers (hos_guest.h): the patches' labels on this thread, innermost last
struct IssuerStack {
    static constexpr int kCapacity = 32;

    const char* pLabels[kCapacity];
    int depth;   ///< (may be past the capacity: those labels are not kept)
};
constinit thread_local IssuerStack t_Issuers{};

}  // namespace

uint64_t Run(const char* pLabel, uint64_t code, uint64_t argument, uint64_t sp) {
    const CallScope call(pLabel, code, 0, sp);
    return Entry<uint64_t>(code)(argument, 0, 0, 0, 0, 0, 0, 0, 0, call.GetSp(), 0, {}, {}, {}, {}, {}, {}, {}, {});
}

uint64_t RunFromTop(uint64_t code, uint64_t argument, uint64_t top) {
    CheckCode("a thread's start", code);
    hos_call_site = {0, 0, top, nullptr};
    return Entry<uint64_t>(code)(argument, 0, 0, 0, 0, 0, 0, 0, 0, top, 0, {}, {}, {}, {}, {}, {}, {}, {});
}

void KeepIssuers(bool keeps) { hos_issuer_armed = keeps ? 1 : 0; }
void CopyIssuers(std::span<const char*> labels, uint64_t* pFrames, int* pFrameCount) {
    const int kept = std::min(t_Issuers.depth, IssuerStack::kCapacity);
    for (int i = 0; i < static_cast<int>(labels.size()); ++i) labels[static_cast<size_t>(i)] = i < kept ? t_Issuers.pLabels[kept - 1 - i] : nullptr;
    *pFrameCount = Thread::CopyCallFrames(pFrames, *pFrameCount);
}

void detail::FreeCallStacks() { t_Stacks.FreeAll(); }

}  // namespace guest

extern "C" {

using namespace guest;

uint64_t hos_call_begin(HosCall* call, const char* who, uint64_t code, uint64_t sp, uint32_t stack_size) {
    if (!Thread::CurrentContext()) host::Fatal("%s: a guest call on a host thread (it has no guest context)", who);
    CheckCode(who, code);
    if ((stack_size & 15) != 0 || stack_size > CallStacks::kMostArguments) host::Fatal("%s: %u bytes of stack arguments", who, stack_size);
    call->is_own = sp == 0;
    call->top = sp != 0 ? sp : TakeStack();
    call->outer = GetSite();
    SetSite({0, 0, call->top, &call->outer});
    return call->top - stack_size;   // (AAPCS64 counts the arguments up from the callee's SP)
}
void hos_call_end(const HosCall* call) {
    SetSite(call->outer);
    if (call->is_own) GiveStack(call->top);
}
int hos_call_stacks(uint64_t (*out)[2], int cap) { return t_Stacks.CopyRanges(out, cap); }

volatile int32_t hos_issuer_armed;
int hos_issuer_push(const char* label) {
    if (t_Issuers.depth < IssuerStack::kCapacity) t_Issuers.pLabels[t_Issuers.depth] = label;
    return t_Issuers.depth++;
}
void hos_issuer_pop(int depth) { t_Issuers.depth = depth; }

}  // extern "C"
