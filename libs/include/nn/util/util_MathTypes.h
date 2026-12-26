#pragma once

#include "nn/types.h"

namespace nn::util {

struct MatrixRowMajor4x4f;
struct MatrixColumnMajor4x3f;
struct MatrixColumnMajor4x4f;

struct Float2 {
    f32 x;
    f32 y;
};
static_assert(sizeof(Float2) == 0x8);

struct Float3 {
    f32 x;
    f32 y;
    f32 z;
};
static_assert(sizeof(Float3) == 0xc);

struct Double3 {
    f64 x;
    f64 y;
    f64 z;
};
static_assert(sizeof(Double3) == 0x18);

struct Float4 {
    f32 x;
    f32 y;
    f32 z;
    f32 w;
};
static_assert(sizeof(Float4) == 0x10);

/// An affine matrix by rows: the linear part in columns 0..2, the translation in column 3
struct MatrixRowMajor4x3f {
    f32 m[3][4];

    Float3 GetAxisX() const { return {m[0][0], m[1][0], m[2][0]}; }
    Float3 GetAxisY() const { return {m[0][1], m[1][1], m[2][1]}; }
    Float3 GetAxisZ() const { return {m[0][2], m[1][2], m[2][2]}; }
    Float3 GetTranslation() const { return {m[0][3], m[1][3], m[2][3]}; }
    void SetTranslation(const Float3& v) {
        m[0][3] = v.x;
        m[1][3] = v.y;
        m[2][3] = v.z;
    }

    static MatrixRowMajor4x3f Identity();
    MatrixColumnMajor4x3f ToColumnMajor() const;
    /// The 4x4 matrix: the last row (0, 0, 0, 1)
    MatrixRowMajor4x4f ToRowMajor4x4() const;
    /// Its rotation's quaternion (x, y, z, w; sead's: from the largest of the four squares' estimates)
    Float4 ToQuaternion() const;
    /// The rotation of a unit quaternion, the translation zero (sead's, products rounded as the game's)
    static MatrixRowMajor4x3f FromQuaternion(const Float4& q);
    /// The rotation between its and the other's at t, their quaternions slerped; the translation zero (sead's
    /// Matrix34 slerp, gsys::SlerpMatrixRotation)
    MatrixRowMajor4x3f SlerpRotation(const MatrixRowMajor4x3f& to, f32 t) const;
};
static_assert(sizeof(MatrixRowMajor4x3f) == 0x30);

struct MatrixRowMajor4x4f {
    f32 m[4][4];

    static MatrixRowMajor4x4f Identity();
    MatrixRowMajor4x4f Transposed() const;
};
static_assert(sizeof(MatrixRowMajor4x4f) == 0x40);

/// An affine matrix by columns: c[0..2] the linear part, c[3] the translation (each column's w unused)
struct MatrixColumnMajor4x3f {
    Float4 c[4];

    Float3 GetAxisX() const { return {c[0].x, c[0].y, c[0].z}; }
    Float3 GetAxisY() const { return {c[1].x, c[1].y, c[1].z}; }
    Float3 GetAxisZ() const { return {c[2].x, c[2].y, c[2].z}; }
    Float3 GetTranslation() const { return {c[3].x, c[3].y, c[3].z}; }
    void SetTranslation(const Float3& v) {
        c[3].x = v.x;
        c[3].y = v.y;
        c[3].z = v.z;
    }

    static MatrixColumnMajor4x3f Identity();
    MatrixRowMajor4x3f ToRowMajor() const;
    /// The 4x4 matrix: the columns' w 0, 0, 0 and 1 (f_814e6be0)
    MatrixColumnMajor4x4f ToColumnMajor4x4() const;
};
static_assert(sizeof(MatrixColumnMajor4x3f) == 0x40);

/// A full 4x4 matrix stored as its four columns (c[3] the translation column)
struct MatrixColumnMajor4x4f {
    Float4 c[4];
};
static_assert(sizeof(MatrixColumnMajor4x4f) == 0x40);

}  // namespace nn::util
