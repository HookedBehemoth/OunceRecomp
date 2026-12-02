#include "gsys/gsys_WhiteBalance.h"

#include <cmath>

#include "nn/util/util_Memory.h"
#include "sead/sead_Vector.h"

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
constexpr Matrix3 kXyzToRgb = {{3.2409699f, -1.5373832f, -0.4986108f},
                               {-0.9692436f, 1.8759675f, 0.0415551f},
                               {0.0556301f, -0.2039770f, 1.0569715f}};

void Multiply(Matrix3& out, const Matrix3& a, const Matrix3& b) {
    for (s32 i = 0; i < 3; i++) {
        for (s32 j = 0; j < 3; j++) out[i][j] = a[i][0] * b[0][j] + a[i][1] * b[1][j] + a[i][2] * b[2][j];
    }
}

/// The color of daylight at a temperature (x, y)
nn::util::Float2 CalcDaylight(f32 temperature) {
    constexpr f32 kPlanckCorrection = 1.00055635f;   // 1.4388 / 1.438
    constexpr f32 kWarmEnd = 7000.0f;
    const f32 inverse = 0.999443948f / temperature;
    f32 x;
    if (temperature * kPlanckCorrection > kWarmEnd) {
        x = 0.23704f + inverse * (247.48f + inverse * (1901800.0f - inverse * 2.0064e9f));
    } else {
        x = 0.244063f + inverse * (99.11f + inverse * (2967800.0f - inverse * 4.607e9f));
    }
    return {x, -(x * (x * 3.0f + -2.87f) + 0.275f)};
}

/// The color of a black body at a temperature (u, v)
nn::util::Float2 CalcBlackBody(f32 t) {
    const f32 t2 = t * t;
    return {(0.860117757f + 1.54118254e-4f * t + 1.28641212e-7f * t2) / (1.0f + 8.42420235e-4f * t + 7.08145163e-7f * t2),
            (0.317398726f + 4.22806245e-5f * t + 4.20481691e-8f * t2) / (1.0f - 2.89741816e-5f * t + 1.61456053e-7f * t2)};
}

nn::util::Float2 ConvertUvToXy(const nn::util::Float2& uv) {
    const f32 w = uv.x * 2.0f - uv.y * 8.0f + 4.0f;
    return {uv.x * 3.0f / w, (uv.y + uv.y) / w};
}

/// The white (x, y) at a temperature, moved by the tint across the line of temperatures
nn::util::Float2 CalcWhite(f32 temperature, f32 tint) {
    constexpr f32 kDaylightBegin = 4000.0f;
    constexpr f32 kTintScale = 0.05f;
    const nn::util::Float2 uv = CalcBlackBody(temperature);
    const nn::util::Float3 direction = sead::NormalizeVector({uv.x, uv.y, 0.0f});
    const f32 distance = tint * kTintScale;
    const nn::util::Float2 xy = ConvertUvToXy(uv);
    const nn::util::Float2 tinted = ConvertUvToXy({uv.x - direction.y * distance, uv.y + direction.x * distance});
    const nn::util::Float2 base = temperature < kDaylightBegin ? xy : CalcDaylight(temperature);
    return {base.x + (tinted.x - xy.x), base.y + (tinted.y - xy.y)};
}

/// The matrix (XYZ) that turns a white into D65
void CalcAdaptation(Matrix3& out, const nn::util::Float2& white) {
    constexpr f32 kMinY = 1.0e-6f;
    const f32 y = std::fmax(white.y, kMinY);
    const f32 xyz[3] = {white.x / y, 1.0f, (1.0f - (white.x + white.y)) / y};
    const f32 d65[3] = {kConeOfD65.x, kConeOfD65.y, kConeOfD65.z};
    f32 scale[3];
    for (s32 k = 0; k < 3; k++) {
        scale[k] = d65[k] / (kXyzToCone[k][0] * xyz[0] + kXyzToCone[k][1] * xyz[1] + kXyzToCone[k][2] * xyz[2]);
    }
    for (s32 i = 0; i < 3; i++) {
        for (s32 j = 0; j < 3; j++) {
            out[i][j] = 0.0f;
            for (s32 k = 0; k < 3; k++) out[i][j] += kConeToXyz[i][k] * kXyzToCone[k][j] * scale[k];
        }
    }
}

}  // namespace

void EnvWhiteBalance::CalcRows() {
    Matrix3 adaptation, toRgb, result;
    CalcAdaptation(adaptation, CalcWhite(temperature, tint));
    Multiply(toRgb, kXyzToRgb, adaptation);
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
