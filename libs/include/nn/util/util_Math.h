#pragma once

// The <cmath> functions the libraries use, without <cmath> (17,000 lines in libstdc++ for a handful of functions):
// each one the compiler's built-in, as the standard library's own overloads are, so the code is the same:
// - a float argument stays a float (the f built-in), a double a double;
// - an integer argument is taken as a double, and arguments of mixed types as the type of their sum (a float and a
//   double: a double), as the standard's templates do; long double has no overload, so it does not compile;
// - fma is the fused multiply-add, as std::fma (the build turns contraction off: no other expression becomes one).
// The engine's own approximations (nn::util::Sqrt, Exp, Pow, the SDK's) are in util_Arithmetic.h; these are the C
// library's functions.
namespace nn::util::math {

namespace detail {

template <class T>
struct Promote {
    using Type = T;
};
template <class T>
    requires(__is_integral(T))
struct Promote<T> {
    using Type = double;
};
template <class... T>
using Promoted = decltype((typename Promote<T>::Type() + ...));

template <class T>
concept Arithmetic = __is_arithmetic(T);
template <class T>
concept Integral = __is_integral(T);

}  // namespace detail

// (float and double, and an integer as a double)
#define NN_UTIL_MATH_UNARY(name)                                                                      \
    [[nodiscard]] inline float name(float x) { return __builtin_##name##f(x); }                       \
    [[nodiscard]] inline double name(double x) { return __builtin_##name(x); }                        \
    template <detail::Integral T>                                                                     \
    [[nodiscard]] inline double name(T x) { return __builtin_##name(static_cast<double>(x)); }

// (and two arguments of mixed types as the type of their sum)
#define NN_UTIL_MATH_BINARY(name)                                                                     \
    [[nodiscard]] inline float name(float x, float y) { return __builtin_##name##f(x, y); }           \
    [[nodiscard]] inline double name(double x, double y) { return __builtin_##name(x, y); }           \
    template <detail::Arithmetic A, detail::Arithmetic B>                                             \
    [[nodiscard]] inline detail::Promoted<A, B> name(A x, B y) {                                      \
        using R = detail::Promoted<A, B>;                                                             \
        static_assert(__is_same(R, float) || __is_same(R, double), "no long double");                 \
        return name(static_cast<R>(x), static_cast<R>(y));                                            \
    }

NN_UTIL_MATH_UNARY(sqrt)
NN_UTIL_MATH_UNARY(fabs)
NN_UTIL_MATH_UNARY(floor)
NN_UTIL_MATH_UNARY(ceil)
NN_UTIL_MATH_UNARY(trunc)
NN_UTIL_MATH_UNARY(round)
NN_UTIL_MATH_UNARY(nearbyint)
NN_UTIL_MATH_UNARY(sin)
NN_UTIL_MATH_UNARY(cos)
NN_UTIL_MATH_UNARY(tan)
NN_UTIL_MATH_UNARY(asin)
NN_UTIL_MATH_UNARY(acos)
NN_UTIL_MATH_UNARY(atan)
NN_UTIL_MATH_UNARY(exp)
NN_UTIL_MATH_UNARY(exp2)
NN_UTIL_MATH_UNARY(log)
NN_UTIL_MATH_UNARY(log10)

NN_UTIL_MATH_BINARY(fmax)
NN_UTIL_MATH_BINARY(fmin)
NN_UTIL_MATH_BINARY(fmod)
NN_UTIL_MATH_BINARY(pow)
NN_UTIL_MATH_BINARY(atan2)
NN_UTIL_MATH_BINARY(copysign)

#undef NN_UTIL_MATH_UNARY
#undef NN_UTIL_MATH_BINARY

[[nodiscard]] inline float fma(float x, float y, float z) {
    return __builtin_fmaf(x, y, z);
}
[[nodiscard]] inline double fma(double x, double y, double z) {
    return __builtin_fma(x, y, z);
}
template <detail::Arithmetic A, detail::Arithmetic B, detail::Arithmetic C>
[[nodiscard]] inline detail::Promoted<A, B, C> fma(A x, B y, C z) {
    using R = detail::Promoted<A, B, C>;
    static_assert(__is_same(R, float) || __is_same(R, double), "no long double");
    return fma(static_cast<R>(x), static_cast<R>(y), static_cast<R>(z));
}

[[nodiscard]] inline long lround(float x) {
    return __builtin_lroundf(x);
}
[[nodiscard]] inline long lround(double x) {
    return __builtin_lround(x);
}

[[nodiscard]] inline float ldexp(float x, int exponent) {
    return __builtin_ldexpf(x, exponent);
}
[[nodiscard]] inline double ldexp(double x, int exponent) {
    return __builtin_ldexp(x, exponent);
}

// std::abs: of a float its magnitude (fabs), of an integer the integer's
[[nodiscard]] inline float abs(float x) {
    return __builtin_fabsf(x);
}
[[nodiscard]] inline double abs(double x) {
    return __builtin_fabs(x);
}
[[nodiscard]] inline int abs(int x) {
    return __builtin_abs(x);
}
[[nodiscard]] inline long abs(long x) {
    return __builtin_labs(x);
}
[[nodiscard]] inline long long abs(long long x) {
    return __builtin_llabs(x);
}

// (of a float or a double only: an integer argument is ambiguous)
[[nodiscard]] inline bool isnan(float x) {
    return __builtin_isnan(x);
}
[[nodiscard]] inline bool isnan(double x) {
    return __builtin_isnan(x);
}
[[nodiscard]] inline bool isinf(float x) {
    return __builtin_isinf(x);
}
[[nodiscard]] inline bool isinf(double x) {
    return __builtin_isinf(x);
}
[[nodiscard]] inline bool isfinite(float x) {
    return __builtin_isfinite(x);
}
[[nodiscard]] inline bool isfinite(double x) {
    return __builtin_isfinite(x);
}

}  // namespace nn::util::math
