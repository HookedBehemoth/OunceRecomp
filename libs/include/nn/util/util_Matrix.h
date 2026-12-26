#pragma once

#include "nn/util/util_MathTypes.h"

namespace nn::util {

bool MatrixInverse(MatrixRowMajor4x3f* pOutValue, const MatrixRowMajor4x3f& value);
bool MatrixInverse(MatrixRowMajor4x4f* pOutValue, const MatrixRowMajor4x4f& value);

MatrixColumnMajor4x3f MatrixMultiply(const MatrixColumnMajor4x3f& a, const MatrixColumnMajor4x3f& b);
/// The inverse; all zero (and false) when the determinant is 0
bool MatrixInverse(MatrixColumnMajor4x3f* pOutValue, const MatrixColumnMajor4x3f& value);
/// The inverse; all zero (and false) when the determinant is 0
bool MatrixInverse(MatrixColumnMajor4x4f* pOutValue, const MatrixColumnMajor4x4f& value);
/// a * b (b, affine, applied first)
MatrixColumnMajor4x4f MatrixMultiply(const MatrixColumnMajor4x4f& a, const MatrixColumnMajor4x3f& b);

void MatrixLookAtRightHanded(MatrixRowMajor4x3f* pOutValue, const Float3& eye, const Float3& at, const Float3& up);
void MatrixLookAtRightHanded(MatrixRowMajor4x3f* pOutValue, const Double3& eye, const Double3& at, const Float3& up);
/// The same by the unit vector from the target to the eye
void MatrixLookAlongRightHanded(MatrixRowMajor4x3f* pOutValue, const Double3& eye, const Float3& back, const Float3& up);

// ---- Products and vector transforms (identity, conversions and transposes are the matrix types' members) --------------------------------------------------------------------
// The 4x3 matrices are affine: rows (row major) or columns (column major) 0..2 of the linear part, the translation in
// column 3 (row major) or column c[3] (column major); the missing row is (0, 0, 0, 1).

/// a * b (b applied first)
MatrixRowMajor4x3f MatrixMultiply(const MatrixRowMajor4x3f& a, const MatrixRowMajor4x3f& b);
MatrixRowMajor4x4f MatrixMultiply(const MatrixRowMajor4x4f& a, const MatrixRowMajor4x4f& b);
/// The 4x4 matrix of an affine 4x3 one
MatrixRowMajor4x4f MatrixMultiply(const MatrixRowMajor4x4f& a, const MatrixRowMajor4x3f& b);
/// The same, each element the first product, the next two added each in one rounding, then a's w column (agl's
/// immediate shapes; MatrixMultiply adds the w column first)
MatrixRowMajor4x4f MatrixMultiplyFusedWLast(const MatrixRowMajor4x4f& a, const MatrixRowMajor4x3f& b);
MatrixRowMajor4x3f MatrixMultiplyFusedWLast(const MatrixRowMajor4x3f& a, const MatrixRowMajor4x3f& b);

/// m * (v, 1): a point
Float3 VectorTransform(const Float3& v, const MatrixRowMajor4x3f& m);
Float3 VectorTransform(const Float3& v, const MatrixColumnMajor4x3f& m);
/// m * v
Float4 VectorTransform(const Float4& v, const MatrixRowMajor4x4f& m);
/// m * (v, 1) divided by its w: a point through a projection
Float3 VectorTransformCoord(const Float3& v, const MatrixRowMajor4x4f& m);
/// m * (v, 0): a direction
Float3 VectorTransformNormal(const Float3& v, const MatrixRowMajor4x3f& m);
Float3 VectorTransformNormal(const Float3& v, const MatrixColumnMajor4x3f& m);

}  // namespace nn::util
