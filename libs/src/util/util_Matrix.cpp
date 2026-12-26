#include "nn/util/util_Math.h"
#include "nn/util/util_Matrix.h"

#include "nn/util/util_Vector.h"

namespace nn::util {

/// x * y + z, rounded once
static f32 Fma(f32 x, f32 y, f32 z) { return nn::util::math::fma(x, y, z); }
/// x * y - z * w, the second product rounded by itself
static f32 Cross(f32 x, f32 y, f32 z, f32 w) { return Fma(x, y, -(z * w)); }

bool MatrixInverse(MatrixRowMajor4x3f* pOutValue, const MatrixRowMajor4x3f& value) {
    const f32 m00 = value.m[0][0], m01 = value.m[0][1], m02 = value.m[0][2], m03 = value.m[0][3];
    const f32 m10 = value.m[1][0], m11 = value.m[1][1], m12 = value.m[1][2], m13 = value.m[1][3];
    const f32 m20 = value.m[2][0], m21 = value.m[2][1], m22 = value.m[2][2], m23 = value.m[2][3];

    // (each second product is rounded with its sum, as the game's)
    const auto difference = [](f32 a, f32 b, f32 c, f32 d) { return nn::util::math::fma(a, b, -(c * d)); };   // a * b - c * d
    const f32 c00 = difference(m22, m11, m12, m21);
    const f32 c01 = difference(m20, m12, m10, m22);
    const f32 c02 = difference(m10, m21, m20, m11);

    const f32 det = nn::util::math::fma(c02, m02, nn::util::math::fma(c01, m01, c00 * m00));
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

    const auto translation = [&](f32 x, f32 y, f32 z) { return -nn::util::math::fma(m23, z, nn::util::math::fma(m13, y, m03 * x)); };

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

// (the order of the steps is the engine's math_mtx44_inverse: the result is the same to the last bit)
bool MatrixInverse(MatrixRowMajor4x4f* pOutValue, const MatrixRowMajor4x4f& value) {
    const auto& [a, b, c, d] = value.m;

    // the products of rows b and c, by their columns
    const f32 b0c1 = c[1] * b[0], b0c2 = c[2] * b[0], b0c3 = c[3] * b[0];
    const f32 b1c0 = c[0] * b[1], b1c2 = c[2] * b[1], b1c3 = c[3] * b[1];
    const f32 b2c0 = c[0] * b[2], b2c1 = c[1] * b[2], b2c3 = c[3] * b[2];
    const f32 b3c0 = c[0] * b[3], b3c1 = c[1] * b[3], b3c2 = c[2] * b[3];

    // the determinant: its positive and its negative terms
    const f32 plus0 = Fma(d[3], b1c2, Fma(d[2], b3c1, d[1] * b2c3));
    const f32 plus1 = Fma(d[3], b2c0, Fma(d[2], b0c3, d[0] * b3c2));
    const f32 plus2 = Fma(d[3], b0c1, Fma(d[1], b3c0, d[0] * b1c3));
    const f32 plus3 = Fma(d[2], b1c0, Fma(d[1], b0c2, d[0] * b2c1));
    const f32 minus0 = Fma(d[3], b2c1, Fma(d[2], b1c3, d[1] * b3c2));
    const f32 minus1 = Fma(d[3], b0c2, Fma(d[2], b3c0, d[0] * b2c3));
    const f32 minus2 = Fma(d[3], b1c0, Fma(d[1], b0c3, d[0] * b3c1));
    const f32 minus3 = Fma(d[2], b0c1, Fma(d[1], b2c0, d[0] * b1c2));
    const f32 plus = Fma(plus2, a[2], Fma(plus0, a[0], Fma(plus1, a[1], plus3 * a[3])));
    const f32 minus = Fma(minus0, a[0], Fma(minus1, a[1], Fma(minus2, a[2], minus3 * a[3])));
    const f32 det = plus - minus;
    if (det == 0.0f) return false;
    const f32 invDet = 1.0f / det;

    // the 2x2 determinants of two rows, by their columns
    const f32 cd01 = Fma(d[0], c[1], -(d[1] * c[0])), cd02 = Fma(d[0], c[2], -(d[2] * c[0]));
    const f32 cd03 = Fma(d[3], c[0], -(d[0] * c[3])), cd12 = Fma(d[1], c[2], -(d[2] * c[1]));
    const f32 cd13 = Fma(d[3], c[1], -(d[1] * c[3])), cd23 = Fma(d[3], c[2], -(d[2] * c[3]));
    const f32 bd01 = Fma(d[1], b[0], -(d[0] * b[1])), bd02 = Fma(d[0], b[2], -(d[2] * b[0]));
    const f32 bd03 = Fma(d[3], b[0], -(d[0] * b[3])), bd12 = Fma(d[2], b[1], -(d[1] * b[2]));
    const f32 bd13 = Fma(d[1], b[3], -(d[3] * b[1])), bd23 = Fma(d[3], b[2], -(d[2] * b[3]));
    const f32 bc01 = b1c0 - b0c1, bc02 = b0c2 - b2c0, bc03 = b3c0 - b0c3;
    const f32 bc12 = b2c1 - b1c2, bc13 = b1c3 - b3c1, bc23 = b3c2 - b2c3;

    MatrixRowMajor4x4f r;
    r.m[0][0] = invDet * Fma(cd23, b[1], -Fma(cd13, b[2], cd12 * b[3]));
    r.m[0][1] = invDet * Fma(-a[1], cd23, Fma(cd13, a[2], cd12 * a[3]));
    r.m[0][2] = invDet * Fma(bd23, a[1], Fma(bd13, a[2], bd12 * a[3]));
    r.m[0][3] = invDet * Fma(bc23, a[1], Fma(bc13, a[2], bc12 * a[3]));
    r.m[1][0] = invDet * Fma(-b[0], cd23, Fma(cd03, b[2], cd02 * b[3]));
    r.m[1][1] = invDet * Fma(cd23, a[0], -Fma(cd03, a[2], cd02 * a[3]));
    r.m[1][2] = invDet * Fma(-a[0], bd23, Fma(bd03, a[2], bd02 * a[3]));
    r.m[1][3] = invDet * Fma(-a[0], bc23, Fma(bc03, a[2], bc02 * a[3]));
    r.m[2][0] = invDet * Fma(cd13, b[0], -Fma(cd03, b[1], cd01 * b[3]));
    r.m[2][1] = invDet * Fma(-a[0], cd13, Fma(cd03, a[1], cd01 * a[3]));
    r.m[2][2] = invDet * Fma(bd01, a[3], -Fma(bd13, a[0], bd03 * a[1]));
    r.m[2][3] = invDet * Fma(bc01, a[3], -Fma(bc13, a[0], bc03 * a[1]));
    r.m[3][0] = invDet * Fma(-b[1], cd02, Fma(cd12, b[0], cd01 * b[2]));
    r.m[3][1] = invDet * Fma(cd02, a[1], -Fma(cd12, a[0], cd01 * a[2]));
    r.m[3][2] = -(Fma(bd01, a[2], Fma(bd12, a[0], bd02 * a[1])) * invDet);
    r.m[3][3] = -(Fma(bc01, a[2], Fma(bc12, a[0], bc02 * a[1])) * invDet);
    *pOutValue = r;
    return true;
}

MatrixColumnMajor4x3f MatrixMultiply(const MatrixColumnMajor4x3f& a, const MatrixColumnMajor4x3f& b) {
    MatrixColumnMajor4x3f r;
    for (s32 col = 0; col < 4; ++col) {
        const Float4& bc = b.c[col];
        r.c[col].x = a.c[0].x * bc.x + a.c[1].x * bc.y + a.c[2].x * bc.z + (col == 3 ? a.c[3].x : 0.0f);
        r.c[col].y = a.c[0].y * bc.x + a.c[1].y * bc.y + a.c[2].y * bc.z + (col == 3 ? a.c[3].y : 0.0f);
        r.c[col].z = a.c[0].z * bc.x + a.c[1].z * bc.y + a.c[2].z * bc.z + (col == 3 ? a.c[3].z : 0.0f);
        r.c[col].w = 0.0f;
    }
    return r;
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

MatrixColumnMajor4x4f MatrixMultiply(const MatrixColumnMajor4x4f& a, const MatrixColumnMajor4x3f& b) {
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
    return out;
}

namespace {

// (as the game's look-at camera sums them: each product but the first rounded with its sum)
f32 GetLengthFused(const Float3& v) { return math::sqrt(Fma(v.z, v.z, Fma(v.y, v.y, v.x * v.x))); }

Float3 CrossFused(const Float3& a, const Float3& b) {
    return {Cross(a.y, b.z, a.z, b.y), Cross(a.z, b.x, a.x, b.z), Cross(a.x, b.y, a.y, b.x)};
}

/// The unit vector, 0 for one too short; a length past the largest number is taken of the vector made smaller
Float3 NormalizeFused(Float3 v) {
    constexpr f32 ShortestLength = __builtin_bit_cast(f32, 0x29cccccdu);
    constexpr f32 Shrink = __builtin_bit_cast(f32, 0x1f13cd3bu);
    f32 length = GetLengthFused(v);
    if (length <= ShortestLength) return {0.0f, 0.0f, 0.0f};
    if (length == __builtin_inff()) {
        v = {v.x * Shrink, v.y * Shrink, v.z * Shrink};
        length = GetLengthFused(v);
    }
    const f32 inverse = 1.0f / length;
    return {inverse * v.x, inverse * v.y, inverse * v.z};
}

}  // namespace

void MatrixLookAtRightHanded(MatrixRowMajor4x3f* pOutValue, const Double3& eye, const Double3& at, const Float3& up) {
    if (eye.x == at.x && eye.y == at.y && eye.z == at.z) return;

    const Float3 back = {
        static_cast<f32>(eye.x - at.x),
        static_cast<f32>(eye.y - at.y),
        static_cast<f32>(eye.z - at.z),
    };
    MatrixLookAlongRightHanded(pOutValue, eye, NormalizeFused(back), up);
}

void MatrixLookAlongRightHanded(MatrixRowMajor4x3f* pOutValue, const Double3& eye, const Float3& z, const Float3& up) {
    const Float3 x = NormalizeFused(CrossFused(up, z));
    const Float3 y = CrossFused(z, x);

    const f64 tx = __builtin_fma(eye.x, f64{x.x}, __builtin_fma(eye.y, f64{x.y}, eye.z * f64{x.z}));
    const f64 ty = __builtin_fma(eye.z, f64{y.z}, __builtin_fma(eye.y, f64{y.y}, eye.x * f64{y.x}));
    const f64 tz = __builtin_fma(eye.x, f64{z.x}, __builtin_fma(eye.y, f64{z.y}, eye.z * f64{z.z}));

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

MatrixRowMajor4x3f MatrixMultiply(const MatrixRowMajor4x3f& a, const MatrixRowMajor4x3f& b) {
    MatrixRowMajor4x3f out;
    for (s32 r = 0; r < 3; ++r) {
        for (s32 c = 0; c < 4; ++c) {
            out.m[r][c] = a.m[r][0] * b.m[0][c] + a.m[r][1] * b.m[1][c] + a.m[r][2] * b.m[2][c];
        }
        out.m[r][3] += a.m[r][3];
    }
    return out;
}

MatrixRowMajor4x4f MatrixMultiply(const MatrixRowMajor4x4f& a, const MatrixRowMajor4x4f& b) {
    MatrixRowMajor4x4f out;
    for (s32 r = 0; r < 4; ++r) {
        for (s32 c = 0; c < 4; ++c) {
            out.m[r][c] = a.m[r][0] * b.m[0][c] + a.m[r][1] * b.m[1][c] + a.m[r][2] * b.m[2][c] + a.m[r][3] * b.m[3][c];
        }
    }
    return out;
}

MatrixRowMajor4x4f MatrixMultiply(const MatrixRowMajor4x4f& a, const MatrixRowMajor4x3f& b) {
    // (a's last column first, then each product added in one rounding: as the engine's code)
    MatrixRowMajor4x4f out;
    for (s32 r = 0; r < 4; ++r) {
        for (s32 c = 0; c < 4; ++c) {
            f32 sum = c == 3 ? a.m[r][3] : 0.0f;
            for (s32 k = 0; k < 3; ++k) sum = Fma(b.m[k][c], a.m[r][k], sum);
            out.m[r][c] = sum;
        }
    }
    return out;
}

MatrixRowMajor4x4f MatrixMultiplyFusedWLast(const MatrixRowMajor4x4f& a, const MatrixRowMajor4x3f& b) {
    MatrixRowMajor4x4f out;
    for (s32 r = 0; r < 4; ++r) {
        for (s32 c = 0; c < 4; ++c) {
            f32 sum = b.m[0][c] * a.m[r][0];
            sum = Fma(b.m[1][c], a.m[r][1], sum);
            sum = Fma(b.m[2][c], a.m[r][2], sum);
            out.m[r][c] = (c == 3 ? a.m[r][3] : 0.0f) + sum;
        }
    }
    return out;
}

MatrixRowMajor4x3f MatrixMultiplyFusedWLast(const MatrixRowMajor4x3f& a, const MatrixRowMajor4x3f& b) {
    MatrixRowMajor4x3f out;
    for (s32 r = 0; r < 3; ++r) {
        for (s32 c = 0; c < 4; ++c) {
            f32 sum = b.m[0][c] * a.m[r][0];
            sum = Fma(b.m[1][c], a.m[r][1], sum);
            sum = Fma(b.m[2][c], a.m[r][2], sum);
            out.m[r][c] = (c == 3 ? a.m[r][3] : 0.0f) + sum;
        }
    }
    return out;
}

Float4 MatrixRowMajor4x3f::ToQuaternion() const {
    const f32 sum01 = m[1][1] + m[0][0];
    const f32 sum12 = m[2][2] + m[1][1];
    const f32 sum02 = m[2][2] + m[0][0];
    const f32 ww = Fma(sum01 + m[2][2], 0.25f, 0.25f);
    const f32 xx = Fma(-sum12, 0.5f, ww);
    const f32 yy = Fma(-sum02, 0.5f, ww);
    const f32 zz = Fma(-sum01, 0.5f, ww);
    const auto fromW = [&] {
        const f32 w = nn::util::math::sqrt(ww);
        const f32 f = 0.25f / w;
        return Float4{(m[2][1] - m[1][2]) * f, (m[0][2] - m[2][0]) * f, (m[1][0] - m[0][1]) * f, w};
    };
    const auto fromX = [&] {
        const f32 x = nn::util::math::sqrt(xx);
        const f32 f = 0.25f / x;
        return Float4{x, (m[1][0] + m[0][1]) * f, (m[2][0] + m[0][2]) * f, (m[2][1] - m[1][2]) * f};
    };
    const auto fromY = [&] {
        const f32 y = nn::util::math::sqrt(yy);
        const f32 f = 0.25f / y;
        return Float4{(m[0][1] + m[1][0]) * f, y, (m[2][1] + m[1][2]) * f, (m[0][2] - m[2][0]) * f};
    };
    const auto fromZ = [&] {
        const f32 z = nn::util::math::sqrt(zz);
        const f32 f = 0.25f / z;
        return Float4{(m[0][2] + m[2][0]) * f, (m[1][2] + m[2][1]) * f, z, (m[1][0] - m[0][1]) * f};
    };
    const auto yOrZ = [&] { return yy <= zz ? fromZ() : fromY(); };
    if (ww <= xx) {
        if (!(xx > yy)) return yOrZ();
        return xx <= zz ? fromZ() : fromX();
    }
    if (ww <= yy) return yOrZ();
    return ww <= zz ? fromZ() : fromW();
}

MatrixRowMajor4x3f MatrixRowMajor4x3f::FromQuaternion(const Float4& q) {
    const f32 x2 = q.x + q.x;
    const f32 y2 = q.y + q.y;
    const f32 w2 = q.w + q.w;
    const f32 xx = -(q.x * x2);
    const f32 yy = Fma(-y2, q.y, 1.0f);   // 1 - 2y^2
    const f32 zz = (q.z * q.z) * -2.0f;
    const f32 xy = x2 * q.y, xz = x2 * q.z, yz = y2 * q.z;
    const f32 wz = w2 * q.z, wy = w2 * q.y, wx = w2 * q.x;
    return {{
        {yy + zz, xy - wz, wy + xz, 0.0f},
        {wz + xy, zz + (1.0f + xx), yz - wx, 0.0f},
        {xz - wy, wx + yz, yy + xx, 0.0f},
    }};
}

MatrixRowMajor4x3f MatrixRowMajor4x3f::SlerpRotation(const MatrixRowMajor4x3f& to, f32 t) const {
    constexpr f32 kPi = 3.14159274f;
    constexpr f32 kEpsilon = 1.1920929e-07f;
    const Float4 a = ToQuaternion();
    const Float4 b = to.ToQuaternion();
    const f32 dot = Fma(b.x, a.x, Fma(b.y, a.y, Fma(b.z, a.z, b.w * a.w)));
    const f32 cosine = dot > 1.0f ? 1.0f : (dot < -1.0f ? -1.0f : dot);
    const f32 magnitude = cosine < 0.0f ? -cosine : cosine;
    const f32 angle = magnitude < -1.0f ? kPi : (magnitude > 1.0f ? 0.0f : nn::util::math::acos(magnitude));
    const f32 sine = nn::util::math::sin(angle);
    f32 weightA = 1.0f - t;
    f32 weightB = t;
    if (!(nn::util::math::fabs(sine) < kEpsilon)) {
        const f32 moved = angle * t;
        const f32 inverse = 1.0f / sine;
        weightA = nn::util::math::sin(angle - moved) * inverse;
        weightB = nn::util::math::sin(moved) * inverse;
    }
    if (cosine < 0.0f) weightB = -weightB;
    const Float4 q{Fma(weightB, b.x, weightA * a.x), Fma(weightB, b.y, weightA * a.y), Fma(weightB, b.z, weightA * a.z),
                   Fma(weightB, b.w, weightA * a.w)};
    return FromQuaternion(q);
}

MatrixRowMajor4x3f MatrixRowMajor4x3f::Identity() {
    return {{
        {1.0f, 0.0f, 0.0f, 0.0f},
        {0.0f, 1.0f, 0.0f, 0.0f},
        {0.0f, 0.0f, 1.0f, 0.0f},
    }};
}

MatrixRowMajor4x4f MatrixRowMajor4x4f::Identity() {
    return {{
        {1.0f, 0.0f, 0.0f, 0.0f},
        {0.0f, 1.0f, 0.0f, 0.0f},
        {0.0f, 0.0f, 1.0f, 0.0f},
        {0.0f, 0.0f, 0.0f, 1.0f},
    }};
}

MatrixColumnMajor4x3f MatrixColumnMajor4x3f::Identity() {
    MatrixColumnMajor4x3f out;
    out.c[0] = {1.0f, 0.0f, 0.0f, 0.0f};
    out.c[1] = {0.0f, 1.0f, 0.0f, 0.0f};
    out.c[2] = {0.0f, 0.0f, 1.0f, 0.0f};
    out.c[3] = {0.0f, 0.0f, 0.0f, 0.0f};
    return out;
}

MatrixRowMajor4x3f MatrixColumnMajor4x3f::ToRowMajor() const {
    return {{
        {c[0].x, c[1].x, c[2].x, c[3].x},
        {c[0].y, c[1].y, c[2].y, c[3].y},
        {c[0].z, c[1].z, c[2].z, c[3].z},
    }};
}

MatrixColumnMajor4x3f MatrixRowMajor4x3f::ToColumnMajor() const {
    MatrixColumnMajor4x3f out;
    out.c[0] = {m[0][0], m[1][0], m[2][0], 0.0f};
    out.c[1] = {m[0][1], m[1][1], m[2][1], 0.0f};
    out.c[2] = {m[0][2], m[1][2], m[2][2], 0.0f};
    out.c[3] = {m[0][3], m[1][3], m[2][3], 0.0f};
    return out;
}

MatrixRowMajor4x4f MatrixRowMajor4x3f::ToRowMajor4x4() const {
    return {{
        {m[0][0], m[0][1], m[0][2], m[0][3]},
        {m[1][0], m[1][1], m[1][2], m[1][3]},
        {m[2][0], m[2][1], m[2][2], m[2][3]},
        {0.0f, 0.0f, 0.0f, 1.0f},
    }};
}

MatrixColumnMajor4x4f MatrixColumnMajor4x3f::ToColumnMajor4x4() const {
    MatrixColumnMajor4x4f out;
    out.c[0] = {c[0].x, c[0].y, c[0].z, 0.0f};
    out.c[1] = {c[1].x, c[1].y, c[1].z, 0.0f};
    out.c[2] = {c[2].x, c[2].y, c[2].z, 0.0f};
    out.c[3] = {c[3].x, c[3].y, c[3].z, 1.0f};
    return out;
}

MatrixRowMajor4x4f MatrixRowMajor4x4f::Transposed() const {
    MatrixRowMajor4x4f out;
    for (s32 r = 0; r < 4; ++r) {
        for (s32 c = 0; c < 4; ++c) {
            out.m[r][c] = m[c][r];
        }
    }
    return out;
}

Float3 VectorTransform(const Float3& v, const MatrixRowMajor4x3f& m) {
    return {
        m.m[0][0] * v.x + m.m[0][1] * v.y + m.m[0][2] * v.z + m.m[0][3],
        m.m[1][0] * v.x + m.m[1][1] * v.y + m.m[1][2] * v.z + m.m[1][3],
        m.m[2][0] * v.x + m.m[2][1] * v.y + m.m[2][2] * v.z + m.m[2][3],
    };
}

Float3 VectorTransform(const Float3& v, const MatrixColumnMajor4x3f& m) {
    return {
        m.c[0].x * v.x + m.c[1].x * v.y + m.c[2].x * v.z + m.c[3].x,
        m.c[0].y * v.x + m.c[1].y * v.y + m.c[2].y * v.z + m.c[3].y,
        m.c[0].z * v.x + m.c[1].z * v.y + m.c[2].z * v.z + m.c[3].z,
    };
}

Float4 VectorTransform(const Float4& v, const MatrixRowMajor4x4f& m) {
    return {
        m.m[0][0] * v.x + m.m[0][1] * v.y + m.m[0][2] * v.z + m.m[0][3] * v.w,
        m.m[1][0] * v.x + m.m[1][1] * v.y + m.m[1][2] * v.z + m.m[1][3] * v.w,
        m.m[2][0] * v.x + m.m[2][1] * v.y + m.m[2][2] * v.z + m.m[2][3] * v.w,
        m.m[3][0] * v.x + m.m[3][1] * v.y + m.m[3][2] * v.z + m.m[3][3] * v.w,
    };
}

Float3 VectorTransformCoord(const Float3& v, const MatrixRowMajor4x4f& m) {
    const Float4 h = VectorTransform({v.x, v.y, v.z, 1.0f}, m);
    const f32 invW = 1.0f / h.w;
    return {h.x * invW, h.y * invW, h.z * invW};
}

Float3 VectorTransformNormal(const Float3& v, const MatrixRowMajor4x3f& m) {
    return {
        m.m[0][0] * v.x + m.m[0][1] * v.y + m.m[0][2] * v.z,
        m.m[1][0] * v.x + m.m[1][1] * v.y + m.m[1][2] * v.z,
        m.m[2][0] * v.x + m.m[2][1] * v.y + m.m[2][2] * v.z,
    };
}

Float3 VectorTransformNormal(const Float3& v, const MatrixColumnMajor4x3f& m) {
    return {
        m.c[0].x * v.x + m.c[1].x * v.y + m.c[2].x * v.z,
        m.c[0].y * v.x + m.c[1].y * v.y + m.c[2].y * v.z,
        m.c[0].z * v.x + m.c[1].z * v.y + m.c[2].z * v.z,
    };
}

}  // namespace nn::util
