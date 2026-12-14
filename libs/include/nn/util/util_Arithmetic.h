#pragma once

#include "nn/types.h"

namespace nn::util {

inline f32 Abs(f32 x) {
    return x < 0.0f ? -x : x;
}

/// A division as AArch64's sdiv does it: by 0 it gives 0
inline s32 DivideOrZero(s32 value, s32 divisor) {
    return divisor != 0 ? value / divisor : 0;
}

f32 Sqrt(f32 x);
f32 Log(f32 x);
f32 Exp(f32 x);
f32 Pow(f32 x, f32 y);
void SinCos(f32* pOutSin, f32* pOutCos, f32 radian);
void SinCosEst(f32* pOutSin, f32* pOutCos, f32 radian);
f32 Tan(f32 radian);
// The hardware's 8-bit reciprocal estimate, and that estimate refined by two Newton steps (the SDK's vector divide)
f32 ReciprocalEst(f32 x);
f32 VectorReciprocal(f32 x);
// The hardware's 8-bit reciprocal square root estimate, and that estimate refined by two Newton steps
f32 ReciprocalSqrtEst(f32 x);
f32 VectorReciprocalSqrt(f32 x);

}  // namespace nn::util
