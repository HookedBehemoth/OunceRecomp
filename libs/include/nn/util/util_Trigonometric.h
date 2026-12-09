#pragma once

#include "nn/types.h"
#include "nn/util/util_MathTypes.h"

namespace nn::util {

/// The sine and cosine by polynomial, as the effects' vector code computes them (SinCosEst has other coefficients)
void VectorSinCosEst(f32* pOutSin, f32* pOutCos, f32 radian);
/// The same for three angles in the vector unit's lanes (a tie of the turn rounds to even; the scalar form's away
/// from zero)
void VectorSinCosEst(Float3* pOutSin, Float3* pOutCos, const Float3& radian);
/// Its sine alone
f32 VectorSinEst(f32 radian);

/// The sine and cosine from a table of 256 angles, with straight lines between them
void SinCosSample(f32* pOutSin, f32* pOutCos, f32 radian);

}  // namespace nn::util
