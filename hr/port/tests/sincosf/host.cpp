// Host side of the sincosf test: hr/port/math/sincosf.cpp over the same inputs; prints what arm.cpp prints except the
// deviation lines (the count line is 0).
#include "port/math/sincosf.h"
#include <bit>
#include <cstdint>
#include <cstdio>
using u32 = uint32_t; using u64 = uint64_t;
static u64 mix(u64 h, u32 v) { h ^= v; h *= 0x100000001b3ull; return h; }
static void pr(u64 v) { std::printf("%016llx\n", (unsigned long long)v); }
int main() {
    u64 h = 0xcbf29ce484222325ull; u32 i = 0;
    do {
        float s, c; hr::port::math::math_sincosf(std::bit_cast<float>(i), &s, &c);
        h = mix(mix(h, std::bit_cast<u32>(s)), std::bit_cast<u32>(c));
        if ((i & 0x0fffffffu) == 0x0fffffffu) pr(h);
    } while (++i != 0);
    pr(h); pr(0);
    const u32 k[] = {0,0x80000000u,1u,0x80000001u,0x007fffffu,0x00800000u,0x39800000u,0x3f490fdbu,0x3f800000u,0x42f00000u,0x42effffeu,0x7f7fffffu,0xff7fffffu,0x7f800000u,0xff800000u,0x7fc00000u,0x7f800001u,0xffc00001u};
    for (u32 x : k) { float s, c; hr::port::math::math_sincosf(std::bit_cast<float>(x), &s, &c);
        pr(((u64)x << 32) | std::bit_cast<u32>(s)); pr(((u64)x << 32) | std::bit_cast<u32>(c)); }
}
