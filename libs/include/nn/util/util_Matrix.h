#pragma once

#include "nn/util/util_MathTypes.h"

namespace nn::util {

bool MatrixInverse(MatrixRowMajor4x3f* pOutValue, const MatrixRowMajor4x3f& value);
bool MatrixInverse(MatrixRowMajor4x4f* pOutValue, const MatrixRowMajor4x4f& value);

void MatrixMultiply(MatrixColumnMajor4x3f* pOutValue, const MatrixColumnMajor4x3f& a, const MatrixColumnMajor4x3f& b);
/// The inverse; all zero (and false) when the determinant is 0
bool MatrixInverse(MatrixColumnMajor4x3f* pOutValue, const MatrixColumnMajor4x3f& value);
/// The inverse; all zero (and false) when the determinant is 0
bool MatrixInverse(MatrixColumnMajor4x4f* pOutValue, const MatrixColumnMajor4x4f& value);
/// a * b (b, affine, applied first)
void MatrixMultiply(MatrixColumnMajor4x4f* pOutValue, const MatrixColumnMajor4x4f& a, const MatrixColumnMajor4x3f& b);

void MatrixLookAtRightHanded(MatrixRowMajor4x3f* pOutValue, const Float3& eye, const Float3& at, const Float3& up);
void MatrixLookAtRightHanded(MatrixRowMajor4x3f* pOutValue, const Double3& eye, const Double3& at, const Float3& up);

// ---- Products, conversions and vector transforms --------------------------------------------------------------------
// The 4x3 matrices are affine: rows (row major) or columns (column major) 0..2 of the linear part, the translation in
// column 3 (row major) or column c[3] (column major); the missing row is (0, 0, 0, 1).

/// a * b (b applied first)
void MatrixMultiply(MatrixRowMajor4x3f* pOutValue, const MatrixRowMajor4x3f& a, const MatrixRowMajor4x3f& b);
void MatrixMultiply(MatrixRowMajor4x4f* pOutValue, const MatrixRowMajor4x4f& a, const MatrixRowMajor4x4f& b);
/// The 4x4 matrix of an affine 4x3 one
void MatrixMultiply(MatrixRowMajor4x4f* pOutValue, const MatrixRowMajor4x4f& a, const MatrixRowMajor4x3f& b);

void MatrixIdentity(MatrixRowMajor4x3f* pOutValue);
void MatrixIdentity(MatrixRowMajor4x4f* pOutValue);
void MatrixIdentity(MatrixColumnMajor4x3f* pOutValue);

/// The same matrix in the other storage order
void MatrixConvert(MatrixRowMajor4x3f* pOutValue, const MatrixColumnMajor4x3f& value);
void MatrixConvert(MatrixColumnMajor4x3f* pOutValue, const MatrixRowMajor4x3f& value);
void MatrixConvert(MatrixRowMajor4x4f* pOutValue, const MatrixRowMajor4x3f& value);
/// The 4x4 matrix of an affine 4x3 one: the columns' w 0, 0, 0 and 1 (f_814e6be0)
void MatrixConvert(MatrixColumnMajor4x4f* pOutValue, const MatrixColumnMajor4x3f& value);

void MatrixTranspose(MatrixRowMajor4x4f* pOutValue, const MatrixRowMajor4x4f& value);

/// m * (v, 1): a point
void VectorTransform(Float3* pOutValue, const Float3& v, const MatrixRowMajor4x3f& m);
void VectorTransform(Float3* pOutValue, const Float3& v, const MatrixColumnMajor4x3f& m);
/// m * v
void VectorTransform(Float4* pOutValue, const Float4& v, const MatrixRowMajor4x4f& m);
/// m * (v, 1) divided by its w: a point through a projection
void VectorTransformCoord(Float3* pOutValue, const Float3& v, const MatrixRowMajor4x4f& m);
/// m * (v, 0): a direction
void VectorTransformNormal(Float3* pOutValue, const Float3& v, const MatrixRowMajor4x3f& m);
void VectorTransformNormal(Float3* pOutValue, const Float3& v, const MatrixColumnMajor4x3f& m);

// ---- Axes -----------------------------------------------------------------------------------------------------------
// An axis is a column of the affine 4x3 matrix: X, Y and Z the linear part's columns, W the translation. Plain loads and
// stores, no arithmetic, so they are exact wherever the game reads or writes the three words itself.

inline void MatrixGetAxisX(Float3* pOutValue, const MatrixRowMajor4x3f& m) { *pOutValue = {m.m[0][0], m.m[1][0], m.m[2][0]}; }
inline void MatrixGetAxisY(Float3* pOutValue, const MatrixRowMajor4x3f& m) { *pOutValue = {m.m[0][1], m.m[1][1], m.m[2][1]}; }
inline void MatrixGetAxisZ(Float3* pOutValue, const MatrixRowMajor4x3f& m) { *pOutValue = {m.m[0][2], m.m[1][2], m.m[2][2]}; }
/// The translation
inline void MatrixGetAxisW(Float3* pOutValue, const MatrixRowMajor4x3f& m) { *pOutValue = {m.m[0][3], m.m[1][3], m.m[2][3]}; }
inline void MatrixSetAxisW(MatrixRowMajor4x3f* pOutValue, const Float3& v) {
    pOutValue->m[0][3] = v.x;
    pOutValue->m[1][3] = v.y;
    pOutValue->m[2][3] = v.z;
}

inline void MatrixGetAxisX(Float3* pOutValue, const MatrixColumnMajor4x3f& m) { *pOutValue = {m.c[0].x, m.c[0].y, m.c[0].z}; }
inline void MatrixGetAxisY(Float3* pOutValue, const MatrixColumnMajor4x3f& m) { *pOutValue = {m.c[1].x, m.c[1].y, m.c[1].z}; }
inline void MatrixGetAxisZ(Float3* pOutValue, const MatrixColumnMajor4x3f& m) { *pOutValue = {m.c[2].x, m.c[2].y, m.c[2].z}; }
/// The translation
inline void MatrixGetAxisW(Float3* pOutValue, const MatrixColumnMajor4x3f& m) { *pOutValue = {m.c[3].x, m.c[3].y, m.c[3].z}; }
inline void MatrixSetAxisW(MatrixColumnMajor4x3f* pOutValue, const Float3& v) {
    pOutValue->c[3].x = v.x;
    pOutValue->c[3].y = v.y;
    pOutValue->c[3].z = v.z;
}

}  // namespace nn::util
