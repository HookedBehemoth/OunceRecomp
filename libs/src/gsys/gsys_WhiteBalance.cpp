#include "gsys/gsys_WhiteBalance.h"
#include "nn/util/util_Math.h"

#include "nn/util/util_Memory.h"

namespace gsys {
namespace {

using Matrix3 = f32[3][3];

/// Cone responses of XYZ colors (Bradford), and the way back
constexpr Matrix3 kXyzToCone = {{0.8951f, 0.2664f, -0.1614f}, {-0.7502f, 1.7135f, 0.0367f}, {0.0389f, -0.0685f, 1.0296f}};
constexpr Matrix3 kConeToXyz = {
    {0.9869929f, -0.1470543f, 0.1599627f}, {0.4323053f, 0.5183603f, 0.0492912f}, {-0.0085287f, 0.0400428f, 0.9684867f}};
constexpr nn::util::Float3 kConeOfD65 = {0.941379249f, 1.04043639f, 1.0897665f};

constexpr Matrix3 kRgbToXyz = {
    {0.4124564f, 0.3575761f, 0.1804375f}, {0.2126729f, 0.7151522f, 0.0721750f}, {0.0193339f, 0.1191920f, 0.9503041f}};
constexpr Matrix3 kXyzToRgb = {{3.2409699f, -1.5373832f, -0.498610765f},
                               {-0.969243646f, 1.8759675f, 0.0415550582f},
                               {0.0556300804f, -0.203976959f, 1.0569715f}};

void Multiply(Matrix3& out, const Matrix3& a, const Matrix3& b) {
    for (s32 i = 0; i < 3; i++) {
        for (s32 j = 0; j < 3; j++) {
            out[i][j] = nn::util::math::fma(a[i][2], b[2][j], nn::util::math::fma(a[i][1], b[1][j], a[i][0] * b[0][j]));
        }
    }
}

/// The color of daylight at a temperature (x, y)
nn::util::Float2 CalcDaylight(f32 temperature) {
    constexpr f32 kPlanckCorrection = 1.00055635f;   // 1.4388 / 1.438
    constexpr f32 kWarmEnd = 7000.0f;
    const f32 inverse = 0.999443948f / temperature;
    f32 x;
    if (temperature * kPlanckCorrection > kWarmEnd) {
        x = nn::util::math::fma(nn::util::math::fma(nn::util::math::fma(-2.0064e9f, inverse, 1901800.0f), inverse, 247.48f), inverse, 0.23704f);
    } else {
        x = nn::util::math::fma(nn::util::math::fma(nn::util::math::fma(-4.607e9f, inverse, 2967800.0f), inverse, 99.11f), inverse, 0.244063f);
    }
    return {x, -nn::util::math::fma(nn::util::math::fma(x, 3.0f, -2.87f), x, 0.275f)};
}

/// The color of a black body at a temperature (u, v)
nn::util::Float2 CalcBlackBody(f32 t) {
    const f32 t2 = t * t;
    const auto polynomial = [&](f32 c0, f32 c1, f32 c2) { return nn::util::math::fma(t2, c2, nn::util::math::fma(t, c1, c0)); };
    return {polynomial(0.860117757f, 1.54118254e-4f, 1.28641212e-7f) / polynomial(1.0f, 8.42420235e-4f, 7.08145163e-7f),
            polynomial(0.317398726f, 4.22806245e-5f, 4.20481691e-8f) / polynomial(1.0f, -2.89741816e-5f, 1.61456053e-7f)};
}

nn::util::Float2 Normalize(const nn::util::Float2& v) {
    constexpr f32 kMinLength = 9.094947e-14f;
    const f32 length = nn::util::math::sqrt(nn::util::math::fma(v.x, v.x, v.y * v.y));
    if (length <= kMinLength) return {0.0f, 0.0f};   // (a length past the float range does not come up)
    const f32 scale = 1.0f / length;
    return {scale * v.x, scale * v.y};
}

nn::util::Float2 ConvertUvToXy(const nn::util::Float2& uv) {
    const f32 w = nn::util::math::fma(uv.x, 2.0f, -(uv.y * 8.0f)) + 4.0f;
    return {uv.x * 3.0f / w, (uv.y + uv.y) / w};
}

/// The white (x, y) at a temperature, moved by the tint across the line of temperatures
nn::util::Float2 CalcWhite(f32 temperature, f32 tint) {
    constexpr f32 kDaylightBegin = 4000.0f;
    constexpr f32 kTintScale = 0.05f;
    const nn::util::Float2 uv = CalcBlackBody(temperature);
    const nn::util::Float2 direction = Normalize(uv);
    const f32 distance = tint * kTintScale;
    const nn::util::Float2 xy = ConvertUvToXy(uv);
    const nn::util::Float2 tinted = ConvertUvToXy({nn::util::math::fma(-direction.y, distance, uv.x), nn::util::math::fma(direction.x, distance, uv.y)});
    const nn::util::Float2 base = temperature < kDaylightBegin ? xy : CalcDaylight(temperature);
    return {base.x + (tinted.x - xy.x), base.y + (tinted.y - xy.y)};
}

/// The matrix (XYZ) that turns a white into D65
void CalcAdaptation(Matrix3& out, const nn::util::Float2& white) {
    constexpr f32 kMinY = 1.0e-6f;
    const f32 y = nn::util::math::fmax(white.y, kMinY);
    const f32 x = white.x / y;
    const f32 z = (1.0f - (white.x + white.y)) / y;
    const f32 d65[3] = {kConeOfD65.x, kConeOfD65.y, kConeOfD65.z};
    f32 scale[3];
    for (s32 k = 0; k < 3; k++) {
        scale[k] = d65[k] / nn::util::math::fma(z, kXyzToCone[k][2], nn::util::math::fma(x, kXyzToCone[k][0], kXyzToCone[k][1]));
    }
    for (s32 i = 0; i < 3; i++) {
        for (s32 j = 0; j < 3; j++) {
            // (which of the first two products is rounded by itself: as the engine's code)
            const s32 first = i != j && i < 2 && j < 2 ? 1 : 0;
            const auto factor = [&](s32 k) { return kConeToXyz[i][k] * kXyzToCone[k][j]; };
            const f32 sum = nn::util::math::fma(scale[1 - first], factor(1 - first), scale[first] * factor(first));
            out[i][j] = nn::util::math::fma(scale[2], factor(2), sum);
        }
    }
}

/// kXyzToRgb * m (in each row the negative one of the first two products is rounded by itself: as the engine's code)
void ConvertToRgb(Matrix3& out, const Matrix3& m) {
    for (s32 i = 0; i < 3; i++) {
        const s32 negative = i == 1 ? 0 : 1;
        for (s32 j = 0; j < 3; j++) {
            const f32 first = kXyzToRgb[i][negative] * m[negative][j];
            out[i][j] = nn::util::math::fma(m[2][j], kXyzToRgb[i][2], nn::util::math::fma(m[1 - negative][j], kXyzToRgb[i][1 - negative], first));
        }
    }
}

}  // namespace

void EnvWhiteBalance::CalcRows() {
    Matrix3 adaptation, toRgb, result;
    CalcAdaptation(adaptation, CalcWhite(temperature, tint));
    ConvertToRgb(toRgb, adaptation);
    Multiply(result, toRgb, kRgbToXyz);
    for (s32 i = 0; i < 3; i++) rows[i] = {result[i][0], result[i][1], result[i][2]};
}

void EnvWhiteBalance::Update() {
    CalcRows();
    block.FlipCopy();
    block.WriteMember(Member_Settings, {temperature, tint, 0.0f, 0.0f});
    for (s32 i = 0; i < 3; i++) nn::util::CopyMemory(block.GetMemberData(Member_Rows + i), &rows[i], sizeof(rows[i]));
    block.FlushCurrentCopy();
}

}  // namespace gsys
