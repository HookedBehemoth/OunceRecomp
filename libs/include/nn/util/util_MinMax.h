#pragma once

#include <initializer_list>

// std::min, std::max and std::clamp without <algorithm> (22,000 lines that every translation unit read for these
// three): the same comparisons in the same order, so the same results, NaN and equal arguments included. The first
// of two equal arguments is the one returned, as the standard's.
namespace nn::util {

template <class T>
[[nodiscard]] constexpr const T& Min(const T& a, const T& b) {
    return b < a ? b : a;
}

template <class T>
[[nodiscard]] constexpr const T& Max(const T& a, const T& b) {
    return a < b ? b : a;
}

/// The largest of the values, the first of equal ones (std::max of a list: std::max_element's walk)
template <class T>
[[nodiscard]] constexpr T Max(std::initializer_list<T> values) {
    const T* pLargest = values.begin();
    for (const T* p = pLargest + 1; p < values.end(); ++p) {
        if (*pLargest < *p) pLargest = p;
    }
    return *pLargest;
}

template <class T>
[[nodiscard]] constexpr const T& Clamp(const T& value, const T& low, const T& high) {
    return value < low ? low : high < value ? high : value;
}

}  // namespace nn::util
