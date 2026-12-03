#include "nn/util/util_Matrix.h"

#include <cmath>
#include "nn/util/util_Vector.h"

namespace nn::util {

bool MatrixInverse(MatrixRowMajor4x3f* pOutValue, const MatrixRowMajor4x3f& value) {
    const f32 m00 = value.m[0][0], m01 = value.m[0][1], m02 = value.m[0][2], m03 = value.m[0][3];
    const f32 m10 = value.m[1][0], m11 = value.m[1][1], m12 = value.m[1][2], m13 = value.m[1][3];
    const f32 m20 = value.m[2][0], m21 = value.m[2][1], m22 = value.m[2][2], m23 = value.m[2][3];

    // (each second product is rounded with its sum, as the game's)
    const auto difference = [](f32 a, f32 b, f32 c, f32 d) { return std::fma(a, b, -(c * d)); };   // a * b - c * d
    const f32 c00 = difference(m22, m11, m12, m21);
    const f32 c01 = difference(m20, m12, m10, m22);
    const f32 c02 = difference(m10, m21, m20, m11);

    const f32 det = std::fma(c02, m02, std::fma(c01, m01, c00 * m00));
    if (det == 0.0f) return false;

    const f32 invDet = 1.0f / det;

    const f32 r00 = invDet * c00;
    const f32 r01 = invDet * difference(m02, m21, m01, m22);
    const f32 r02 = invDet * difference(m01, m12, m02, m11);

    const f32 r10 = invDet * c01;
    const f32 r11 = invDet * difference(m22, m00, m02, m20);
    const f32 r12 = invDet * difference(m02, m10, m12, m00);

    const f32 r20 = invDet * c02;
    const f32 r21 = invDet * difference(m20, m01, m21, m00);
    const f32 r22 = invDet * difference(m11, m00, m10, m01);

    const auto translation = [&](f32 x, f32 y, f32 z) { return -std::fma(m23, z, std::fma(m13, y, m03 * x)); };

    pOutValue->m[0][0] = r00;
    pOutValue->m[0][1] = r01;
    pOutValue->m[0][2] = r02;
    pOutValue->m[0][3] = translation(r00, r01, r02);

    pOutValue->m[1][0] = r10;
    pOutValue->m[1][1] = r11;
    pOutValue->m[1][2] = r12;
    pOutValue->m[1][3] = translation(r10, r11, r12);

    pOutValue->m[2][0] = r20;
    pOutValue->m[2][1] = r21;
    pOutValue->m[2][2] = r22;
    pOutValue->m[2][3] = translation(r20, r21, r22);

    return true;
}

bool MatrixInverse(MatrixRowMajor4x4f* pOutValue, const MatrixRowMajor4x4f& value) {
    const auto& m = value.m;

    const f32 s0 = m[0][0] * m[1][1] - m[1][0] * m[0][1];
    const f32 s1 = m[0][0] * m[1][2] - m[1][0] * m[0][2];
    const f32 s2 = m[0][0] * m[1][3] - m[1][0] * m[0][3];
    const f32 s3 = m[0][1] * m[1][2] - m[1][1] * m[0][2];
    const f32 s4 = m[0][1] * m[1][3] - m[1][1] * m[0][3];
    const f32 s5 = m[0][2] * m[1][3] - m[1][2] * m[0][3];

    const f32 c5 = m[2][2] * m[3][3] - m[3][2] * m[2][3];
    const f32 c4 = m[2][1] * m[3][3] - m[3][1] * m[2][3];
    const f32 c3 = m[2][1] * m[3][2] - m[3][1] * m[2][2];
    const f32 c2 = m[2][0] * m[3][3] - m[3][0] * m[2][3];
    const f32 c1 = m[2][0] * m[3][2] - m[3][0] * m[2][2];
    const f32 c0 = m[2][0] * m[3][1] - m[3][0] * m[2][1];

    const f32 det = s0 * c5 - s1 * c4 + s2 * c3 + s3 * c2 - s4 * c1 + s5 * c0;
    if (det == 0.0f) return false;

    const f32 invDet = 1.0f / det;
    MatrixRowMajor4x4f r;

    r.m[0][0] = ( m[1][1] * c5 - m[1][2] * c4 + m[1][3] * c3) * invDet;
    r.m[0][1] = (-m[0][1] * c5 + m[0][2] * c4 - m[0][3] * c3) * invDet;
    r.m[0][2] = ( m[3][1] * s5 - m[3][2] * s4 + m[3][3] * s3) * invDet;
    r.m[0][3] = (-m[2][1] * s5 + m[2][2] * s4 - m[2][3] * s3) * invDet;

    r.m[1][0] = (-m[1][0] * c5 + m[1][2] * c2 - m[1][3] * c1) * invDet;
    r.m[1][1] = ( m[0][0] * c5 - m[0][2] * c2 + m[0][3] * c1) * invDet;
    r.m[1][2] = (-m[3][0] * s5 + m[3][2] * s2 - m[3][3] * s1) * invDet;
    r.m[1][3] = ( m[2][0] * s5 - m[2][2] * s2 + m[2][3] * s1) * invDet;

    r.m[2][0] = ( m[1][0] * c4 - m[1][1] * c2 + m[1][3] * c0) * invDet;
    r.m[2][1] = (-m[0][0] * c4 + m[0][1] * c2 - m[0][3] * c0) * invDet;
    r.m[2][2] = ( m[3][0] * s4 - m[3][1] * s2 + m[3][3] * s0) * invDet;
    r.m[2][3] = (-m[2][0] * s4 + m[2][1] * s2 - m[2][3] * s0) * invDet;

    r.m[3][0] = (-m[1][0] * c3 + m[1][1] * c1 - m[1][2] * c0) * invDet;
    r.m[3][1] = ( m[0][0] * c3 - m[0][1] * c1 + m[0][2] * c0) * invDet;
    r.m[3][2] = (-m[3][0] * s3 + m[3][1] * s1 - m[3][2] * s0) * invDet;
    r.m[3][3] = ( m[2][0] * s3 - m[2][1] * s1 + m[2][2] * s0) * invDet;

    *pOutValue = r;
    return true;
}

void MatrixMultiply(MatrixColumnMajor4x3f* pOutValue, const MatrixColumnMajor4x3f& a, const MatrixColumnMajor4x3f& b) {
    MatrixColumnMajor4x3f r;
    for (s32 col = 0; col < 4; ++col) {
        const Float4& bc = b.c[col];
        r.c[col].x = a.c[0].x * bc.x + a.c[1].x * bc.y + a.c[2].x * bc.z + (col == 3 ? a.c[3].x : 0.0f);
        r.c[col].y = a.c[0].y * bc.x + a.c[1].y * bc.y + a.c[2].y * bc.z + (col == 3 ? a.c[3].y : 0.0f);
        r.c[col].z = a.c[0].z * bc.x + a.c[1].z * bc.y + a.c[2].z * bc.z + (col == 3 ? a.c[3].z : 0.0f);
        r.c[col].w = 0.0f;
    }
    *pOutValue = r;
}

bool MatrixInverse(MatrixColumnMajor4x3f* pOutValue, const MatrixColumnMajor4x3f& value) {
    const Float4& c0 = value.c[0];
    const Float4& c1 = value.c[1];
    const Float4& c2 = value.c[2];
    const Float4& t = value.c[3];

    const f32 m00 = c1.y * c2.z - c1.z * c2.y;
    const f32 m01 = c1.z * c2.x - c1.x * c2.z;
    const f32 m02 = c1.x * c2.y - c1.y * c2.x;

    const f32 det = c0.x * m00 + c0.y * m01 + c0.z * m02;
    if (det == 0.0f) {
        *pOutValue = {};
        return false;
    }

    const f32 invDet = 1.0f / det;

    MatrixColumnMajor4x3f r;
    r.c[0] = {m00 * invDet, (c2.y * c0.z - c2.z * c0.y) * invDet, (c0.y * c1.z - c0.z * c1.y) * invDet, 0.0f};
    r.c[1] = {m01 * invDet, (c2.z * c0.x - c2.x * c0.z) * invDet, (c0.z * c1.x - c0.x * c1.z) * invDet, 0.0f};
    r.c[2] = {m02 * invDet, (c2.x * c0.y - c2.y * c0.x) * invDet, (c0.x * c1.y - c0.y * c1.x) * invDet, 0.0f};

    r.c[3] = {
        -(r.c[0].x * t.x + r.c[1].x * t.y + r.c[2].x * t.z),
        -(r.c[0].y * t.x + r.c[1].y * t.y + r.c[2].y * t.z),
        -(r.c[0].z * t.x + r.c[1].z * t.y + r.c[2].z * t.z),
        0.0f,
    };

    *pOutValue = r;
    return true;
}

bool MatrixInverse(MatrixColumnMajor4x4f* pOutValue, const MatrixColumnMajor4x4f& value) {
    // (the columns read as rows are the transpose, whose inverse is the inverse's transpose: read back the same way)
    MatrixRowMajor4x4f transposed;
    for (s32 col = 0; col < 4; ++col) {
        transposed.m[col][0] = value.c[col].x;
        transposed.m[col][1] = value.c[col].y;
        transposed.m[col][2] = value.c[col].z;
        transposed.m[col][3] = value.c[col].w;
    }
    MatrixRowMajor4x4f inverse;
    if (!MatrixInverse(&inverse, transposed)) {
        *pOutValue = {};
        return false;
    }
    for (s32 col = 0; col < 4; ++col) {
        pOutValue->c[col] = {inverse.m[col][0], inverse.m[col][1], inverse.m[col][2], inverse.m[col][3]};
    }
    return true;
}

void MatrixMultiply(MatrixColumnMajor4x4f* pOutValue, const MatrixColumnMajor4x4f& a, const MatrixColumnMajor4x3f& b) {
    MatrixColumnMajor4x4f out;
    for (s32 col = 0; col < 4; ++col) {
        const Float4& bc = b.c[col];
        out.c[col].x = a.c[0].x * bc.x + a.c[1].x * bc.y + a.c[2].x * bc.z;
        out.c[col].y = a.c[0].y * bc.x + a.c[1].y * bc.y + a.c[2].y * bc.z;
        out.c[col].z = a.c[0].z * bc.x + a.c[1].z * bc.y + a.c[2].z * bc.z;
        out.c[col].w = a.c[0].w * bc.x + a.c[1].w * bc.y + a.c[2].w * bc.z;
    }
    // (b's translation column has w 1: a's column 3 added in full)
    out.c[3].x = a.c[3].x + out.c[3].x;
    out.c[3].y = a.c[3].y + out.c[3].y;
    out.c[3].z = a.c[3].z + out.c[3].z;
    out.c[3].w = a.c[3].w + out.c[3].w;
    *pOutValue = out;
}

void MatrixLookAtRightHanded(MatrixRowMajor4x3f* pOutValue, const Double3& eye, const Double3& at, const Float3& up) {
    if (eye.x == at.x && eye.y == at.y && eye.z == at.z) return;

    Float3 z = {
        static_cast<f32>(eye.x - at.x),
        static_cast<f32>(eye.y - at.y),
        static_cast<f32>(eye.z - at.z),
    };
    VectorNormalize(&z, z);

    Float3 x = {};
    VectorCross(&x, up, z);
    VectorNormalize(&x, x);

    Float3 y = {};
    VectorCross(&y, z, x);

    const f64 tx = eye.x * static_cast<f64>(x.x) + eye.y * static_cast<f64>(x.y) + eye.z * static_cast<f64>(x.z);
    const f64 ty = eye.x * static_cast<f64>(y.x) + eye.y * static_cast<f64>(y.y) + eye.z * static_cast<f64>(y.z);
    const f64 tz = eye.x * static_cast<f64>(z.x) + eye.y * static_cast<f64>(z.y) + eye.z * static_cast<f64>(z.z);

    pOutValue->m[0][0] = x.x;
    pOutValue->m[0][1] = x.y;
    pOutValue->m[0][2] = x.z;
    pOutValue->m[0][3] = -static_cast<f32>(tx);

    pOutValue->m[1][0] = y.x;
    pOutValue->m[1][1] = y.y;
    pOutValue->m[1][2] = y.z;
    pOutValue->m[1][3] = -static_cast<f32>(ty);

    pOutValue->m[2][0] = z.x;
    pOutValue->m[2][1] = z.y;
    pOutValue->m[2][2] = z.z;
    pOutValue->m[2][3] = -static_cast<f32>(tz);
}

void MatrixLookAtRightHanded(MatrixRowMajor4x3f* pOutValue, const Float3& eye, const Float3& at, const Float3& up) {
    const Double3 eyeD = {static_cast<f64>(eye.x), static_cast<f64>(eye.y), static_cast<f64>(eye.z)};
    const Double3 atD = {static_cast<f64>(at.x), static_cast<f64>(at.y), static_cast<f64>(at.z)};
    MatrixLookAtRightHanded(pOutValue, eyeD, atD, up);
}

// ---- Products, conversions and vector transforms --------------------------------------------------------------------

void MatrixMultiply(MatrixRowMajor4x3f* pOutValue, const MatrixRowMajor4x3f& a, const MatrixRowMajor4x3f& b) {
    MatrixRowMajor4x3f out;
    for (s32 r = 0; r < 3; ++r) {
        for (s32 c = 0; c < 4; ++c) {
            out.m[r][c] = a.m[r][0] * b.m[0][c] + a.m[r][1] * b.m[1][c] + a.m[r][2] * b.m[2][c];
        }
        out.m[r][3] += a.m[r][3];
    }
    *pOutValue = out;
}

void MatrixMultiply(MatrixRowMajor4x4f* pOutValue, const MatrixRowMajor4x4f& a, const MatrixRowMajor4x4f& b) {
    MatrixRowMajor4x4f out;
    for (s32 r = 0; r < 4; ++r) {
        for (s32 c = 0; c < 4; ++c) {
            out.m[r][c] = a.m[r][0] * b.m[0][c] + a.m[r][1] * b.m[1][c] + a.m[r][2] * b.m[2][c] + a.m[r][3] * b.m[3][c];
        }
    }
    *pOutValue = out;
}

void MatrixMultiply(MatrixRowMajor4x4f* pOutValue, const MatrixRowMajor4x4f& a, const MatrixRowMajor4x3f& b) {
    MatrixRowMajor4x4f b44;
    MatrixConvert(&b44, b);
    MatrixMultiply(pOutValue, a, b44);
}

void MatrixIdentity(MatrixRowMajor4x3f* pOutValue) {
    *pOutValue = {{
        {1.0f, 0.0f, 0.0f, 0.0f},
        {0.0f, 1.0f, 0.0f, 0.0f},
        {0.0f, 0.0f, 1.0f, 0.0f},
    }};
}

void MatrixIdentity(MatrixRowMajor4x4f* pOutValue) {
    *pOutValue = {{
        {1.0f, 0.0f, 0.0f, 0.0f},
        {0.0f, 1.0f, 0.0f, 0.0f},
        {0.0f, 0.0f, 1.0f, 0.0f},
        {0.0f, 0.0f, 0.0f, 1.0f},
    }};
}

void MatrixIdentity(MatrixColumnMajor4x3f* pOutValue) {
    pOutValue->c[0] = {1.0f, 0.0f, 0.0f, 0.0f};
    pOutValue->c[1] = {0.0f, 1.0f, 0.0f, 0.0f};
    pOutValue->c[2] = {0.0f, 0.0f, 1.0f, 0.0f};
    pOutValue->c[3] = {0.0f, 0.0f, 0.0f, 0.0f};
}

void MatrixConvert(MatrixRowMajor4x3f* pOutValue, const MatrixColumnMajor4x3f& value) {
    const Float4* c = value.c;
    *pOutValue = {{
        {c[0].x, c[1].x, c[2].x, c[3].x},
        {c[0].y, c[1].y, c[2].y, c[3].y},
        {c[0].z, c[1].z, c[2].z, c[3].z},
    }};
}

void MatrixConvert(MatrixColumnMajor4x3f* pOutValue, const MatrixRowMajor4x3f& value) {
    const auto& m = value.m;
    pOutValue->c[0] = {m[0][0], m[1][0], m[2][0], 0.0f};
    pOutValue->c[1] = {m[0][1], m[1][1], m[2][1], 0.0f};
    pOutValue->c[2] = {m[0][2], m[1][2], m[2][2], 0.0f};
    pOutValue->c[3] = {m[0][3], m[1][3], m[2][3], 0.0f};
}

void MatrixConvert(MatrixRowMajor4x4f* pOutValue, const MatrixRowMajor4x3f& value) {
    const auto& m = value.m;
    *pOutValue = {{
        {m[0][0], m[0][1], m[0][2], m[0][3]},
        {m[1][0], m[1][1], m[1][2], m[1][3]},
        {m[2][0], m[2][1], m[2][2], m[2][3]},
        {0.0f, 0.0f, 0.0f, 1.0f},
    }};
}

void MatrixConvert(MatrixColumnMajor4x4f* pOutValue, const MatrixColumnMajor4x3f& value) {
    pOutValue->c[0] = {value.c[0].x, value.c[0].y, value.c[0].z, 0.0f};
    pOutValue->c[1] = {value.c[1].x, value.c[1].y, value.c[1].z, 0.0f};
    pOutValue->c[2] = {value.c[2].x, value.c[2].y, value.c[2].z, 0.0f};
    pOutValue->c[3] = {value.c[3].x, value.c[3].y, value.c[3].z, 1.0f};
}

void MatrixTranspose(MatrixRowMajor4x4f* pOutValue, const MatrixRowMajor4x4f& value) {
    MatrixRowMajor4x4f out;
    for (s32 r = 0; r < 4; ++r) {
        for (s32 c = 0; c < 4; ++c) {
            out.m[r][c] = value.m[c][r];
        }
    }
    *pOutValue = out;
}

void VectorTransform(Float3* pOutValue, const Float3& v, const MatrixRowMajor4x3f& m) {
    const Float3 out = {
        m.m[0][0] * v.x + m.m[0][1] * v.y + m.m[0][2] * v.z + m.m[0][3],
        m.m[1][0] * v.x + m.m[1][1] * v.y + m.m[1][2] * v.z + m.m[1][3],
        m.m[2][0] * v.x + m.m[2][1] * v.y + m.m[2][2] * v.z + m.m[2][3],
    };
    *pOutValue = out;
}

void VectorTransform(Float3* pOutValue, const Float3& v, const MatrixColumnMajor4x3f& m) {
    const Float3 out = {
        m.c[0].x * v.x + m.c[1].x * v.y + m.c[2].x * v.z + m.c[3].x,
        m.c[0].y * v.x + m.c[1].y * v.y + m.c[2].y * v.z + m.c[3].y,
        m.c[0].z * v.x + m.c[1].z * v.y + m.c[2].z * v.z + m.c[3].z,
    };
    *pOutValue = out;
}

void VectorTransform(Float4* pOutValue, const Float4& v, const MatrixRowMajor4x4f& m) {
    const Float4 out = {
        m.m[0][0] * v.x + m.m[0][1] * v.y + m.m[0][2] * v.z + m.m[0][3] * v.w,
        m.m[1][0] * v.x + m.m[1][1] * v.y + m.m[1][2] * v.z + m.m[1][3] * v.w,
        m.m[2][0] * v.x + m.m[2][1] * v.y + m.m[2][2] * v.z + m.m[2][3] * v.w,
        m.m[3][0] * v.x + m.m[3][1] * v.y + m.m[3][2] * v.z + m.m[3][3] * v.w,
    };
    *pOutValue = out;
}

void VectorTransformCoord(Float3* pOutValue, const Float3& v, const MatrixRowMajor4x4f& m) {
    Float4 h;
    VectorTransform(&h, {v.x, v.y, v.z, 1.0f}, m);
    const f32 invW = 1.0f / h.w;
    *pOutValue = {h.x * invW, h.y * invW, h.z * invW};
}

void VectorTransformNormal(Float3* pOutValue, const Float3& v, const MatrixRowMajor4x3f& m) {
    const Float3 out = {
        m.m[0][0] * v.x + m.m[0][1] * v.y + m.m[0][2] * v.z,
        m.m[1][0] * v.x + m.m[1][1] * v.y + m.m[1][2] * v.z,
        m.m[2][0] * v.x + m.m[2][1] * v.y + m.m[2][2] * v.z,
    };
    *pOutValue = out;
}

void VectorTransformNormal(Float3* pOutValue, const Float3& v, const MatrixColumnMajor4x3f& m) {
    const Float3 out = {
        m.c[0].x * v.x + m.c[1].x * v.y + m.c[2].x * v.z,
        m.c[0].y * v.x + m.c[1].y * v.y + m.c[2].y * v.z,
        m.c[0].z * v.x + m.c[1].z * v.y + m.c[2].z * v.z,
    };
    *pOutValue = out;
}

}  // namespace nn::util
