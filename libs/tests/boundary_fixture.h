#pragma once
// The boundary generator's cases (ounce tool boundary; libs/meson.build writes their bodies, test_boundary.cpp checks
// where each call puts its arguments and finds its result, AAPCS64). The labels name no game function: the test
// defines each f_<label> itself

#include "engine/engine_Boundary.h"
#include "guest/guest_Context.h"
#include "nn/types.h"

namespace boundary_test {

struct Vec3 {   // a homogeneous aggregate of three floats
    f32 x, y, z;
};
struct Quad {   // of four doubles
    f64 a, b, c, d;
};
struct Big {    // a composite above 16 bytes: by a copy the caller makes, and returned through x8
    u64 a, b, c;
};
struct Pair {   // 16 bytes: two general registers
    u32 a;
    u64 b;
};
struct alignas(16) Wide {   // 16-byte aligned: from an even register
    u64 lo, hi;
};

GUEST_CALL(test_hfa) Vec3 Hfa(Vec3 v, f32 k, const Quad& q);
GUEST_CALL(test_big) Big MakeBig(const Big& in, Big copy);
GUEST_CALL(test_stack) u64 Many(u64 a0, u64 a1, u64 a2, u64 a3, u64 a4, u64 a5, u64 a6, u64 a7, u32 s0, u64 s1, bool b, s8 c, f64 d);
GUEST_CALL(test_pair) Pair Swap(Pair p, u8 n, s16 m);
GUEST_CALL(test_spill) f64 Spill(Quad a, Quad b, Vec3 c, f32 e);
GUEST_CALL(test_even) void Even(u32 a, Wide w);
GUEST_CALL(test_late) bool Late(u64 a0, u64 a1, u64 a2, u64 a3, u64 a4, u64 a5, u64 a6, Pair p, u32 after);

struct Object {
    GUEST_CALL(test_method) u32 Get(u32 index, f32 scale) const;
    GUEST_REPLACE(test_member) u32 Add(u32 more);
    u32 value = 0;
};

// A game class's virtual functions: the object holds the game's vtable first, and the body calls what its slot holds; a
// devirtualized one runs libs' port when the slot holds the game's default (f_test_default)
struct GUEST_CLASS(vt_test_owner) Owner {
    GUEST_VIRTUAL(0x10) u64 Size(u32 align, f32 scale) const;
    GUEST_VIRTUAL_DEFAULT(0x18, test_default, OwnLock) void Lock();
    GUEST_VIRTUAL_IS(0x18, test_default) bool HasOwnLock() const;
    void OwnLock() { locks++; }
    const u64* pVtable = nullptr;
    u32 locks = 0;
};

// A game class of no known vtable (GUEST_CLASS(), unchecked): its virtual functions called as any class's, nothing checks
// the slots
struct GUEST_CLASS() Stranger {
    GUEST_VIRTUAL(0x8) void Draw(void* pHolder, u32 view, f32 scale);
    GUEST_VIRTUAL(0x20) s32 Count() const;
    const u64* pVtable = nullptr;
};

// A call through a code pointer the game keeps: the code first, then the arguments from x0 and v0
GUEST_CODE(test_code) f64 RunCallback(engine::GuestCode code, u32 a, f32 b);

// The patches: their entries (hos_replace_<label>, hos_hook_<label>) read the arguments from a game call's context and
// write the result there; test_boundary.cpp defines the functions and calls the entries with a stand-in context
GUEST_REPLACE(test_replace) f32 Replaced(u64 a, u32 b, f32 c, bool d, const Vec3& v, f64 e, s8 f);
GUEST_REPLACE(test_replace_big) GUEST_REPLACE(test_replace_big_b) Big ReplacedBig(u64 a, Pair p);
// (arguments past x7 and v7: read from the guest's stack at the call's SP, each in a slot of 8 bytes or more; a large
// composite's copy by its address there)
GUEST_REPLACE(test_replace_stack) u64 ReplacedStack(u64 a0, u64 a1, u64 a2, u64 a3, u64 a4, u64 a5, u64 a6, u64 a7, u32 s0, bool s1, s8 s2, const Pair& s3, f64 d, Pair s4, Big s5);
GUEST_HOOK(test_hook) engine::PatchResult Hooked(void* p);
GUEST_HOOK(test_hook_result) engine::PatchResult HookedResult(u32 a, engine::HookResult<u64>& result);

// A wrap runs in the game function's place and calls its body (hos_orig_<label>) through the original, as a call, with
// the arguments it chooses: a function, and a member whose result is in memory at x8
GUEST_WRAP(test_wrap) u64 Wrapped(u32 a, f32 b, engine::Original<u64(u32, f32)> original);
struct Wrapper {
    GUEST_WRAP(test_wrap_member) Big Around(u64 a, engine::Original<Big(Wrapper*, u64)> original);
    u64 value = 0;
};

// A result of 8 bytes of a float and a whole number: one register, x0
struct Choice {
    f32 scale;
    u32 state;
};
GUEST_REPLACE(test_small) Choice Choose(u32 state);
// A replacement's result of 16 bytes: two registers, x0 and x1
struct TwoWords {
    u64 first;
    u32 second;
};
GUEST_REPLACE(test_two_words) TwoWords MakeTwoWords(u32 seed);
// A result of a class that is not trivially copyable: the C++ ABI returns it in memory at x8, whatever its size
struct Kept {
    Kept() = default;
    Kept(const Kept& other);
    u8 bytes[10] = {};
};
GUEST_REPLACE(test_kept) Kept MakeKept(u8 first);

// (members as libs declares them: const, an overload, static, virtual; narrow parameters read as AAPCS64 defines them)
struct Patched {
    GUEST_REPLACE(test_const) u32 Peek(u32 more) const;
    GUEST_REPLACE(test_overload) u32 Pick(u8 small, bool flag, u16 mid, s8 tiny);
    u32 Pick(u32 big);   // (not the patched one: the entry calls the overload of the declared types)
    GUEST_REPLACE(test_static) static u32 Twice(u16 half);
    GUEST_REPLACE(test_virtual) virtual u32 Kind() const;
    virtual ~Patched() = default;
    u32 value = 0;
};
struct PatchedChild : Patched {
    u32 Kind() const override;
};

// The SDK's functions, by the declaration's own symbol or the one given (their entries imp_<symbol>), one answered with
// a constant, and a supervisor call as the console's wrapper declares it (hos_svc_<number>)
struct Handle {   // a class of 4 bytes, as nn::Result is
    u32 value;
};
struct Sdk {
    GUEST_REPLACE_SDK() Handle Open(const char* pName, u64 size, s64 offset, f32 scale) const;
    GUEST_REPLACE_SDK(test_c_function, clobbers("a reason, (with) marks")) static void Close(Handle handle);
    /// (who calls it, and the frames above: no arguments of the function's)
    GUEST_REPLACE_SDK(test_c_caller) static u64 Trace(u32 a, guest::CallFrames frames);
    u64 opened = 0;
};
GUEST_REPLACE(test_caller) u64 ReplacedForCaller(u32 a, guest::ReturnAddress caller);
GUEST_REPLACE_SDK(sdk(19, 20)) u64 ManySdk(u64 a0, u64 a1, u64 a2, u64 a3, u64 a4, u64 a5, u64 a6, u64 a7, u32 s0);
GUEST_ANSWER_SDK(3, "a test's") Handle Answered(u32 a);
GUEST_ANSWER_SDK(1, "a test's", sdk(22)) bool IsAnswered();
GUEST_SVC(0x0E) Handle CoreMask(engine::SvcOut<s32>& core, engine::SvcOut<u64>& mask, Handle thread, engine::SvcAddress address);
GUEST_SVC(0x2A) void Flush();

}  // namespace boundary_test
