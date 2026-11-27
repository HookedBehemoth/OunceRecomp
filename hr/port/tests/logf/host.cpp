// Host side of the logf test: hr/port/math/logf.cpp over the same inputs, same output format as arm.c.
#include "port/math/logf.h"
#include <bit>
#include <cstdint>
#include <cstdio>
using u32 = uint32_t; using u64 = uint64_t;
static u64 mix(u64 h, u32 v) { h ^= v; h *= 0x100000001b3ull; return h; }
static u32 ev(u32 x) { return std::bit_cast<u32>(hr::port::math::math_logf(std::bit_cast<float>(x))); }
int main() {
    u64 h = 0xcbf29ce484222325ull; u32 i = 0;
    do { h = mix(h, ev(i)); if ((i & 0x0fffffffu) == 0x0fffffffu) std::printf("%016llx\n", (unsigned long long)h); } while (++i != 0);
    std::printf("%016llx\n", (unsigned long long)h);
    const u32 c[] = {0x3f800000u,0,0x80000000u,0x7f800000u,0xff800000u,0x7fc00000u,0x7f800001u,0xffc00001u,0xbf800000u,1u,0x007fffffu,0x00800000u,0x3f7fffffu,0x3f800001u,0x40000000u};
    for (u32 k : c) std::printf("%016llx\n", (unsigned long long)(((u64)k << 32) | ev(k)));
}
