// The boundary's bodies against AAPCS64: the bodies of boundary_fixture.h's GUEST_CALL declarations, written by ounce
// tool boundary as libs/boundary's are (libs/meson.build), run against guest functions that keep
// the registers and the stack they are given and answer with the result a case sets
#include <bit>
#include <cstring>

#include "boundary_fixture.h"
#include "guest/guest_BoundaryCode.h"
#include "test_harness.h"

using namespace boundary_test;

namespace {
const char* g_pWho = nullptr;
uint64_t g_Fn = 0;   // the code the call ran
/// (xs, vs: the registers that are not 0, by bit: a call sets those it does not use to 0)
struct {
    u64 x[9], v[8][2];
    u32 xs, vs;
} g_Args = {};
alignas(16) unsigned char g_Stack[256] = {};
u32 g_StackSize = 0;
struct {
    u64 x0, x1, v[2][2];
} g_Ret = {};
const void* g_pIndirect = nullptr;   // what the callee writes to x8's memory
usize g_IndirectSize = 0;

void Reset() {
    g_pWho = nullptr;
    g_Args = {};
    std::memset(g_Stack, 0xcc, sizeof g_Stack);
    g_StackSize = 0;
    g_Ret = {};
    g_pIndirect = nullptr;
}
bool X(int reg) { return (g_Args.xs >> reg & 1) != 0; }
bool V(int reg) { return (g_Args.vs >> reg & 1) != 0; }
f32 S(int reg) {
    f32 f;
    std::memcpy(&f, g_Args.v[reg], sizeof f);
    return f;
}
f64 D(int reg) {
    f64 d;
    std::memcpy(&d, g_Args.v[reg], sizeof d);
    return d;
}
template <typename T>
T At(u32 offset) {
    T t;
    std::memcpy(&t, g_Stack + offset, sizeof t);
    return t;
}
void SetD(int reg, f64 d) { std::memcpy(g_Ret.v[reg], &d, sizeof d); }
}  // namespace

constinit thread_local HosCallSite hos_call_site{};
extern "C" {
// (debug.dlist's issuers, libs/src/guest/guest_Call.cpp: the generated patch entries' guest::IssuerScope; never armed here)
volatile int32_t hos_issuer_armed;
int hos_issuer_push(const char*) { return 0; }
void hos_issuer_pop(int) {}
uint64_t hos_call_begin(HosCall*, const char* pWho, uint64_t code, uint64_t, uint32_t stackSize) {
    g_pWho = pWho;
    g_Fn = code;
    g_StackSize = stackSize;
    return reinterpret_cast<uint64_t>(g_Stack);
}
void hos_call_end(const HosCall*) {}
}
namespace {
/// A lifted function whose result is an R
template <typename R, int kNumber>
HOS_GUEST_CC R Lifted(HOS_GUEST_PARAMS) {
    const u64 xs[9] = {x0, x1, x2, x3, x4, x5, x6, x7, x8};
    const hos_v vs[8] = {v0, v1, v2, v3, v4, v5, v6, v7};
    std::memcpy(g_Args.x, xs, sizeof xs);
    std::memcpy(g_Args.v, vs, sizeof vs);
    for (int i = 0; i < 9; i++) g_Args.xs |= u32(xs[i] != 0) << i;
    for (int i = 0; i < 8; i++) g_Args.vs |= u32((vs[i][0] | vs[i][1]) != 0) << i;
    NN_TEST_CHECK(sp == reinterpret_cast<u64>(g_Stack) && lr == 0);
    if (g_pIndirect != nullptr) std::memcpy(reinterpret_cast<void*>(x8), g_pIndirect, g_IndirectSize);
    if constexpr (std::is_same_v<R, u64>) return g_Ret.x0;
    else if constexpr (std::is_same_v<R, guest::WordPair>) return {g_Ret.x0, g_Ret.x1};
    else if constexpr (std::is_same_v<R, hos_v>) return {g_Ret.v[0][0], g_Ret.v[0][1]};
    else if constexpr (!std::is_void_v<R>) return {std::bit_cast<f64>(g_Ret.v[0][0]), std::bit_cast<f64>(g_Ret.v[1][0])};
}
template <typename R, int kNumber>
u64 AddressOf() { return reinterpret_cast<u64>(&Lifted<R, kNumber>); }
}  // namespace
extern "C" {
// (the game's bodies of the hooked functions: each says it ran)
int g_OrigRan = 0;
HOS_GUEST_CC uint64_t OrigHook(HOS_GUEST_PARAMS) asm("hos_orig_80000100");
HOS_GUEST_CC uint64_t OrigHook(HOS_GUEST_PARAMS) {
    g_OrigRan |= 1;
    return x0;
}
HOS_GUEST_CC uint64_t OrigHookResult(HOS_GUEST_PARAMS) asm("hos_orig_80000110");
HOS_GUEST_CC uint64_t OrigHookResult(HOS_GUEST_PARAMS) {
    g_OrigRan |= 2;
    return x0;
}
// (the game's bodies of the wrapped functions, and the lifted functions the bodies name)
#define LIFTED(name, symbol, R)                             \
    HOS_GUEST_CC R name(HOS_GUEST_PARAMS) asm(#symbol); \
    HOS_GUEST_CC R name(HOS_GUEST_PARAMS) { return Lifted<R, 0>(HOS_GUEST_ARGS); }
LIFTED(hos_orig_test_wrap, hos_orig_80000120, u64)
LIFTED(hos_orig_test_wrap_member, hos_orig_80000130, void)
// (the patches' entries the generator wrote)
void hos_replace_test_replace() asm("hos_replace_800000c0");
void hos_replace_test_replace_big() asm("hos_replace_800000d0");
void hos_replace_test_replace_big_b() asm("hos_replace_800000e0");
void hos_replace_test_member() asm("hos_replace_80000090");
void hos_replace_test_replace_stack() asm("hos_replace_800000f0");
void hos_hook_test_hook() asm("hos_hook_80000100");
void hos_hook_test_hook_result() asm("hos_hook_80000110");
void hos_wrap_test_wrap() asm("hos_wrap_80000120");
void hos_wrap_test_wrap_member() asm("hos_wrap_80000130");
void hos_replace_test_small() asm("hos_replace_80000140");
void hos_replace_test_kept() asm("hos_replace_80000160");
void hos_replace_test_two_words() asm("hos_replace_80000150");
void hos_replace_test_const() asm("hos_replace_80000170");
void hos_replace_test_overload() asm("hos_replace_80000180");
void hos_replace_test_static() asm("hos_replace_80000190");
void hos_replace_test_virtual() asm("hos_replace_800001a0");
// (the SDK functions' and the supervisor calls': the symbols are the compiler's, checked against the declarations below)
void imp__ZNK13boundary_test3Sdk4OpenEPKcmlf();
void imp_test_c_function();
void imp__ZN13boundary_test7ManySdkEmmmmmmmmj();
void imp_test_c_caller();
void hos_replace_test_caller() asm("hos_replace_800001b0");
unsigned __int128 hos_svc_0x0E(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t*);
unsigned __int128 hos_svc_0x2A(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t*);
// (libs' own functions by the same symbols: a wrong one does not link)
extern const char g_OpenSymbol __asm__("_ZNK13boundary_test3Sdk4OpenEPKcmlf");
extern const char g_ManySymbol __asm__("_ZN13boundary_test7ManySdkEmmmmmmmmj");
LIFTED(f_test_hfa, f_80000010, TwoDoubles)
LIFTED(f_test_big, f_80000020, void)
LIFTED(f_test_stack, f_80000030, u64)
LIFTED(f_test_pair, f_80000040, guest::WordPair)
LIFTED(f_test_spill, f_80000050, hos_v)
LIFTED(f_test_even, f_80000060, void)
LIFTED(f_test_even_number, f_800001c0, void)
LIFTED(f_test_late, f_80000070, u64)
LIFTED(f_test_method, f_80000080, u64)
LIFTED(f_test_default, f_800000a0, void)
LIFTED(f_test_code, f_800000b0, hos_v)
}

// The patches' side: the functions the entries call, and a game call's registers
namespace boundary_test {
u64 g_A = 0;
u32 g_B = 0;
f32 g_C = 0;
bool g_D = false;
const Vec3* g_pV = nullptr;
f64 g_E = 0;
s8 g_F = 0;
f32 Replaced(u64 a, u32 b, f32 c, bool d, const Vec3& v, f64 e, s8 f) {
    g_A = a, g_B = b, g_C = c, g_D = d, g_pV = &v, g_E = e, g_F = f;
    return 2.5f;
}
Big ReplacedBig(u64 a, Pair p) { return Big{a, p.a, p.b}; }
u64 g_Stacked[8] = {};
f64 g_StackedD = 0;
const Pair* g_pStackedPair = nullptr;
u64 ReplacedStack(u64 a0, u64, u64, u64, u64, u64, u64, u64 a7, u32 s0, bool s1, s8 s2, const Pair& s3, f64 d, Pair s4, Big s5) {
    g_Stacked[0] = a0 + a7, g_Stacked[1] = s0, g_Stacked[2] = s1, g_Stacked[3] = u64(s64(s2)), g_Stacked[4] = s4.a, g_Stacked[5] = s4.b;
    g_Stacked[6] = s5.a + s5.b, g_Stacked[7] = s5.c;
    g_StackedD = d, g_pStackedPair = &s3;
    return 0x55;
}
u32 Object::Add(u32 more) { return value += more; }
engine::PatchResult g_Hook = engine::PatchResult::Continue;
void* g_pHooked = nullptr;
engine::PatchResult Hooked(void* p) {
    g_pHooked = p;
    return g_Hook;
}
engine::PatchResult HookedResult(u32 a, engine::HookResult<u64>& result) {
    result.value = 0x1122334455667788 + a;
    return g_Hook;
}
// (a wrap: the game's body with the next a and twice b, its result and one more)
u64 Wrapped(u32 a, f32 b, engine::Original<u64(u32, f32)> original) { return original(a + 1, b * 2) + 1; }
Big Wrapper::Around(u64 a, engine::Original<Big(Wrapper*, u64)> original) {
    Big big = original(this, a + 1);
    big.c += value;
    return big;
}
Choice Choose(u32 state) { return Choice{0.5f, state}; }
TwoWords MakeTwoWords(u32 seed) { return TwoWords{u64(seed) << 32 | 1, seed + 1}; }
Kept::Kept(const Kept& other) { std::memcpy(bytes, other.bytes, sizeof bytes); }
Kept MakeKept(u8 first) {
    Kept kept;
    kept.bytes[0] = first;
    kept.bytes[9] = 0x5a;
    return kept;
}
u32 Patched::Peek(u32 more) const { return value + more; }
u32 Patched::Pick(u8 small, bool flag, u16 mid, s8 tiny) { return value = small + (flag ? 0x1000u : 0u) + (u32(mid) << 16) + u32(tiny + 100); }
u32 Patched::Pick(u32 big) { return value = big; }
u32 Patched::Twice(u16 half) { return 2u * half; }
u32 Patched::Kind() const { return 1; }
u32 PatchedChild::Kind() const { return 2; }
Handle Sdk::Open(const char* pName, u64 size, s64 offset, f32 scale) const {
    return Handle{u32(opened + u64(pName[0]) + size + u64(offset) + u64(scale))};
}
u32 g_Closed = 0;
void Sdk::Close(Handle handle) { g_Closed = handle.value; }
u64 Sdk::Trace(u32 a, guest::ReturnAddress caller) { return a + static_cast<u64>(caller) * 2; }
u64 ReplacedForCaller(u32 a, guest::ReturnAddress caller) { return a + static_cast<u64>(caller) * 2; }
u64 ManySdk(u64 a0, u64, u64, u64, u64, u64, u64, u64 a7, u32 s0) { return a0 << 32 | a7 << 16 | s0; }
u64 g_SvcAddress = 0;
Handle CoreMask(engine::SvcOut<s32>& core, engine::SvcOut<u64>& mask, Handle thread, engine::SvcAddress address) {
    core.value = -2;
    mask.value = 0x7000000000000007;
    g_SvcAddress = u64(address);
    return Handle{thread.value + 1};
}
int g_Flushes = 0;
void Flush() { g_Flushes++; }
}  // namespace boundary_test

namespace {
/// The registers of a call of an entry, and after it what the entry returned in x0, x1 and v0-v3 (each undefined where the
/// function has no such result)
struct Context {
    u64 x[32];
    alignas(16) u64 v[8][2];

    void SetX(int reg, u64 value) { x[reg] = value; }
    u64 GetX(int reg) const { return x[reg]; }
    template <typename T>
    void SetV(int reg, T value) { std::memcpy(v[reg], &value, sizeof value); }
    template <typename T>
    T GetV(int reg) const {
        T value;
        std::memcpy(&value, v[reg], sizeof value);
        return value;
    }
    /// `R`: the result as the entry returns it
    template <typename R = u64>
    void Enter(void (*pEntry)()) {
        hos_v vs[8];
        std::memcpy(vs, v, sizeof vs);
        const auto run = [&] {
            return guest::Entry<R>(reinterpret_cast<uint64_t>(pEntry))(x[0], x[1], x[2], x[3], x[4], x[5], x[6], x[7], x[8], x[31], x[30], vs[0], vs[1],
                                                                       vs[2], vs[3], vs[4], vs[5], vs[6], vs[7]);
        };
        if constexpr (std::is_void_v<R>) {
            run();
        } else {
            const R result = run();
            if constexpr (std::is_same_v<R, hos_v>) std::memcpy(v[0], &result, sizeof result);
            else std::memcpy(x, &result, sizeof result);
        }
    }
};
}  // namespace

int main() {
    // an HFA in s0-s2, a float after it in s3, a reference in x0; the HFA result from d0 and d1
    Reset();
    SetD(0, 7), SetD(1, 8);
    const Quad q{1, 2, 3, 4};
    const TwoDoubles r = Hfa(Vec3{1.5f, 2.5f, 3.5f}, 4.5f, q);
    NN_TEST_CHECK(std::strcmp(g_pWho, "boundary_test::Hfa") == 0);
    NN_TEST_CHECK(g_Args.vs == 0xf && g_Args.xs == 0x1);
    NN_TEST_CHECK(S(0) == 1.5f && S(1) == 2.5f && S(2) == 3.5f && S(3) == 4.5f);
    NN_TEST_CHECK(g_Args.x[0] == reinterpret_cast<u64>(&q));
    NN_TEST_CHECK(r.x == 7 && r.y == 8 && g_StackSize == 0);

    // above 16 bytes: a reference as it is, a value by a copy the caller makes; the result in the memory x8 names
    Reset();
    const Big in{1, 2, 3}, made{10, 20, 30};
    g_pIndirect = &made, g_IndirectSize = sizeof made;
    Big byValue{4, 5, 6};
    const Big out = MakeBig(in, byValue);
    NN_TEST_CHECK(g_Args.xs == (1u << 0 | 1u << 1 | 1u << 8) && g_Args.vs == 0);
    NN_TEST_CHECK(g_Args.x[0] == reinterpret_cast<u64>(&in));
    NN_TEST_CHECK(g_Args.x[1] != reinterpret_cast<u64>(&byValue));   // (a copy)
    NN_TEST_CHECK(out.a == 10 && out.b == 20 && out.c == 30);

    // the ninth whole number and after on the stack, 8 bytes a slot; a double still in d0
    Reset();
    g_Ret.x0 = 0x1234;
    const u64 sum = Many(1, 2, 3, 4, 5, 6, 7, 8, 0xdeadbeef, 0x1122334455667788, true, -2, 6.25);
    NN_TEST_CHECK(g_Args.xs == 0xff && g_Args.vs == 0x1 && D(0) == 6.25);
    for (int i = 0; i < 8; i++) NN_TEST_CHECK(g_Args.x[i] == u64(i + 1));
    NN_TEST_CHECK(g_StackSize == 32);
    NN_TEST_CHECK(At<u32>(0) == 0xdeadbeef && At<u64>(8) == 0x1122334455667788 && At<u8>(16) == 1);
    NN_TEST_CHECK(At<s8>(24) == -2);
    NN_TEST_CHECK(sum == 0x1234);

    // a 16-byte composite in x0-x1 (its bytes in order), narrow numbers in w2, w3; returned in x0-x1
    Reset();
    g_Ret.x0 = 77, g_Ret.x1 = 88;
    const Pair p = Swap(Pair{5, 6}, 200, -3);
    NN_TEST_CHECK(g_Args.xs == 0xf && static_cast<u32>(g_Args.x[0]) == 5 && g_Args.x[1] == 6);
    NN_TEST_CHECK(g_Args.x[2] == 200 && static_cast<u16>(g_Args.x[3]) == 0xfffd);
    NN_TEST_CHECK(p.a == 77 && p.b == 88);

    // HFAs that fill v0-v7; the next one does not fit: on the stack (C.3), and so is the float after it
    Reset();
    SetD(0, -1.0);
    const f64 spilled = Spill(Quad{1, 2, 3, 4}, Quad{5, 6, 7, 8}, Vec3{9, 10, 11}, 12);
    NN_TEST_CHECK(g_Args.vs == 0xff && g_Args.xs == 0);
    for (int i = 0; i < 8; i++) NN_TEST_CHECK(D(i) == f64(i + 1));
    NN_TEST_CHECK(g_StackSize == 32);
    NN_TEST_CHECK(At<f32>(0) == 9 && At<f32>(4) == 10 && At<f32>(8) == 11 && At<f32>(16) == 12);
    NN_TEST_CHECK(spilled == -1.0);

    // a class of 16 bytes that only its own alignas aligns: x1-x2
    Reset();
    Even(3, Wide{0xaa, 0xbb});
    NN_TEST_CHECK(g_Args.xs == 0x7 && g_Args.x[1] == 0xaa && g_Args.x[2] == 0xbb);
    // an __int128 from an even register (C.10): x2-x3, x1 left unset
    Reset();
    EvenNumber(3, static_cast<unsigned __int128>(0xbb) << 64 | 0xaa);
    NN_TEST_CHECK(g_Args.xs == (1u << 0 | 1u << 2 | 1u << 3) && g_Args.x[2] == 0xaa && g_Args.x[3] == 0xbb);

    // a composite that does not fit x7: on the stack, and no whole number after it in x7 (C.13)
    Reset();
    g_Ret.x0 = 0x100;   // (a bool is its lowest bit)
    const bool late = Late(1, 2, 3, 4, 5, 6, 7, Pair{8, 9}, 10);
    NN_TEST_CHECK(g_Args.xs == 0x7f && g_StackSize == 32);
    NN_TEST_CHECK(At<u32>(0) == 8 && At<u64>(8) == 9 && At<u32>(16) == 10);
    NN_TEST_CHECK(!late);

    // a member function: the object in x0
    Reset();
    g_Ret.x0 = 0xffffffff00000005;
    Object object;
    const u32 got = object.Get(4, 0.5f);
    NN_TEST_CHECK(g_Args.xs == 0x3 && g_Args.x[0] == reinterpret_cast<u64>(&object) && g_Args.x[1] == 4);
    NN_TEST_CHECK(g_Args.vs == 0x1 && S(0) == 0.5f && got == 5);

    // a replacement: whole numbers from x (w: the low 32 bits; a bool its low byte; s8 the low byte), a reference
    // from x, floats from v; a float result in s0, the rest of v0 zero
    Context c;
    std::memset(&c, 0xee, sizeof c);
    const Vec3 v{1, 2, 3};
    c.SetX(0, 0x0102030405060708), c.SetX(1, 0xffffffff00000009), c.SetX(2, 0x100), c.SetX(3, reinterpret_cast<u64>(&v));
    c.SetX(4, 0xfffffffffffffffe);
    c.SetV(0, 7.5f), c.SetV(1, 8.25);
    c.Enter<hos_v>(&hos_replace_test_replace);
    NN_TEST_CHECK(g_A == 0x0102030405060708 && g_B == 9 && g_C == 7.5f && !g_D && g_pV == &v && g_E == 8.25 && g_F == -2);
    NN_TEST_CHECK(c.GetV<f32>(0) == 2.5f && c.GetV<u64>(0) == std::bit_cast<u32>(2.5f) && c.v[0][1] == 0);

    // a result above 16 bytes: written to the memory x8 names; a 16-byte composite from x1-x2; one function for
    // two labels
    void (*const entries[])() = {&hos_replace_test_replace_big, &hos_replace_test_replace_big_b};
    for (auto* pEntry : entries) {
        Big filled{};
        c.SetX(0, 4), c.SetX(1, 0xaaaaaaaa00000005), c.SetX(2, 6), c.SetX(8, reinterpret_cast<u64>(&filled));
        c.Enter<void>(pEntry);
        NN_TEST_CHECK(filled.a == 4 && filled.b == 5 && filled.c == 6);
    }

    // arguments on the stack: at the call's SP (x31), 8-byte slots (a narrow one its low bits, a bool its lowest), a
    // reference as its address, a 16-byte composite its bytes, a large one's copy by its address; a double still in d0
    {
        const Pair byRef{1, 2};
        const Big big{10, 20, 30};
        alignas(16) u64 stack[6];
        stack[0] = 0xffffffff00000011;   // s0 (u32)
        stack[1] = 0xfe;                 // s1 (bool: the lowest bit, 0)
        stack[2] = 0x1ff;                // s2 (s8: -1)
        stack[3] = reinterpret_cast<u64>(&byRef);
        stack[4] = 0x44, stack[5] = 0x66;   // s4 (Pair: a in the low 4 bytes of the first word, b the second)
        alignas(16) u64 more[8];
        std::memcpy(more, stack, sizeof stack);
        more[6] = reinterpret_cast<u64>(&big);
        for (int i = 0; i < 8; i++) c.SetX(i, 100 + i);
        c.SetV(0, 6.5);
        c.SetX(31, reinterpret_cast<u64>(more));
        c.Enter(&hos_replace_test_replace_stack);
        NN_TEST_CHECK(g_Stacked[0] == 207 && g_Stacked[1] == 0x11 && g_Stacked[2] == 0 && g_Stacked[3] == u64(-1) && g_StackedD == 6.5);
        NN_TEST_CHECK(g_pStackedPair == &byRef && g_Stacked[4] == 0x44 && g_Stacked[5] == 0x66 && g_Stacked[6] == 30 && g_Stacked[7] == 30);
        NN_TEST_CHECK(c.GetX(0) == 0x55 && c.GetX(31) == reinterpret_cast<u64>(more));
    }

    // a member function: the object from x0; a w0 result zero-extended into x0
    Object counter;
    counter.value = 0xfffffff0;
    c.SetX(0, reinterpret_cast<u64>(&counter)), c.SetX(1, 0x7);
    c.Enter(&hos_replace_test_member);
    NN_TEST_CHECK(counter.value == 0xfffffff7 && c.GetX(0) == 0xfffffff7);

    // a const member; an overload by the declared types, its narrow parameters only their low bits (a bool its lowest);
    // a static member, no object; a virtual member as declared, not the object's override
    Patched patched;
    patched.value = 40;
    c.SetX(0, reinterpret_cast<u64>(&patched)), c.SetX(1, 0xffffffff00000002);
    c.Enter(&hos_replace_test_const);
    NN_TEST_CHECK(c.GetX(0) == 42 && patched.value == 40);
    c.SetX(0, reinterpret_cast<u64>(&patched)), c.SetX(1, 0xabcdef05), c.SetX(2, 0xfe), c.SetX(3, 0x77770003), c.SetX(4, 0x1ff);
    c.Enter(&hos_replace_test_overload);
    NN_TEST_CHECK(patched.value == 0x5 + 0 + (0x3u << 16) + 99 && c.GetX(0) == patched.value);
    c.SetX(0, reinterpret_cast<u64>(&patched)), c.SetX(1, 0x01), c.SetX(2, 0x3), c.SetX(3, 0), c.SetX(4, 0);
    c.Enter(&hos_replace_test_overload);
    NN_TEST_CHECK(patched.value == 0x1 + 0x1000 + 100);
    c.SetX(0, 0x123450007);
    c.Enter(&hos_replace_test_static);
    NN_TEST_CHECK(c.GetX(0) == 14);
    PatchedChild child;
    c.SetX(0, reinterpret_cast<u64>(&child));
    c.Enter(&hos_replace_test_virtual);
    NN_TEST_CHECK(c.GetX(0) == 1 && child.Kind() == 2);

    // a hook: Continue runs the game's body after it, the context as the call left it; Replace returns at once
    g_OrigRan = 0, g_Hook = engine::PatchResult::Continue;
    c.SetX(0, 0x1234);
    c.Enter(&hos_hook_test_hook);
    NN_TEST_CHECK(g_OrigRan == 1 && g_pHooked == reinterpret_cast<void*>(0x1234) && c.GetX(0) == 0x1234);
    g_OrigRan = 0, g_Hook = engine::PatchResult::Replace;
    c.Enter(&hos_hook_test_hook);
    NN_TEST_CHECK(g_OrigRan == 0);

    // a hook with a result: a Replace writes HookResult's value where the function returns it; a Continue leaves x0 to
    // the game's body
    g_OrigRan = 0, g_Hook = engine::PatchResult::Replace;
    c.SetX(0, 1);
    c.Enter(&hos_hook_test_hook_result);
    NN_TEST_CHECK(g_OrigRan == 0 && c.GetX(0) == 0x1122334455667789);
    g_Hook = engine::PatchResult::Continue;
    c.SetX(0, 1);
    c.Enter(&hos_hook_test_hook_result);
    NN_TEST_CHECK(g_OrigRan == 2 && c.GetX(0) == 1);

    // a wrap: its arguments from the context, its result written there; the original runs the game's body as a call
    // with the arguments the wrap chose, and gives its result back
    Reset();
    g_Ret.x0 = 40;
    c.SetX(0, 0xffffffff00000003), c.SetV(0, 1.5f);
    c.Enter(&hos_wrap_test_wrap);
    NN_TEST_CHECK(g_Fn == reinterpret_cast<uint64_t>(&hos_orig_test_wrap) && X(0) && g_Args.x[0] == 4 && V(0) && S(0) == 3.0f);
    NN_TEST_CHECK(c.GetX(0) == 41);
    // a member's: the object first; a result in memory, x8 the caller's to the wrap and the wrap's to the game's body
    {
        Reset();
        const Big fromGame{7, 8, 9};
        g_pIndirect = &fromGame, g_IndirectSize = sizeof fromGame;
        Wrapper wrapper;
        wrapper.value = 100;
        Big filled{};
        c.SetX(0, reinterpret_cast<u64>(&wrapper)), c.SetX(1, 5), c.SetX(8, reinterpret_cast<u64>(&filled));
        c.Enter<void>(&hos_wrap_test_wrap_member);
        NN_TEST_CHECK(g_Fn == reinterpret_cast<uint64_t>(&hos_orig_test_wrap_member) && g_Args.x[0] == reinterpret_cast<u64>(&wrapper));
        NN_TEST_CHECK(g_Args.x[1] == 6 && X(8) && g_Args.x[8] != reinterpret_cast<u64>(&filled));
        NN_TEST_CHECK(filled.a == 7 && filled.b == 8 && filled.c == 109);
        g_pIndirect = nullptr;
    }

    // a composite of 8 bytes: its bytes in x0; a class that is not trivially copyable: made in x8's memory
    c.SetX(0, 0xabcd00000007);
    c.Enter(&hos_replace_test_small);
    NN_TEST_CHECK(c.GetX(0) == (u64(7) << 32 | std::bit_cast<u32>(0.5f)));
    // a replacement's composite of 16 bytes: its bytes in x0 and x1
    c.SetX(0, 0xabcd00000009), c.SetX(1, ~u64(0));
    c.Enter<guest::WordPair>(&hos_replace_test_two_words);
    NN_TEST_CHECK(c.GetX(0) == (u64(9) << 32 | 1) && (c.GetX(1) & 0xffffffff) == 10);
    {
        alignas(Kept) unsigned char memory[sizeof(Kept)];
        std::memset(memory, 0xee, sizeof memory);
        c.SetX(0, 0x133), c.SetX(8, reinterpret_cast<u64>(memory));
        c.Enter<void>(&hos_replace_test_kept);
        NN_TEST_CHECK(memory[0] == 0x33 && memory[1] == 0 && memory[9] == 0x5a);
    }

    // a virtual function: the slot of the object's own vtable, the object in x0
    {
        const u64 table[4] = {0, 0, AddressOf<u64, 1>(), 0};
        Owner owner;
        owner.pVtable = table;
        Reset();
        g_Ret.x0 = 77;
        NN_TEST_CHECK(owner.Size(16, 2.0f) == 77);
        NN_TEST_CHECK(g_Fn == (AddressOf<u64, 1>()) && g_Args.x[0] == reinterpret_cast<u64>(&owner) && g_Args.x[1] == 16 && S(0) == 2.0f);
        NN_TEST_CHECK(g_pWho != nullptr && std::strcmp(g_pWho, "boundary_test::Owner::Size") == 0);
        // (devirtualized: the game's default in the slot runs libs' port, no call; another function runs as any slot's)
        u64 locking[4] = {0, 0, 0, reinterpret_cast<u64>(&f_test_default)};
        owner.pVtable = locking;
        Reset();
        owner.Lock();
        NN_TEST_CHECK(owner.locks == 1 && g_pWho == nullptr);
        locking[3] = AddressOf<void, 1>();
        owner.Lock();
        NN_TEST_CHECK(owner.locks == 1 && g_Fn == (AddressOf<void, 1>()) && g_Args.x[0] == reinterpret_cast<u64>(&owner));
        // (a class test: whether the slot holds the game's function)
        NN_TEST_CHECK(!owner.HasOwnLock());
        locking[3] = reinterpret_cast<u64>(&f_test_default);
        NN_TEST_CHECK(owner.HasOwnLock());
    }
    // a class of no known vtable (GUEST_CLASS()): the same calls of the object's own slots
    {
        const u64 table[5] = {0, AddressOf<void, 2>(), 0, 0, AddressOf<u64, 2>()};
        Stranger stranger;
        stranger.pVtable = table;
        Reset();
        int holder = 0;
        stranger.Draw(&holder, 3, 0.5f);
        NN_TEST_CHECK(g_Fn == (AddressOf<void, 2>()) && g_Args.x[0] == reinterpret_cast<u64>(&stranger) && g_Args.x[1] == reinterpret_cast<u64>(&holder));
        NN_TEST_CHECK(g_Args.x[2] == 3 && S(0) == 0.5f && std::strcmp(g_pWho, "boundary_test::Stranger::Draw") == 0);
        Reset();
        g_Ret.x0 = static_cast<u64>(-2);
        NN_TEST_CHECK(stranger.Count() == -2 && g_Fn == (AddressOf<u64, 2>()) && g_Args.x[0] == reinterpret_cast<u64>(&stranger) && !X(1));
    }
    // the SDK's functions: a member's and a static one's entries, a class of 4 bytes in and out, an argument on the stack
    {
        const char* volatile symbols[] = {&g_OpenSymbol, &g_ManySymbol};   // (referred to, so that the link needs them)
        NN_TEST_CHECK(symbols[0] != symbols[1]);
        Sdk sdk;
        sdk.opened = 1000;
        c.SetX(0, reinterpret_cast<u64>(&sdk)), c.SetX(1, reinterpret_cast<u64>("A")), c.SetX(2, 200), c.SetX(3, u64(-100)), c.SetV(0, 5.0f);
        c.Enter(&imp__ZNK13boundary_test3Sdk4OpenEPKcmlf);
        NN_TEST_CHECK(c.GetX(0) == 1000 + 65 + 200 - 100 + 5);
        c.SetX(0, 0xffffffff00000007);
        c.Enter(&imp_test_c_function);
        NN_TEST_CHECK(g_Closed == 7);
        c.SetX(0, 5), c.SetX(30, 0x80001000);
        c.Enter(&imp_test_c_caller);
        NN_TEST_CHECK(c.GetX(0) == 5 + 2ull * 0x80001000);
        c.SetX(0, 5);
        c.Enter(&hos_replace_test_caller);
        NN_TEST_CHECK(c.GetX(0) == 5 + 2ull * 0x80001000);
        const u64 stack[2] = {0xffffffff00000003, 0};
        for (int i = 0; i < 8; i++) c.SetX(i, i + 1);
        c.SetX(31, reinterpret_cast<u64>(stack));
        c.Enter(&imp__ZN13boundary_test7ManySdkEmmmmmmmmj);
        NN_TEST_CHECK(c.GetX(0) == (u64(1) << 32 | 8 << 16 | 3));
        // (an answer: libs' own call gets it too)
        NN_TEST_CHECK(Answered(9).value == 3 && IsAnswered());
    }
    // a supervisor call: its results in x0, x1 and x2, its handle in w2, the svc's address; one without either
    {
        uint64_t more[6] = {11, 12, 13, 14, 15, 16};
        const unsigned __int128 r01 = hos_svc_0x0E(1, 2, 0xffffffff00000003, 4, 5, 6, 7, 8, 0x81234568, more);
        NN_TEST_CHECK(u64(r01) == 4 && u64(r01 >> 64) == 0xfffffffe && more[0] == 0x7000000000000007 && more[1] == 12);
        NN_TEST_CHECK(g_SvcAddress == 0x81234568);
        hos_svc_0x2A(1, 2, 3, 4, 5, 6, 7, 8, 0, more);
        NN_TEST_CHECK(g_Flushes == 1 && more[1] == 12);
    }
    // a call through a code pointer: the code is the call's, the arguments from x0 and v0
    Reset();
    SetD(0, 2.25);
    NN_TEST_CHECK(RunCallback(engine::GuestCode{AddressOf<hos_v, 1>()}, 5, 1.5f) == 2.25);
    NN_TEST_CHECK(g_Fn == (AddressOf<hos_v, 1>()) && g_Args.x[0] == 5 && S(0) == 1.5f && !X(1) && std::strcmp(g_pWho, "boundary_test::RunCallback") == 0);

    return nn::test::g_Failures == 0 ? 0 : 1;
}
