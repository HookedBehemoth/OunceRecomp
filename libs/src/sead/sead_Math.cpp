#include "sead/sead_Math.h"

#include "nn/util/util_Math.h"

namespace sead {

namespace {

struct SinCos {
    f32 sin;
    f32 cos;
};

/// The table's sine and cosine of an angle index, each its sample plus its step by the lower 24 bits
SinCos SinCosIdx(u32 angle) {
    constexpr u32 kSampleShift = 24;
    const SinCosSample& sample = cSinCosTable[angle >> kSampleShift];
    const f32 fraction = static_cast<f32>(angle & ((1u << kSampleShift) - 1)) / static_cast<f32>(1u << kSampleShift);
    return {nn::util::math::fma(sample.sinStep, fraction, sample.sin), nn::util::math::fma(sample.cosStep, fraction, sample.cos)};
}

}  // namespace

void MakeRotationIdx(nn::util::MatrixRowMajor4x3f* pOut, u32 x, u32 y, u32 z) {
    using nn::util::math::fma;
    const SinCos ax = SinCosIdx(x), ay = SinCosIdx(y), az = SinCosIdx(z);
    const f32 sxsy = ax.sin * ay.sin;
    const f32 cxcz = ax.cos * az.cos;
    const f32 cxsz = ax.cos * az.sin;
    auto& m = pOut->m;
    m[0][3] = 0.0f;
    m[1][3] = 0.0f;
    m[2][3] = 0.0f;
    m[0][0] = ay.cos * az.cos;
    m[0][1] = fma(sxsy, az.cos, -cxsz);
    m[0][2] = fma(cxcz, ay.sin, ax.sin * az.sin);
    m[1][0] = ay.cos * az.sin;
    m[1][1] = fma(sxsy, az.sin, cxcz);
    m[1][2] = fma(cxsz, ay.sin, -(az.cos * ax.sin));
    m[2][0] = -ay.sin;
    m[2][1] = ax.sin * ay.cos;
    m[2][2] = ax.cos * ay.cos;
}

}  // namespace sead
