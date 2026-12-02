// How far libs' float curve may be from the engine's. The engine fuses a multiplication with the addition after it (one
// rounding), libs rounds both; a rounding is at most u = 2^-24 of the number. Both see the same frame and the same t (the
// frames' arithmetic is exact: curves.py). t is in [0, 1].
//  Not cached, K the largest raw key, value M <= 4 K: cubic c3 t t t is rounded 5 times by libs, 3 times by the engine: 8 u M
//  scale and offset are 2 and 1 more on M |scale| + |offset|: together 11 u (M |scale| + |offset| + |delta| repeats).
//  Cached, V the largest value, W the largest slope, d the longest key distance: a value is off by 3 u V (product and sum /
//  fused), a slope by 3 u W; a difference of two values by 10 u V; with Q = 6 V + 3 d W the cubic's factors by
//  30 + 18 u V + 30 u d W <= 10 u Q; the sum of both polynomials' roundings (8 u (V + d W + 2 Q)) and the factors' errors
//  (3 u V + 5 u d W + 20 u Q) and the move's sum: 48 u (Q + |move|). Word keys need no scale: step and linear ones are exact
//  (the engine does not fuse there).
#pragma once
#include <algorithm>
#include <cmath>

#include "agl/agl_TexResMgr.h"

namespace curve_bound {
using Curve = agl::ResAnimCurve;
constexpr double u = 0x1p-24 * (1 + 1e-5);   // (second order terms)

struct Bound { float result, value, change; };
inline double turns(const Curve& c, float frame) {
    const double d = double(c.endFrame) - c.startFrame;
    return 1 + std::max({0.0, (c.startFrame - double(frame)) / d, (double(frame) - c.startFrame) / d});
}
template <class T> double largest(const void* p, int first, int count, int step) {
    double m = 0;
    for (int i = 0; i < count; i++) m = std::max(m, std::fabs(double(static_cast<const T*>(p)[first + i * step])));
    return m;
}
template <class T> double raw(const Curve& c) {
    const int n = c.GetCurveType() == Curve::CurveType_Cubic ? 4 * c.keyCount : c.GetCurveType() == Curve::CurveType_Linear ? 2 * c.keyCount : int(c.endFrame - c.startFrame) + 2;
    return largest<T>(c.pKeys, 0, n, 1);
}
inline Bound get(const Curve& c, float frame) {
    const auto type = c.GetCurveType();
    const auto key = c.GetKeyType();
    if (!c.IsValueCached()) {
        const double k = key == Curve::KeyType_Word ? raw<float>(c) : key == Curve::KeyType_Half ? raw<int16_t>(c) : raw<int8_t>(c);
        return {float(11 * u * (4 * k * std::fabs(c.resultScale) + std::fabs(c.resultOffset) + std::fabs(c.resultDelta) * (turns(c, frame) + 1))), 0, 0};
    }
    const double move = std::fabs(c.cachedDelta) * turns(c, frame);
    const bool word = key == Curve::KeyType_Word || type == Curve::CurveType_BakedFloat, cubic = type == Curve::CurveType_Cubic;
    if (word && !cubic) return {0, 0, 0};
    const double full = key == Curve::KeyType_Half ? 65535 : 255;
    double v = full * std::fabs(c.valueScale) + std::fabs(c.valueOffset), w = 0, d = 0;
    if (cubic) {
        const auto* p = static_cast<const float*>(c.pKeys);
        if (word) v = largest<float>(p, 0, c.keyCount, 2), w = largest<float>(p, 1, c.keyCount, 2);
        else w = full * std::fabs(p[0]) + std::fabs(p[1]);
        d = c.endFrame - c.startFrame;
    }
    const double q = 6 * v + 3 * d * w;
    return {float(48 * u * (q + move)), float(word ? 0 : 3 * u * v), float(10 * u * q)};
}
}  // namespace curve_bound
