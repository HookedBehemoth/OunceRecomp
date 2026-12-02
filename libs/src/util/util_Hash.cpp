#include "nn/util/util_Hash.h"

#include <cstring>
#include <utility>

namespace nn::util {

namespace {

// FarmHash's constants and helpers (farmhash.cc)
constexpr u64 K2 = 0x9ae16a3b2f90404full;

u64 Fetch64(const u8* p) {
    u64 value;
    std::memcpy(&value, p, sizeof(value));
    return value;
}

u64 Rotate(u64 value, s32 shift) {
    return shift == 0 ? value : (value >> shift) | (value << (64 - shift));
}

u64 ShiftMix(u64 value) {
    return value ^ (value >> 47);
}

u64 HashLen16(u64 u, u64 v, u64 mul) {
    u64 a = (u ^ v) * mul;
    a ^= a >> 47;
    u64 b = (v ^ a) * mul;
    b ^= b >> 47;
    return b * mul;
}

u64 H(u64 x, u64 y, u64 mul, s32 r) {
    u64 a = (x ^ y) * mul;
    a ^= a >> 47;
    const u64 b = (y ^ a) * mul;
    return Rotate(b, r) * mul;
}

std::pair<u64, u64> WeakHashLen32WithSeeds(const u8* p, u64 a, u64 b) {
    const u64 w = Fetch64(p);
    const u64 x = Fetch64(p + 8);
    const u64 y = Fetch64(p + 16);
    const u64 z = Fetch64(p + 24);
    a += w;
    b = Rotate(b + a + z, 21);
    const u64 c = a;
    a += x;
    a += y;
    b += Rotate(a, 44);
    return {a + z, b + c};
}

}  // namespace

u64 CalculateFarmHash64(const void* pData, usize size) {
    const u8* s = static_cast<const u8*>(pData);
    const u64 seed0 = 81;
    const u64 seed1 = 0;

    // 64 bytes of state: u, v, w, x, y and z
    u64 x = seed0;
    u64 y = seed1 * K2 + 113;
    u64 z = ShiftMix(y * K2) * K2;
    std::pair<u64, u64> v = {seed0, seed1};
    std::pair<u64, u64> w = {0, 0};
    u64 u = x - z;
    x *= K2;
    const u64 mul = K2 + (u & 0x82);

    // (the loop leaves 1 to 64 bytes, hashed as the last 64)
    const u8* end = s + ((size - 1) / 64) * 64;
    const u8* last64 = end + ((size - 1) & 63) - 63;
    do {
        const u64 a0 = Fetch64(s);
        const u64 a1 = Fetch64(s + 8);
        const u64 a2 = Fetch64(s + 16);
        const u64 a3 = Fetch64(s + 24);
        const u64 a4 = Fetch64(s + 32);
        const u64 a5 = Fetch64(s + 40);
        const u64 a6 = Fetch64(s + 48);
        const u64 a7 = Fetch64(s + 56);
        x += a0 + a1;
        y += a2;
        z += a3;
        v.first += a4;
        v.second += a5 + a1;
        w.first += a6;
        w.second += a7;

        x = Rotate(x, 26);
        x *= 9;
        y = Rotate(y, 29);
        z *= mul;
        v.first = Rotate(v.first, 33);
        v.second = Rotate(v.second, 30);
        w.first ^= x;
        w.first *= 9;
        z = Rotate(z, 32);
        z += w.second;
        w.second += z;
        z *= 9;
        std::swap(u, y);

        z += a0 + a6;
        v.first += a2;
        v.second += a3;
        w.first += a4;
        w.second += a5 + a6;
        x += a1;
        y += a7;

        y += v.first;
        v.first += x - y;
        v.second += w.first;
        w.first += v.second;
        w.second += x - y;
        x += w.second;
        w.second = Rotate(w.second, 34);
        std::swap(u, z);
        s += 64;
    } while (s != end);

    // the remainder
    s = last64;
    u *= 9;
    v.second = Rotate(v.second, 28);
    v.first = Rotate(v.first, 20);
    w.first += (size - 1) & 63;
    u += y;
    y += u;
    x = Rotate(y - x + v.first + Fetch64(s + 8), 37) * mul;
    y = Rotate(y ^ v.second ^ Fetch64(s + 48), 42) * mul;
    x ^= w.second * 9;
    y += v.first + Fetch64(s + 40);
    z = Rotate(z + w.first, 33) * mul;
    v = WeakHashLen32WithSeeds(s, v.second * mul, x + w.first);
    w = WeakHashLen32WithSeeds(s + 32, z + w.second, y + Fetch64(s + 16));
    return H(HashLen16(v.first + x, w.first ^ y, mul) + z - u, H(v.second + y, w.second + z, K2, 30) ^ x, K2, 31);
}

}  // namespace nn::util
