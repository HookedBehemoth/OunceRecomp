#include "guest/guest_Call.h"

#include <algorithm>
#include <cstddef>

#include "guest/guest_Thread.h"
#include "guest_Lifted.h"
#include "host/host_Log.h"

// What the lifted code (ounce/lift/src/sem/int.rs CTX_*) reads and writes by offset
static_assert(offsetof(GuestContext, tpidr_el0) == 0 && offsetof(GuestContext, tpidrro_el0) == 8 && offsetof(GuestContext, excl_hi) == 0x30 &&
              offsetof(GuestContext, excl_valid) == 0x3C);

namespace guest {

namespace {

constexpr uint32_t kMostArguments = 0x80000;

/// (the thread looked up at each: a call may come back on another, by a fiber's switch, and a compiler may keep a
/// thread_local's address over it)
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

uint64_t Run(const char* pLabel, uint64_t code, uint64_t argument) {
    const CallScope call(pLabel, code);
    return Entry<uint64_t>(code)(argument, 0, 0, 0, 0, 0, 0, 0, 0, call.GetSp(), 0, {}, {}, {}, {}, {}, {}, {}, {});
}

uint64_t RunFromTop(uint64_t code, uint64_t argument, uint64_t top) {
    CheckCode("a thread's start", code);
    SetSite({0, 0, top, nullptr});
    const uint64_t result = Entry<uint64_t>(code)(argument, 0, 0, 0, 0, 0, 0, 0, 0, top, 0, {}, {}, {}, {}, {}, {}, {}, {});
    SetSite({0, 0, top, nullptr});   // (its frames are gone)
    return result;
}

void KeepIssuers(bool keeps) { hos_issuer_armed = keeps ? 1 : 0; }
void CopyIssuers(std::span<const char*> labels, uint64_t* pFrames, int* pFrameCount) {
    const int kept = std::min(t_Issuers.depth, IssuerStack::kCapacity);
    for (int i = 0; i < static_cast<int>(labels.size()); ++i) labels[static_cast<size_t>(i)] = i < kept ? t_Issuers.pLabels[kept - 1 - i] : nullptr;
    *pFrameCount = Thread::CopyCallFrames(pFrames, *pFrameCount);
}

}  // namespace guest

extern "C" {

using namespace guest;

uint64_t hos_call_begin(HosCall* call, const char* who, uint64_t code, uint32_t stack_size) {
    if (!Thread::CurrentContext()) host::Fatal("%s: a guest call on a host thread (it has no guest context)", who);
    CheckCode(who, code);
    if ((stack_size & 15) != 0 || stack_size > kMostArguments) host::Fatal("%s: %u bytes of stack arguments", who, stack_size);
    call->outer = GetSite();
    // (below the frames of the guest's code that called the host; it has not yet on a new stack)
    const uint64_t top = call->outer.sp != 0 ? call->outer.sp : call->outer.top;
    SetSite({0, 0, top, &call->outer});
    return top - stack_size;   // (AAPCS64 counts the arguments up from the callee's SP)
}
void hos_call_end(const HosCall* call) {
    SetSite(call->outer);
}
void hos_call_note(uint64_t sp, uint64_t lr) { NoteCall(sp, lr); }

volatile int32_t hos_issuer_armed;
int hos_issuer_push(const char* label) {
    if (t_Issuers.depth < IssuerStack::kCapacity) t_Issuers.pLabels[t_Issuers.depth] = label;
    return t_Issuers.depth++;
}
void hos_issuer_pop(int depth) { t_Issuers.depth = depth; }

}  // extern "C"
