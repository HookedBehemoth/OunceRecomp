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
// The operators work on the underlying integer. In a value (a = a | b, a & b, ~a) a field of the enum's type
// generates the same code as the integer it replaces; two forms do not:
//
//   - the compound assignments (a |= b) read and write the field through a reference, inside the operator. That
//     access does not carry the field's place in its struct for alias analysis, so the optimizer can keep less in
//     registers around it. Where the code must stay the same, write a = a | b.
//   - HasAny / HasAll / IsNone in a branch's condition: they are calls until the inliner runs, and the passes before
//     it shape the branch around the call. NN_UTIL_HAS_ANY is the same test without a call.
//
// No form of the operators changes either (always_inline, const, static, plain casts in place of ToUnderlying).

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

/// The value with the mask's bits set, or cleared
template <typename E>
    requires __is_enum(E)
constexpr E WithFlags(E value, E mask, bool on) {
    using U = __underlying_type(E);
    const U bits = ToUnderlying(value);
    const U bit = ToUnderlying(mask);
    return static_cast<E>(static_cast<U>((bits & ~bit) | (on ? bit : 0)));
}

}  // namespace nn::util

/// HasAny without a call, for a test in a branch's condition that must compile as the integer test would
#define NN_UTIL_HAS_ANY(value, mask)                                                                                   \
    ((static_cast<__underlying_type(__remove_cvref(decltype(value)))>(value) &                                          \
      static_cast<__underlying_type(__remove_cvref(decltype(value)))>(mask)) != 0)

/// HasAll without a call, the same way
#define NN_UTIL_HAS_ALL(value, mask)                                                                                   \
    ((static_cast<__underlying_type(__remove_cvref(decltype(value)))>(value) &                                          \
      static_cast<__underlying_type(__remove_cvref(decltype(value)))>(mask)) ==                                         \
     static_cast<__underlying_type(__remove_cvref(decltype(value)))>(mask))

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
