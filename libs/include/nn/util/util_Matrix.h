#pragma once

#include "nn/util/util_MathTypes.h"

namespace nn::util {

bool MatrixInverse(MatrixRowMajor4x3f* pOutValue, const MatrixRowMajor4x3f& value);
bool MatrixInverse(MatrixRowMajor4x4f* pOutValue, const MatrixRowMajor4x4f& value);

void MatrixMultiply(MatrixColumnMajor4x3f* pOutValue, const MatrixColumnMajor4x3f& a, const MatrixColumnMajor4x3f& b);
bool MatrixInverse(MatrixColumnMajor4x3f* pOutValue, const MatrixColumnMajor4x3f& value);

void MatrixLookAtRightHanded(MatrixRowMajor4x3f* pOutValue, const Float3& eye, const Float3& at, const Float3& up);
void MatrixLookAtRightHanded(MatrixRowMajor4x3f* pOutValue, const Double3& eye, const Double3& at, const Float3& up);

}  // namespace nn::util
