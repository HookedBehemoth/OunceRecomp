#pragma once

#include "nn/types.h"

namespace nn::util {

// The round-ups and round-downs to an alignment, one family for libs (the lint allows no other: ounce/builder/src/lint/
// mod.rs). Each is in the value's own type, so a 32-bit value wraps and saturates in 32 bits as the game's does. An
// alignment is a power of two but where a name says Multiple.

/// x rounded up to a multiple of align, as (x + align - 1) & ~(align - 1): past the type's top it wraps (to 0); an align of
/// 0 gives 0
template <typename T>
constexpr T AlignUp(T x, usize align) {
    const usize mask = align - 1;
    return static_cast<T>((static_cast<usize>(x) + mask) & ~mask);
}
template <typename T>
T* AlignUp(T* p, usize align) {
    return reinterpret_cast<T*>(AlignUp(reinterpret_cast<usize>(p), align));
}

/// x rounded down to a multiple of align
template <typename T>
constexpr T AlignDown(T x, usize align) {
    return static_cast<T>(static_cast<usize>(x) & ~(align - 1));
}
template <typename T>
T* AlignDown(T* p, usize align) {
    return reinterpret_cast<T*>(AlignDown(reinterpret_cast<usize>(p), align));
}

template <typename T>
constexpr bool IsAligned(T x, usize align) {
    return (static_cast<usize>(x) & (align - 1)) == 0;
}

/// x (unsigned) rounded up to a multiple of align, the type's largest multiple where the next one would pass its top (the
/// pools' sizes in whole pages)
template <typename T>
constexpr T AlignUpSaturated(T x, usize align) {
    const T largest = AlignDown(static_cast<T>(~T{0}), align);
    if (IsAligned(x, align)) return x;
    return x < largest ? static_cast<T>(AlignDown(x, align) + align) : largest;
}

/// x rounded up to a multiple of any multiple, as (x + multiple - 1) / multiple * multiple (it wraps past the top); a
/// multiple of 0 leaves x
template <typename T>
constexpr T AlignUpToMultiple(T x, T multiple) {
    return multiple == 0 ? x : static_cast<T>((x + multiple - 1) / multiple * multiple);
}

/// x (unsigned) rounded up to a multiple of any multiple: x where it is one, else the next one, the type's largest where
/// that would pass its top; a multiple of 0 gives 0 (of any x but 0)
template <typename T>
constexpr T AlignUpToMultipleSaturated(T x, T multiple) {
    T count = multiple != 0 ? x / multiple : 0;
    if (x - count * multiple == 0) return x;
    ++count;
    T product = 0;
    if (__builtin_mul_overflow(count, multiple, &product)) count = multiple != 0 ? static_cast<T>(~T{0}) / multiple : 0;
    return static_cast<T>(count * multiple);
}

template <typename T>
constexpr T DivideUp(T x, T y) {
    return (x + y - 1) / y;
}

inline s32 CountLeadingZeros(u32 value) {
    if (value == 0) return 32;
#if defined(__GNUC__) || defined(__clang__)
    return __builtin_clz(value);
#else
    s32 n = 0;
    while ((value & 0x80000000u) == 0) {
        value <<= 1;
        ++n;
    }
    return n;
#endif
}

template <typename T>
class ArrayView {
public:
    constexpr ArrayView() : m_pData(nullptr), m_Count(0) {}
    constexpr ArrayView(T* pData, usize count) : m_pData(pData), m_Count(count) {}

    constexpr T* data() const { return m_pData; }
    constexpr usize size() const { return m_Count; }
    constexpr bool empty() const { return m_Count == 0; }

    constexpr T& operator[](usize index) const { return m_pData[index]; }
    constexpr T* begin() const { return m_pData; }
    constexpr T* end() const { return m_pData + m_Count; }

private:
    T* m_pData;
    usize m_Count;
};

}  // namespace nn::util
