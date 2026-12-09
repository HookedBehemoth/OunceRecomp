#pragma once
// The boundary generator's cases (ounce tool boundary; libs/meson.build writes their bodies, test_boundary.cpp checks
// where each call puts its arguments and finds its result, AAPCS64). The labels name no game function: the test
// defines each f_<label> itself

#include "engine/engine_Boundary.h"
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
    u32 value = 0;
};

}  // namespace boundary_test
