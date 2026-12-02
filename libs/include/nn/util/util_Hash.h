#pragma once

#include <cstring>

#include "nn/types.h"

namespace nn::util {

// ---- CRC-32 (ISO-HDLC, polynomial 0x04c11db7) and CRC-32C (Castagnoli, polynomial 0x1edc6f41) ---------------------
//
// The update functions take and return the running register without the initial or final inversion, like the AArch64
// crc32b / crc32x and crc32cb / crc32cx instructions the engine's hashes compile to. A whole hash starts from
// Crc32InitialValue and inverts at the end (see CalculateCrc32).

namespace detail {
constexpr u32 ReverseBits(u32 value) {
    u32 out = 0;
    for (s32 i = 0; i < 32; ++i) {
        out |= ((value >> i) & 1u) << (31 - i);
    }
    return out;
}
}  // namespace detail

/// The polynomials in the reflected (LSB-first) form the update loops use.
constexpr u32 Crc32Polynomial = detail::ReverseBits(0x04c11db7u);
constexpr u32 Crc32cPolynomial = detail::ReverseBits(0x1edc6f41u);
static_assert(Crc32Polynomial == 0xedb88320u);
constexpr u32 Crc32InitialValue = 0xffffffffu;

namespace detail {
constexpr u32 UpdateCrcBits(u32 crc, u64 data, s32 bitCount, u32 polynomial) {
    for (s32 i = 0; i < bitCount; ++i) {
        const bool carry = ((crc ^ static_cast<u32>(data >> i)) & 1u) != 0;
        crc = (crc >> 1) ^ (carry ? polynomial : 0u);
    }
    return crc;
}
}  // namespace detail

/// crc32b: one byte into the CRC-32 register
constexpr u32 UpdateCrc32(u32 crc, u8 data) { return detail::UpdateCrcBits(crc, data, 8, Crc32Polynomial); }
/// crc32x: eight bytes (little endian) into the CRC-32 register
constexpr u32 UpdateCrc32(u32 crc, u64 data) { return detail::UpdateCrcBits(crc, data, 64, Crc32Polynomial); }
/// crc32cb: one byte into the CRC-32C register
constexpr u32 UpdateCrc32c(u32 crc, u8 data) { return detail::UpdateCrcBits(crc, data, 8, Crc32cPolynomial); }
/// crc32cx: eight bytes (little endian) into the CRC-32C register
constexpr u32 UpdateCrc32c(u32 crc, u64 data) { return detail::UpdateCrcBits(crc, data, 64, Crc32cPolynomial); }

/// The bytes into the CRC-32 register
inline u32 UpdateCrc32(u32 crc, const void* pData, usize size) {
    const auto* p = static_cast<const u8*>(pData);
    for (usize i = 0; i < size; ++i) {
        crc = UpdateCrc32(crc, p[i]);
    }
    return crc;
}

/// The CRC-32 of the bytes (zlib's crc32)
inline u32 CalculateCrc32(const void* pData, usize size) {
    return ~UpdateCrc32(Crc32InitialValue, pData, size);
}

/// The CRC-32 of a NUL-terminated string's characters
inline u32 CalculateCrc32(const char* pString) {
    return CalculateCrc32(pString, std::strlen(pString));
}

// ---- MurmurHash3 (x86, 32-bit) ------------------------------------------------------------------------------------

inline u32 CalculateMurmur3Hash32(const void* pData, usize size, u32 seed) {
    const auto* p = static_cast<const u8*>(pData);
    const u32 c1 = 0xcc9e2d51u;
    const u32 c2 = 0x1b873593u;
    const auto mix = [](u32 k) {
        k *= c1;
        k = (k << 15) | (k >> 17);
        return k * c2;
    };

    u32 h = seed;
    usize i = 0;
    for (; i + 4 <= size; i += 4) {
        const u32 k = static_cast<u32>(p[i]) | (static_cast<u32>(p[i + 1]) << 8) | (static_cast<u32>(p[i + 2]) << 16) |
                      (static_cast<u32>(p[i + 3]) << 24);
        h ^= mix(k);
        h = ((h << 13) | (h >> 19)) * 5u + 0xe6546b64u;
    }

    const usize rest = size - i;
    if (rest != 0) {
        u32 k = p[i];
        if (rest >= 2) k |= static_cast<u32>(p[i + 1]) << 8;
        if (rest >= 3) k |= static_cast<u32>(p[i + 2]) << 16;
        h ^= mix(k);
    }

    h ^= static_cast<u32>(size);
    h ^= h >> 16;
    h *= 0x85ebca6bu;
    h ^= h >> 13;
    h *= 0xc2b2ae35u;
    return h ^ (h >> 16);
}

inline u32 CalculateMurmur3Hash32(const char* pString, u32 seed) {
    return CalculateMurmur3Hash32(pString, std::strlen(pString), seed);
}

// ---- MurmurHash64A ------------------------------------------------------------------------------------------------

inline u64 CalculateMurmurHash64A(const void* pData, usize size, u64 seed) {
    constexpr u64 Multiplier = 0xc6a4a7935bd1e995ull;
    const auto* p = static_cast<const u8*>(pData);
    const auto read = [p](usize offset, usize count) {
        u64 value = 0;
        for (usize i = 0; i < count; ++i) value |= static_cast<u64>(p[offset + i]) << (8 * i);
        return value;
    };

    u64 h = seed ^ (size * Multiplier);
    usize i = 0;
    for (; i + 8 <= size; i += 8) {
        u64 k = read(i, 8) * Multiplier;
        k ^= k >> 47;
        h = (h ^ (k * Multiplier)) * Multiplier;
    }
    if (i != size) h = (h ^ read(i, size - i)) * Multiplier;
    h ^= h >> 47;
    h *= Multiplier;
    return h ^ (h >> 47);
}

// ---- FarmHash (farmhashuo) ----------------------------------------------------------------------------------------

/// FarmHash's 64-bit hash (farmhashuo::Hash64, seeds 81 and 0) of more than 64 bytes: the engine's f_812bb500, which
/// has only the long-input path (its callers hash fixed blocks, NnVfx3ViewParam's 0x200 bytes). size must be > 64.
u64 CalculateFarmHash64(const void* pData, usize size);

/// FarmHash's 64-bit hash of any size (farmhashxo::Hash64): the engine's hash of effect channel names
u64 CalculateFarmHashXo64(const void* pData, usize size);

}  // namespace nn::util
