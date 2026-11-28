#pragma once

#include "nn/types.h"

namespace nn::util {

template <typename T>
constexpr T AlignUp(T x, usize align) {
    const usize mask = align - 1;
    return static_cast<T>((static_cast<usize>(x) + mask) & ~mask);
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
