// The boundary's bodies against AAPCS64: the bodies of boundary_fixture.h's GUEST_CALL declarations, written by ounce
// tool boundary as hrhost's are (libs/meson.build), run against a stand-in for the call (hos_guest_call) that keeps
// the registers and the stack it is given and answers with the result a case sets
#include <cstring>

#include "boundary_fixture.h"
#include "hos_guest.h"
#include "spine_calls.h"
#include "test_harness.h"

using namespace boundary_test;

namespace {
const char* g_pWho = nullptr;
HosGuestArgs g_Args = {};
alignas(16) unsigned char g_Stack[256] = {};
u32 g_StackSize = 0;
HosGuestRet g_Ret = {};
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
void SetS(int reg, f32 f) { std::memcpy(g_Ret.v[reg], &f, sizeof f); }
void SetD(int reg, f64 d) { std::memcpy(g_Ret.v[reg], &d, sizeof d); }
}  // namespace

namespace hrhost {
void CountCall(CallKind, const char*, uint64_t) {}
}  // namespace hrhost

extern "C" {
void hos_guest_call(const char* pWho, uint64_t, const HosGuestArgs* pArgs, const void* pStack, uint32_t stackSize, HosGuestRet* pRet) {
    g_pWho = pWho;
    g_Args = *pArgs;
    g_StackSize = stackSize;
    if (stackSize != 0) std::memcpy(g_Stack, pStack, stackSize);
    if (g_pIndirect != nullptr) std::memcpy(reinterpret_cast<void*>(pArgs->x[8]), g_pIndirect, g_IndirectSize);
    *pRet = g_Ret;
}
// (the lifted functions the bodies name; the stand-in runs none)
void f_test_hfa(GuestContext*) {}
void f_test_big(GuestContext*) {}
void f_test_stack(GuestContext*) {}
void f_test_pair(GuestContext*) {}
void f_test_spill(GuestContext*) {}
void f_test_even(GuestContext*) {}
void f_test_late(GuestContext*) {}
void f_test_method(GuestContext*) {}
}

int main() {
    // an HFA in s0-s2, a float after it in s3, a reference in x0; the HFA result from s0-s2
    Reset();
    SetS(0, 7.0f), SetS(1, 8.0f), SetS(2, 9.0f);
    const Quad q{1, 2, 3, 4};
    const Vec3 r = Hfa(Vec3{1.5f, 2.5f, 3.5f}, 4.5f, q);
    NN_TEST_CHECK(std::strcmp(g_pWho, "test_hfa") == 0);
    NN_TEST_CHECK(g_Args.vs == 0xf && g_Args.xs == 0x1);
    NN_TEST_CHECK(S(0) == 1.5f && S(1) == 2.5f && S(2) == 3.5f && S(3) == 4.5f);
    NN_TEST_CHECK(g_Args.x[0] == reinterpret_cast<u64>(&q));
    NN_TEST_CHECK(r.x == 7.0f && r.y == 8.0f && r.z == 9.0f && g_StackSize == 0);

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

    // a 16-byte aligned composite from an even register (C.9): x2-x3, x1 left unset
    Reset();
    Even(3, Wide{0xaa, 0xbb});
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

    return nn::test::g_Failures == 0 ? 0 : 1;
}
