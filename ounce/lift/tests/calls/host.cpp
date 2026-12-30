// The host's side of tests/calls.rs: calls the lifted functions as libs does, and is called by them
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>

#include "guest/guest_BoundaryCode.h"
#include "guest/guest_Call.h"
#include "guest/hos_guest.h"
#include "guest_names.h"
#include "host/host_Log.h"

constinit thread_local HosCallSite hos_call_site{};

namespace host {
void Log(const char*, ...) {}
void Fatal(const char* pFormat, ...) {
    va_list arguments;
    va_start(arguments, pFormat);
    std::vfprintf(stderr, pFormat, arguments);
    std::abort();
}
}  // namespace host

namespace {

struct {
    uint64_t tpidr_el0, rest[16];
} s_Context{0x1234, {}};
alignas(16) unsigned char s_Stack[1 << 16];
int s_Failed;
uint64_t s_HostLr = 0;

void Check(bool isRight, const char* pWhat) {
    if (isRight) return;
    std::printf("wrong: %s\n", pWhat);
    s_Failed = 1;
}

/// A call's arguments
struct Arguments {
    uint64_t x[9];
    hos_v v[8];
};
/// A call of a lifted function: its pointer's, whose type has the result that is looked at
template <typename R = uint64_t>
R Call(uint64_t fn, const Arguments& a, uint64_t word = 0) {
    const uint64_t sp = reinterpret_cast<uint64_t>(s_Stack + sizeof s_Stack - 64);
    std::memcpy(reinterpret_cast<void*>(sp), &word, sizeof word);
    return reinterpret_cast<R(HOS_GUEST_CC*)(HOS_GUEST_PARAMS)>(fn)(sp, 0x80007770, a.x[0], a.x[1], a.x[2], a.x[3], a.x[4], a.x[5], a.x[6], a.x[7], a.x[8],
                                                                     a.v[0], a.v[1], a.v[2], a.v[3], a.v[4], a.v[5], a.v[6], a.v[7]);
}
struct WholeAndFraction {
    uint64_t x0;
    double d0;
};
/// x0 and d0 of a call. (Windows: of two calls, as no type of a result has both there: a struct comes back in memory)
WholeAndFraction CallBoth(uint64_t fn, const Arguments& a, uint64_t word = 0) {
#ifdef _WIN32
    return {Call<uint64_t>(fn, a, word), Call<double>(fn, a, word)};
#else
    return Call<WholeAndFraction>(fn, a, word);
#endif
}
Arguments With(uint64_t x0, uint64_t x1 = 0, double d0 = 0) {
    Arguments a{};
    a.x[0] = x0, a.x[1] = x1;
    std::memcpy(&a.v[0], &d0, sizeof d0);
    return a;
}

// A function of the host's that the guest calls by its pointer
HOS_GUEST_CC uint64_t Twice(HOS_GUEST_PARAMS) {
    s_HostLr = lr;
    return x0 * 2;
}

}  // namespace

extern "C" {
alignas(4096) unsigned char hos_image_mem[0x10000];
void a64_trap(uint64_t pc, uint32_t) { host::Fatal("trap at %#llx", static_cast<unsigned long long>(pc)); }
struct GuestContext* hos_ctx(void) { return reinterpret_cast<struct GuestContext*>(&s_Context); }
}

int main() {
    Arguments a{};
    uint64_t sum = 1000;
    for (uint64_t i = 0; i < 9; ++i) a.x[i] = i + 3, sum += (i + 3) << i;
    double fractions = 0;
    for (int i = 0; i < 8; ++i) {
        const double d = 0.5 + i;
        std::memcpy(&a.v[i], &d, sizeof d);
        fractions += d;
    }
    WholeAndFraction r = CallBoth(g_all_args, a, 1000);
    Check(r.x0 == sum && r.d0 == fractions, "the arguments");

    r = CallBoth(g_keeps, With(10, g_clobbers, 3));
    Check(r.x0 == 22 && r.d0 == 9, "the callee-saved registers over calls");
    r = CallBoth(g_keeps, With(10, reinterpret_cast<uint64_t>(&Twice), 3));
    Check(r.x0 == 31 && r.d0 == 9, "a call of the host's function");
    Check(s_HostLr > kBase && s_HostLr < kBase + 0x1000, "x30 at the host's function");

    // (s1 to s3 come back to lifted callers alone: tests/abi.rs)
    for (const uint64_t fn : {g_results, g_tail}) {
        const auto words = guest::Enter<guest::WordPair>(fn, reinterpret_cast<uint64_t>(s_Stack + sizeof s_Stack - 64), g_results);
        Check(words.x0 == 11 && words.x1 == 22 && Call<float>(fn, With(g_results)) == 1, "x0, x1 and s0");
    }
    Check(Call(g_return_address, With(0)) == 0x80007770, "x30 as data");
    Check(Call(g_cut, With(37)) == 42, "a function cut with its frame");
    Check(Call(g_falls, With(3)) == 8 && Call(g_falls, With(4)) == 7, "a function that falls into the next");

    alignas(16) uint64_t buffer[8] = {};
    for (const uint64_t depth : {0, 1, 5, 0}) {
        Check(Call(g_owner, With(reinterpret_cast<uint64_t>(buffer), depth)) == 900 + depth, "setjmp and longjmp");
    }

    Check(Call(g_loop, With(6)) == 10, "a loop of calls");

    r = CallBoth(g_state, With(0, 0, 2));
    Check(r.x0 == 0x1234 && r.d0 == 0.4990234375, "the thread pointer and FRECPE");
    Check(Call(g_code_address, With(0)) == g_clobbers, "a code address");
    return s_Failed;
}
