#include "nn/util/util_Matrix.h"
#include "nn/util/util_Vector.h"

namespace nn::util {

bool MatrixInverse(MatrixRowMajor4x3f* pOutValue, const MatrixRowMajor4x3f& value) {
    const f32 m00 = value.m[0][0], m01 = value.m[0][1], m02 = value.m[0][2], m03 = value.m[0][3];
    const f32 m10 = value.m[1][0], m11 = value.m[1][1], m12 = value.m[1][2], m13 = value.m[1][3];
    const f32 m20 = value.m[2][0], m21 = value.m[2][1], m22 = value.m[2][2], m23 = value.m[2][3];

    const f32 c00 = m11 * m22 - m12 * m21;
    const f32 c01 = m12 * m20 - m10 * m22;
    const f32 c02 = m10 * m21 - m11 * m20;

    const f32 det = m00 * c00 + m01 * c01 + m02 * c02;
    if (det == 0.0f) return false;

    const f32 invDet = 1.0f / det;

    const f32 r00 = c00 * invDet;
    const f32 r01 = (m02 * m21 - m01 * m22) * invDet;
    const f32 r02 = (m01 * m12 - m02 * m11) * invDet;

    const f32 r10 = c01 * invDet;
    const f32 r11 = (m00 * m22 - m02 * m20) * invDet;
    const f32 r12 = (m02 * m10 - m00 * m12) * invDet;

    const f32 r20 = c02 * invDet;
    const f32 r21 = (m01 * m20 - m00 * m21) * invDet;
    const f32 r22 = (m00 * m11 - m01 * m10) * invDet;

    pOutValue->m[0][0] = r00;
    pOutValue->m[0][1] = r01;
    pOutValue->m[0][2] = r02;
    pOutValue->m[0][3] = -(r00 * m03 + r01 * m13 + r02 * m23);

    pOutValue->m[1][0] = r10;
    pOutValue->m[1][1] = r11;
    pOutValue->m[1][2] = r12;
    pOutValue->m[1][3] = -(r10 * m03 + r11 * m13 + r12 * m23);

    pOutValue->m[2][0] = r20;
    pOutValue->m[2][1] = r21;
    pOutValue->m[2][2] = r22;
    pOutValue->m[2][3] = -(r20 * m03 + r21 * m13 + r22 * m23);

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

}  // namespace nn::util
