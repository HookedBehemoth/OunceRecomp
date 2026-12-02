#pragma once

#include <bit>

#include "nn/types.h"

namespace sead {

/// The engine's random source (xorshift, 128 bits)
class Random {
public:
    u32 GetU32() {
        const u32 x = m_X ^ (m_X << 11);
        m_X = m_Y;
        m_Y = m_Z;
        m_Z = m_W;
        m_W = m_W ^ (m_W >> 19) ^ x ^ (x >> 8);
        return m_W;
    }
    /// [0, 1)
    f32 GetF32() { return std::bit_cast<f32>((GetU32() >> 9) | 0x3f800000u) - 1.0f; }

private:
    u32 m_X;
    u32 m_Y;
    u32 m_Z;
    u32 m_W;
};
static_assert(sizeof(Random) == 0x10);

}  // namespace sead
