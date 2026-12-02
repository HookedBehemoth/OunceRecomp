#include "nn/util/util_Trigonometric.h"

#include <cmath>

namespace nn::util {
namespace {

constexpr f32 Pi = 3.1415927f;
constexpr f32 HalfPi = 1.5707964f;
constexpr f32 TwoPi = 6.2831855f;
constexpr f32 InvTwoPi = 0.15915494f;

// The polynomials of nn::util's vector sine and cosine, the highest
// power first: sin r = r (1 - s4 r^2 + s3 r^4 - s2 r^6 + s1 r^8 - s0 r^10), cos r = 1 - c4 r^2 + ... - c0 r^10
constexpr f32 SinCoefficients[5] = {2.47284309e-08f, 2.7582978e-06f, 0.000198422887f, 0.00833334588f, 0.166666672f};
constexpr f32 CosCoefficients[5] = {2.62119528e-07f, 2.47702974e-05f, 0.00138885865f, 0.0416666567f, 0.5f};

}  // namespace

// The angle brought into [-pi, pi] (to the nearest turn, ties to even), then into [-pi/2, pi/2] (the cosine's sign flipped)
void VectorSinCosEst(f32* pOutSin, f32* pOutCos, f32 radian) {
    f32 r = radian - TwoPi * std::nearbyint(radian * InvTwoPi);
    f32 cosSign = 1.0f;
    if (r > HalfPi) {
        r = Pi - r;
        cosSign = -1.0f;
    } else if (r < -HalfPi) {
        r = -Pi - r;
        cosSign = -1.0f;
    }
    const f32 r2 = r * r;

    f32 s = SinCoefficients[1] - r2 * SinCoefficients[0];
    s = r2 * s - SinCoefficients[2];
    s = r2 * s + SinCoefficients[3];
    s = r2 * s - SinCoefficients[4];
    s = r2 * s + 1.0f;
    *pOutSin = r * s;

    f32 c = CosCoefficients[1] - r2 * CosCoefficients[0];
    c = r2 * c - CosCoefficients[2];
    c = r2 * c + CosCoefficients[3];
    c = r2 * c - CosCoefficients[4];
    c = r2 * c + 1.0f;
    *pOutCos = cosSign * c;
}

}  // namespace nn::util
