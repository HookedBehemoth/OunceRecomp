#pragma once

#include "nn/types.h"

namespace nn::util {

inline f32 Abs(f32 x) {
    return x < 0.0f ? -x : x;
}

f32 Sqrt(f32 x);
f32 Log(f32 x);
f32 Exp(f32 x);
f32 Pow(f32 x, f32 y);
void SinCos(f32* pOutSin, f32* pOutCos, f32 radian);
void SinCosEst(f32* pOutSin, f32* pOutCos, f32 radian);
f32 Tan(f32 radian);

}  // namespace nn::util
