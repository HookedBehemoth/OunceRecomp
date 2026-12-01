#pragma once

#include "nn/util/util_Arithmetic.h"
#include "nn/util/util_MathTypes.h"

namespace nn::util {

inline f32 VectorDot(const Float3& a, const Float3& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

inline void VectorCross(Float3* pOut, const Float3& a, const Float3& b) {
    const f32 x = a.y * b.z - a.z * b.y;
    const f32 y = a.z * b.x - a.x * b.z;
    const f32 z = a.x * b.y - a.y * b.x;
    pOut->x = x;
    pOut->y = y;
    pOut->z = z;
}

inline void VectorSubtract(Float3* pOut, const Float3& a, const Float3& b) {
    pOut->x = a.x - b.x;
    pOut->y = a.y - b.y;
    pOut->z = a.z - b.z;
}

inline void VectorAdd(Float3* pOut, const Float3& a, const Float3& b) {
    pOut->x = a.x + b.x;
    pOut->y = a.y + b.y;
    pOut->z = a.z + b.z;
}

inline void VectorMultiply(Float3* pOut, const Float3& v, f32 scale) {
    pOut->x = v.x * scale;
    pOut->y = v.y * scale;
    pOut->z = v.z * scale;
}

/// a + (b - a) * t
inline void VectorLerp(Float3* pOut, const Float3& a, const Float3& b, f32 t) {
    pOut->x = a.x + (b.x - a.x) * t;
    pOut->y = a.y + (b.y - a.y) * t;
    pOut->z = a.z + (b.z - a.z) * t;
}

/// The smaller of each component
inline void VectorMinimum(Float3* pOut, const Float3& a, const Float3& b) {
    pOut->x = b.x < a.x ? b.x : a.x;
    pOut->y = b.y < a.y ? b.y : a.y;
    pOut->z = b.z < a.z ? b.z : a.z;
}

/// The larger of each component
inline void VectorMaximum(Float3* pOut, const Float3& a, const Float3& b) {
    pOut->x = a.x < b.x ? b.x : a.x;
    pOut->y = a.y < b.y ? b.y : a.y;
    pOut->z = a.z < b.z ? b.z : a.z;
}

inline f32 VectorLengthSquared(const Float3& v) {
    return VectorDot(v, v);
}

inline f32 VectorLength(const Float3& v) {
    return Sqrt(VectorDot(v, v));
}

inline f32 VectorDistance(const Float3& a, const Float3& b) {
    Float3 d;
    VectorSubtract(&d, a, b);
    return VectorLength(d);
}

inline f32 VectorDot(const Float4& a, const Float4& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
}

inline f32 VectorNormalize(Float3* pOut, const Float3& v) {
    constexpr f32 kUnitEpsilon = __builtin_bit_cast(f32, 0x29cccccdu);
    constexpr f32 kInf = __builtin_bit_cast(f32, 0x7f800000u);
    constexpr f32 kInfRescale = __builtin_bit_cast(f32, 0x1f13cd3bu);
    constexpr f32 kInfRescaleInv = __builtin_bit_cast(f32, 0x5fddb3d6u);

    f32 x = v.x;
    f32 y = v.y;
    f32 z = v.z;
    f32 len = Sqrt(x * x + y * y + z * z);
    if (len <= kUnitEpsilon) {
        pOut->x = 0.0f;
        pOut->y = 0.0f;
        pOut->z = 0.0f;
        return 0.0f;
    }

    f32 ret = len;
    if (len == kInf) {
        x *= kInfRescale;
        y *= kInfRescale;
        z *= kInfRescale;
        len = Sqrt(x * x + y * y + z * z);
        ret = len * kInfRescaleInv;
    }

    const f32 inv = 1.0f / len;
    pOut->x = inv * x;
    pOut->y = inv * y;
    pOut->z = inv * z;
    return ret;
}

}  // namespace nn::util
