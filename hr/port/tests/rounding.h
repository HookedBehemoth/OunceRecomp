// Test support for the libs/ variants: how far single-precision rounding can move a result. A Rounded is a value (in
// double) and a bound on the error of the single-precision computation, whichever of its multiply-adds are fused (a
// fused one drops a rounding the bound counts). Run the function's formulas on it: the engine's result and libs' must
// both lie within `error` of `value`.
#pragma once

#include <cmath>
#include <limits>

#include "nn/util/util_Matrix.h"

namespace rounding {

inline constexpr double unit = 0x1p-24;          // a single-precision operation's relative error
inline constexpr double smallest = 0x1p-149;     // and its absolute error for a denormal result

struct Rounded {
    double value = 0, error = 0;
    Rounded() = default;
    Rounded(double v) : value(v) {}
    Rounded(double v, double e) : value(v), error(e + unit * (std::fabs(v) + e) + smallest) {}
    double Largest() const { return std::fabs(value) + error; }
    /// x is a possible result
    bool Holds(float x) const { return std::fabs(x - value) <= error; }
};
inline Rounded operator-(const Rounded& a) {
    Rounded r = a;
    r.value = -r.value;
    return r;
}
inline Rounded operator+(const Rounded& a, const Rounded& b) { return {a.value + b.value, a.error + b.error}; }
inline Rounded operator-(const Rounded& a, const Rounded& b) { return {a.value - b.value, a.error + b.error}; }
inline Rounded operator*(const Rounded& a, const Rounded& b) {
    return {a.value * b.value, std::fabs(a.value) * b.error + std::fabs(b.value) * a.error + a.error * b.error};
}
inline Rounded operator/(const Rounded& a, const Rounded& b) {
    const double lowest = std::fabs(b.value) - b.error;
    if (!(lowest > 0)) return {a.value, std::numeric_limits<double>::infinity()};
    const double v = a.value / b.value;
    return {v, (a.error + std::fabs(v) * b.error) / lowest};
}

/// nn::util::MatrixInverse's formulas
inline void Inverse(Rounded out[3][4], const Rounded (&value)[3][4]) {
    const auto m = [&](int r, int c) { return value[r][c]; };
    const Rounded c00 = m(1, 1) * m(2, 2) - m(1, 2) * m(2, 1);
    const Rounded c01 = m(1, 2) * m(2, 0) - m(1, 0) * m(2, 2);
    const Rounded c02 = m(1, 0) * m(2, 1) - m(1, 1) * m(2, 0);
    const Rounded invDet = Rounded(1.0) / (m(0, 0) * c00 + m(0, 1) * c01 + m(0, 2) * c02);
    out[0][0] = c00 * invDet;
    out[0][1] = (m(0, 2) * m(2, 1) - m(0, 1) * m(2, 2)) * invDet;
    out[0][2] = (m(0, 1) * m(1, 2) - m(0, 2) * m(1, 1)) * invDet;
    out[1][0] = c01 * invDet;
    out[1][1] = (m(0, 0) * m(2, 2) - m(0, 2) * m(2, 0)) * invDet;
    out[1][2] = (m(0, 2) * m(1, 0) - m(0, 0) * m(1, 2)) * invDet;
    out[2][0] = c02 * invDet;
    out[2][1] = (m(0, 1) * m(2, 0) - m(0, 0) * m(2, 1)) * invDet;
    out[2][2] = (m(0, 0) * m(1, 1) - m(0, 1) * m(1, 0)) * invDet;
    for (int r = 0; r < 3; r++) out[r][3] = -(out[r][0] * m(0, 3) + out[r][1] * m(1, 3) + out[r][2] * m(2, 3));
}
inline void Inverse(Rounded out[3][4], const nn::util::MatrixRowMajor4x3f& value) {
    Rounded in[3][4];
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 4; c++) in[r][c] = double(value.m[r][c]);
    Inverse(out, in);
}
inline void Inverse(Rounded out[4][4], const nn::util::MatrixRowMajor4x4f& value) {
    const auto m = [&](int r, int c) { return Rounded(double(value.m[r][c])); };
    const auto minor = [&](int r0, int r1, int a, int b) { return m(r0, a) * m(r1, b) - m(r1, a) * m(r0, b); };
    const Rounded s0 = minor(0, 1, 0, 1), s1 = minor(0, 1, 0, 2), s2 = minor(0, 1, 0, 3);
    const Rounded s3 = minor(0, 1, 1, 2), s4 = minor(0, 1, 1, 3), s5 = minor(0, 1, 2, 3);
    const Rounded c0 = minor(2, 3, 0, 1), c1 = minor(2, 3, 0, 2), c2 = minor(2, 3, 0, 3);
    const Rounded c3 = minor(2, 3, 1, 2), c4 = minor(2, 3, 1, 3), c5 = minor(2, 3, 2, 3);
    const Rounded invDet = Rounded(1.0) / (s0 * c5 - s1 * c4 + s2 * c3 + s3 * c2 - s4 * c1 + s5 * c0);
    const auto dot = [&](const Rounded& a, const Rounded& x, const Rounded& b, const Rounded& y, const Rounded& c, const Rounded& z) {
        return (a * x - b * y + c * z) * invDet;
    };
    out[0][0] = dot(m(1, 1), c5, m(1, 2), c4, m(1, 3), c3);
    out[0][1] = dot(-m(0, 1), c5, -m(0, 2), c4, -m(0, 3), c3);
    out[0][2] = dot(m(3, 1), s5, m(3, 2), s4, m(3, 3), s3);
    out[0][3] = dot(-m(2, 1), s5, -m(2, 2), s4, -m(2, 3), s3);
    out[1][0] = dot(-m(1, 0), c5, -m(1, 2), c2, -m(1, 3), c1);
    out[1][1] = dot(m(0, 0), c5, m(0, 2), c2, m(0, 3), c1);
    out[1][2] = dot(-m(3, 0), s5, -m(3, 2), s2, -m(3, 3), s1);
    out[1][3] = dot(m(2, 0), s5, m(2, 2), s2, m(2, 3), s1);
    out[2][0] = dot(m(1, 0), c4, m(1, 1), c2, m(1, 3), c0);
    out[2][1] = dot(-m(0, 0), c4, -m(0, 1), c2, -m(0, 3), c0);
    out[2][2] = dot(m(3, 0), s4, m(3, 1), s2, m(3, 3), s0);
    out[2][3] = dot(-m(2, 0), s4, -m(2, 1), s2, -m(2, 3), s0);
    out[3][0] = dot(-m(1, 0), c3, -m(1, 1), c1, -m(1, 2), c0);
    out[3][1] = dot(m(0, 0), c3, m(0, 1), c1, m(0, 2), c0);
    out[3][2] = dot(-m(3, 0), s3, -m(3, 1), s1, -m(3, 2), s0);
    out[3][3] = dot(m(2, 0), s3, m(2, 1), s1, m(2, 2), s0);
}

}  // namespace rounding
