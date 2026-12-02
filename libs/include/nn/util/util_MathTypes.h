#pragma once

#include "nn/types.h"

namespace nn::util {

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

struct MatrixRowMajor4x3f {
    f32 m[3][4];
};
static_assert(sizeof(MatrixRowMajor4x3f) == 0x30);

struct MatrixRowMajor4x4f {
    f32 m[4][4];
};
static_assert(sizeof(MatrixRowMajor4x4f) == 0x40);

struct MatrixColumnMajor4x3f {
    Float4 c[4];
};
static_assert(sizeof(MatrixColumnMajor4x3f) == 0x40);

/// A full 4x4 matrix stored as its four columns (c[3] the translation column)
struct MatrixColumnMajor4x4f {
    Float4 c[4];
};
static_assert(sizeof(MatrixColumnMajor4x4f) == 0x40);

}  // namespace nn::util
