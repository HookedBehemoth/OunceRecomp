#pragma once

#include "nn/types.h"

namespace nn::util {

/// The sine and cosine by polynomial, as the effects' vector code computes them (SinCosEst has other coefficients)
void VectorSinCosEst(f32* pOutSin, f32* pOutCos, f32 radian);

/// The sine and cosine from a table of 256 angles, with straight lines between them
void SinCosSample(f32* pOutSin, f32* pOutCos, f32 radian);

}  // namespace nn::util
