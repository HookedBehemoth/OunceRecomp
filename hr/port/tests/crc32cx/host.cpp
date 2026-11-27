// host side of arm.c: the same inputs through hr/port/draw/shape_draw_state.cpp's crc32cx
#include <cstdint>
#include <cstdio>
#include "port/draw/shape_draw_state.h"
// the port file's hooks, unused here
void hr::port::draw::shape_handle_release(int32_t*) {}
void hr::port::draw::shape_draw_state_local_init(uint8_t*) {}
using u32 = uint32_t; using u64 = uint64_t;
static inline u64 mix(u64 h, u32 v) { h ^= v; h *= 0x100000001b3ull; return h; }
static inline u64 rng(u64* s) { *s ^= *s << 13; *s ^= *s >> 7; *s ^= *s << 17; return *s; }
static u32 op(u32 c, u64 v) { return hr::port::draw::crc32cx(c, v); }
int main() {
    u64 h = 0xcbf29ce484222325ull, s = 0x9e3779b97f4a7c15ull;
    for (u32 k = 0; k < 50000000u; k++) {
        u64 v = rng(&s); u32 c = (k & 1) ? 0xffffffffu : (u32)rng(&s);
        if ((k & 7) == 2) v = (u64)1 << (k % 64);
        if ((k & 15) == 5) v = 0;
        if ((k & 15) == 7) v = ~0ull;
        h = mix(h, op(c, v));
    }
    std::printf("%016llx\n", (unsigned long long)h);
    u32 a = op(0xffffffffu, 0), b = op(0xffffffffu, 0x123456789abcdef0ull), c = op(0, 1);
    std::printf("%016llx\n%016llx\n", (unsigned long long)(((u64)a << 32) | b), (unsigned long long)c);
}
