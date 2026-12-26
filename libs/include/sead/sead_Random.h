#pragma once

#include <bit>

#include "engine/engine_Boundary.h"
#include "nn/types.h"

namespace sead {

/// The engine's random source (xorshift, 128 bits)
class Random {
public:
    Random() = default;
    explicit Random(u32 seed) {
        m_X = Scramble(seed) + 1;
        m_Y = Scramble(m_X) + 2;
        m_Z = Scramble(m_Y) + 3;
        m_W = Scramble(m_Z) + 4;
    }

    /// Seeded from the system's tick
    GUEST_REPLACE() void Init();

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
    static u32 Scramble(u32 x) { return (x ^ (x >> 30)) * 0x6c078965u; }

    u32 m_X;
    u32 m_Y;
    u32 m_Z;
    u32 m_W;
};
static_assert(sizeof(Random) == 0x10);

}  // namespace sead
