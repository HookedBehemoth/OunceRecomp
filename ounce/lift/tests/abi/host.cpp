// The host's side of tests/abi.rs: runs each case as the lifter made it of AArch64's code and as the host's compiler made it
// of the same source, and compares what they write. The lifted functions are called by their pointers, and call host
// functions by theirs
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <cstring>
#include <initializer_list>
#include <iterator>

#include "abi.h"
#include "cases_table.h"
#include "guest/guest_BoundaryCode.h"
#include "guest/guest_CodePointers.h"
#include "guest_Image.h"
#include "guest_Lifted.h"
#include "host/host_Log.h"

constinit thread_local HosCallSite hos_call_site{};

namespace host {
void Log(const char*, ...) {}
void Fatal(const char* pFormat, ...) {
    va_list arguments;
    va_start(arguments, pFormat);
    std::vfprintf(stderr, pFormat, arguments);
    std::fputc('\n', stderr);
    std::abort();
}
}  // namespace host

namespace {
alignas(16) unsigned char s_Stack[1 << 20];
struct {
    uint64_t tpidr_el0, rest[16];
} s_Context{};
uint64_t GetSp() { return reinterpret_cast<uint64_t>(s_Stack + sizeof s_Stack - 256); }
template <typename T>
uint64_t Word(T* p) { return reinterpret_cast<uint64_t>(p); }

// ---- the host's functions, as C++ has them and as guest functions
u64 Sum(u64 a, u32 b, s8 c, bool d, u64 e, u64 f, u64 g, u64 h, u32 i, s16 j) {
    u64 sum = 0;
    for (u64 v : {a, u64(b), u64(s64(c)), u64(d), e, f, g, h, u64(i), u64(s64(j))}) sum = sum * 7 + v;
    return sum;
}
f64 Mix(f32 a, u32 b, f64 c, u64 d) { return a * b + c * static_cast<f64>(d); }
W3 Swap(W3 v) { return {v.c, v.b * 2, v.a}; }
X3 Large(const X3& a, X3 b) { return {a.a + b.c, a.b * b.b, a.c - b.a}; }
f64 Four(F4 a, D3 b) { return a.a[0] + a.a[1] * 2 + a.a[2] * 3 + a.a[3] * 4 + b.a * 5 + b.b * 6 + b.c * 7; }
u64 Back(u64 (*pRun)(u64, f64), u64 seed) { return pRun(seed, 0.5) + pRun(seed + 1, 9.0); }

using namespace guest;
HOS_GUEST_CC uint64_t GuestSum(HOS_GUEST_PARAMS) {
    return ToWhole(Sum(x0, Whole<u32>(x1), Whole<s8>(x2), Whole<bool>(x3), x4, x5, x6, x7, StackWhole<u32>(sp, 0), StackWhole<s16>(sp, 8)));
}
HOS_GUEST_CC hos_v GuestMix(HOS_GUEST_PARAMS) { return ToFraction(Mix(Fraction<f32>(v0), Whole<u32>(x0), Fraction<f64>(v1), x1)); }
HOS_GUEST_CC WordPair GuestSwap(HOS_GUEST_PARAMS) { return ToWords(Swap(Words<W3>(x0, x1))); }
HOS_GUEST_CC void GuestLarge(HOS_GUEST_PARAMS) { FillMemory(x8, Large(Whole<const X3&>(x0), Whole<const X3&>(x1))); }
HOS_GUEST_CC f64 GuestFour(HOS_GUEST_PARAMS) { return Four(Fractions<F4>(4, v0, v1, v2, v3), Fractions<D3>(8, v4, v5, v6)); }
HOS_GUEST_CC uint64_t GuestBack(HOS_GUEST_PARAMS) {
    // (a call from below the guest's frames: its code gets the stack below the call's SP)
    const auto run = [&](u64 a, f64 b) { return Entry<uint64_t>(x0)(a, 0, 0, 0, 0, 0, 0, 0, 0, sp, 0, ToFraction(b), {}, {}, {}, {}, {}, {}, {}); };
    const u64 first = run(x1, 0.5);
    return first + run(x1 + 1, 9.0);
}

constexpr HostFunctions kNative{Sum, Mix, Swap, Large, Four, Back};
const uint64_t s_Guest[] = {Word(&GuestSum), Word(&GuestMix), Word(&GuestSwap), Word(&GuestLarge), Word(&GuestFour), Word(&GuestBack)};
static_assert(sizeof s_Guest == sizeof kNative);

/// The stacks of the host's calls of lifted functions (hos_call_begin): each below the one it was made from
constexpr int kMostCalls = 8;
alignas(16) unsigned char s_CallStacks[kMostCalls][1 << 16];
int s_Calls;

int s_Failed;
u64 s_Out[2][4096];

void Compare(const char* pName, u64 lifted, u64 native) {
    if (lifted == native && lifted != 0) {
        u64 i = 0;
        while (i < native && s_Out[0][i] == s_Out[1][i]) i++;
        if (i == native) return;
        std::printf("%s: number %llu is %#llx, not %#llx", pName, static_cast<unsigned long long>(i), static_cast<unsigned long long>(s_Out[0][i]),
                    static_cast<unsigned long long>(s_Out[1][i]));
        // (a random function writes 0x1000 and its number first, then its arguments)
        u64 k = i;
        while (k > 0 && (s_Out[1][k] < 0x1000 || s_Out[1][k] >= 0x1100)) k--;
        if (k > 0 || s_Out[1][0] == 0x1000) std::printf(" (_%llu's number %llu)", static_cast<unsigned long long>(s_Out[1][k] - 0x1000), static_cast<unsigned long long>(i - k));
        std::printf("\n");
    } else {
        std::printf("%s: %llu numbers, not %llu\n", pName, static_cast<unsigned long long>(lifted), static_cast<unsigned long long>(native));
    }
    s_Failed = 1;
}
void Check(bool isRight, const char* pWhat) {
    if (isRight) return;
    std::printf("wrong: %s\n", pWhat);
    s_Failed = 1;
}

/// The lifted functions called as libs calls them: the arguments where AAPCS64 has them, each result there is a type for
void CallLifted() {
    const auto call = [](auto entry, std::initializer_list<uint64_t> x, std::initializer_list<hos_v> v) {
        uint64_t xs[9] = {};
        hos_v vs[8] = {};
        std::copy(x.begin(), x.end(), xs), std::copy(v.begin(), v.end(), vs);
        return entry(xs[0], xs[1], xs[2], xs[3], xs[4], xs[5], xs[6], xs[7], xs[8], GetSp(), 0x80007770, vs[0], vs[1], vs[2], vs[3], vs[4], vs[5], vs[6], vs[7]);
    };
    PutOnStack(GetSp(), 0, u8{250}), PutOnStack(GetSp(), 8, u16{65000}), PutOnStack(GetSp(), 16, s32{-9}), PutOnStack(GetSp(), 24, u64{12});
    PutOnStack(GetSp(), 32, Q1{13, 14}), PutOnStack(GetSp(), 48, u8{15});
    Check(call(Entry<uint64_t>(g_SumAll), {1, 2, 3, 4, 5, 6, 7, 8}, {}) == SumAll(1, 2, 3, 4, 5, 6, 7, 8, 250, 65000, -9, 12, {13, 14}, 15), "x0-x7 and the stack");
    PutOnStack(GetSp(), 0, 9.5f), PutOnStack(GetSp(), 8, 10.25), PutOnStack(GetSp(), 16, 11.125f);
    Check(call(Entry<f64>(g_SumFractions), {}, {ToFraction(1.f), ToFraction(2.), ToFraction(3.f), ToFraction(4.), ToFraction(5.f), ToFraction(6.), ToFraction(7.f), ToFraction(8.)}) ==
              SumFractions(1, 2, 3, 4, 5, 6, 7, 8, 9.5f, 10.25, 11.125f), "v0-v7 and the stack");
    const X2 pair = Words<X2>(call(Entry<WordPair>(g_Untouched), {5, 6}, {}));
    Check(pair.a == 5 && pair.b == 6, "x0 and x1, which the function does not touch");
    X3 large{};
    call(Entry<void>(g_TailLarge), {9, 0, 0, 0, 0, 0, 0, 0, Word(&large)}, {});
    Check(large.a == 9 && large.b == 10 && large.c == 90, "a result through x8");
    const D2 two = call(Entry<D2>(g_Scale), {}, {ToFraction(1.), ToFraction(2.), ToFraction(3.), ToFraction(4.), ToFraction(1.5)});
    Check(two.a == 1.5 && two.b == 3, "d0 and d1");
}
}  // namespace

extern "C" {
alignas(4096) uint8_t hos_image_mem[kImageSize];
const uint64_t hos_image_base = kImageBase, hos_image_end = kImageBase + kImageSize;
void a64_trap(uint64_t pc, uint32_t) { host::Fatal("trap at %#llx", static_cast<unsigned long long>(pc)); }
struct GuestContext* hos_ctx(void) { return reinterpret_cast<struct GuestContext*>(&s_Context); }
uint64_t a64_guest_of(uint64_t v) { return v; }

uint64_t hos_call_begin(HosCall*, const char* pWho, uint64_t, uint64_t, uint32_t stackSize) {
    if (s_Calls == kMostCalls) host::Fatal("%s: too deep", pWho);
    return reinterpret_cast<uint64_t>(s_CallStacks[s_Calls++] + sizeof s_CallStacks[0] - 256 - stackSize);
}
void hos_call_end(const HosCall*) { --s_Calls; }
volatile int32_t hos_issuer_armed;
int hos_issuer_push(const char*) { return 0; }
void hos_issuer_pop(int) {}
}
u64** g_ppGuestOut;

int main(int count, char** ppArguments) {
    std::FILE* pFile = count == 2 ? std::fopen(ppArguments[1], "rb") : nullptr;
    if (!pFile || std::fread(hos_image_mem, 1, kImageSize, pFile) != kImageSize) host::Fatal("no image");
    std::fclose(pFile);
    RelocateImage();
    g_ppGuestOut = reinterpret_cast<u64**>(hos_image_mem + (kGuestOut - kImageBase));
    u64*& pGuestOut = *g_ppGuestOut;
    for (const Case& c : kCases) {
        std::memset(s_Out, 0, sizeof s_Out);
        pGuestOut = s_Out[0];
        Entry<void>(c.lifted)(Word(s_Guest), 0, 0, 0, 0, 0, 0, 0, 0, GetSp(), 0, {}, {}, {}, {}, {}, {}, {}, {});
        g_pOut = s_Out[1];
        c.pNative(kNative);
        Compare(c.pName, static_cast<u64>(pGuestOut - s_Out[0]), static_cast<u64>(g_pOut - s_Out[1]));
    }
    for (const HostCase& c : kHostCases) {   // (the host's calls: the generated bodies', and the same of its own functions)
        std::memset(s_Out, 0, sizeof s_Out);
        pGuestOut = s_Out[0];
        c.pLifted();
        g_pOut = s_Out[1];
        c.pNative();
        Compare(c.pName, static_cast<u64>(pGuestOut - s_Out[0]), static_cast<u64>(g_pOut - s_Out[1]));
    }
    CallLifted();
    if (s_Calls != 0) Check(false, "each call's end");
    if (!s_Failed) std::printf("%zu cases\n", std::size(kCases) + std::size(kHostCases));
    return s_Failed;
}
