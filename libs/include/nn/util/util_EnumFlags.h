#pragma once

#include "nn/types.h"

// Bit operators for an enum class of flags. Opt in after the enum, in its namespace (not in a class: an enum of a
// class's flags goes before the class):
//
//     enum class DrawFlag : u32 { Hidden = 1u << 0, Lit = 1u << 1 };
//     NN_UTIL_ENUM_FLAGS(DrawFlag)
//
//     flags |= DrawFlag::Lit;
//     if (nn::util::HasAny(flags, DrawFlag::Hidden | DrawFlag::Lit)) ...
//
// The operators work on the underlying integer, so a field of the enum's type generates the same code as the integer
// it replaces.

namespace nn::util {

/// The enum's value as its underlying integer
template <typename E>
    requires __is_enum(E)
constexpr __underlying_type(E) ToUnderlying(E value) {
    return static_cast<__underlying_type(E)>(value);
}

/// Whether any of the mask's bits are set
template <typename E>
    requires __is_enum(E)
constexpr bool HasAny(E value, E mask) {
    return (ToUnderlying(value) & ToUnderlying(mask)) != 0;
}

/// Whether all of the mask's bits are set
template <typename E>
    requires __is_enum(E)
constexpr bool HasAll(E value, E mask) {
    return (ToUnderlying(value) & ToUnderlying(mask)) == ToUnderlying(mask);
}

/// No bit set
template <typename E>
    requires __is_enum(E)
constexpr bool IsNone(E value) {
    return ToUnderlying(value) == 0;
}

}  // namespace nn::util

#define NN_UTIL_ENUM_FLAGS(E)                                                                                          \
    [[maybe_unused]] constexpr E operator|(E a, E b) {                                                                 \
        return static_cast<E>(::nn::util::ToUnderlying(a) | ::nn::util::ToUnderlying(b));                              \
    }                                                                                                                  \
    [[maybe_unused]] constexpr E operator&(E a, E b) {                                                                 \
        return static_cast<E>(::nn::util::ToUnderlying(a) & ::nn::util::ToUnderlying(b));                              \
    }                                                                                                                  \
    [[maybe_unused]] constexpr E operator^(E a, E b) {                                                                 \
        return static_cast<E>(::nn::util::ToUnderlying(a) ^ ::nn::util::ToUnderlying(b));                              \
    }                                                                                                                  \
    [[maybe_unused]] constexpr E operator~(E a) {                                                                      \
        return static_cast<E>(static_cast<__underlying_type(E)>(~::nn::util::ToUnderlying(a)));                        \
    }                                                                                                                  \
    [[maybe_unused]] constexpr E& operator|=(E& a, E b) { return a = a | b; }                                          \
    [[maybe_unused]] constexpr E& operator&=(E& a, E b) { return a = a & b; }                                          \
    [[maybe_unused]] constexpr E& operator^=(E& a, E b) { return a = a ^ b; }
