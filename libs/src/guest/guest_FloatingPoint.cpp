#include "guest/guest_FloatingPoint.h"

#include <xmmintrin.h>

#include "guest/guest_Thread.h"
#include "guest_Lifted.h"
#include "host/host_Log.h"

namespace guest {

namespace {

constinit FpChangeLog s_ChangeLog = nullptr;

}  // namespace

void SetFpChangeLog(FpChangeLog log) { s_ChangeLog = log; }

void LogFpMode(int64_t present) {
    const Thread* pSelf = Thread::Current();
    const Context* pContext = Thread::CurrentContext();
    const uint32_t mxcsr = _mm_getcsr();
    host::Log("fp: present %lld thread %s fpcr %#llx mxcsr %#x (expected %#x)", static_cast<long long>(present), pSelf ? pSelf->GetName() : "(host)",
              pContext ? static_cast<unsigned long long>(pContext->fpcr) : 0ull, mxcsr, pContext ? ToMxcsr(pContext->fpcr) | (mxcsr & kMxcsrFlags) : 0u);
}

}  // namespace guest

// The lifted code's, by these names
extern "C" {

void a64_fpcr_sync(GuestContext* A64_NOESC pContext) {
    const uint32_t from = _mm_getcsr(), to = guest::ToMxcsr(pContext->fpcr);
    if (guest::s_ChangeLog && (from & ~guest::kMxcsrFlags) != to) [[unlikely]] guest::s_ChangeLog(pContext->fpcr, from, to);
    _mm_setcsr(to | (from & guest::kMxcsrFlags));
}

uint64_t a64_fpcr_read(GuestContext* A64_NOESC pContext) { return static_cast<uint32_t>(pContext->fpcr); }

/// (bits 32 and up of the context's are the host's: MSR keeps them)
void a64_fpcr_write(GuestContext* A64_NOESC pContext, uint64_t value) {
    pContext->fpcr = static_cast<uint32_t>(value) | (pContext->fpcr >> 32 << 32);
    a64_fpcr_sync(pContext);
}

uint64_t a64_fpsr_read(GuestContext* A64_NOESC pContext) {
    const uint32_t mxcsr = _mm_getcsr();
    uint64_t fpsr = pContext->fpsr;
    // (IE, ZE, OE, UE, PE to IOC, DZC, OFC, UFC, IXC)
    fpsr |= (mxcsr & 1) | (mxcsr >> 1 & 0x1E);
    // (DE to IDC, under FZ alone: without it ARM has no flag for what x86 calls a denormal operand)
    if ((mxcsr & 2) != 0 && (pContext->fpcr >> 24 & 1) != 0) fpsr |= 0x80;
    return fpsr;
}

void a64_fpsr_write(GuestContext* A64_NOESC pContext, uint64_t value) {
    pContext->fpsr = value;
    _mm_setcsr(_mm_getcsr() & ~guest::kMxcsrFlags);
}

}  // extern "C"
