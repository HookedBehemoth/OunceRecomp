#pragma once

#include <bit>

#include "nn/types.h"

namespace nn::util {

/// An IEEE 754 binary16 value as stored in vertex and image data. Converts to and from f32 with round to nearest even;
/// infinities and NaNs are kept.
class Float16 {
public:
    Float16() = default;
    explicit Float16(f32 value) : m_Bits(std::bit_cast<u16>(static_cast<_Float16>(value))) {}

    static Float16 FromBits(u16 bits) {
        Float16 h;
        h.m_Bits = bits;
        return h;
    }

    u16 GetBits() const { return m_Bits; }
    operator f32() const { return static_cast<f32>(std::bit_cast<_Float16>(m_Bits)); }

private:
    u16 m_Bits = 0;
};
static_assert(sizeof(Float16) == 0x2);

inline f32 ConvertFloat16ToFloat32(u16 bits) {
    return Float16::FromBits(bits);
}

inline u16 ConvertFloat32ToFloat16(f32 value) {
    return Float16(value).GetBits();
}

}  // namespace nn::util
