// The sine and cosine from a table of 256 angles, as the texture matrices use them.
#include "nn/util/util_Trigonometric.h"

namespace nn::util {
namespace {

constexpr s32 SampleCount = 256;
constexpr s32 QuarterCount = SampleCount / 4;

// The table's cosines from 0 to a quarter turn. They are a little larger than the true ones.
constexpr f32 QuarterCosines[QuarterCount + 1] = {
    1.0f, 0.9997365f, 0.99883306f, 0.997328f, 0.9952222f, 0.9925169f, 0.98921376f, 0.9853147f,
    0.9808222f, 0.9757389f, 0.9700678f, 0.96381235f, 0.95697635f, 0.9495639f, 0.9415795f, 0.9330279f,
    0.9239143f, 0.9142442f, 0.90402335f, 0.8932579f, 0.8819545f, 0.87011975f, 0.8577609f, 0.84488535f,
    0.83150095f, 0.8176156f, 0.8032378f, 0.7883761f, 0.7730396f, 0.7572374f, 0.740979f, 0.72427434f,
    0.7071334f, 0.6895665f, 0.67158425f, 0.65319747f, 0.6344172f, 0.61525476f, 0.5957217f, 0.57582986f,
    0.55559117f, 0.5350178f, 0.5141221f, 0.49291676f, 0.47141448f, 0.44962826f, 0.42757118f, 0.40525657f,
    0.38269785f, 0.35990858f, 0.33690253f, 0.31369355f, 0.2902956f, 0.2667228f, 0.24298933f, 0.21910949f,
    0.19509767f, 0.17096832f, 0.146736f, 0.12241528f, 0.09802083f, 0.07356733f, 0.049069524f, 0.024542153f,
    0.0f,
};

// Any index: the angles repeat after a turn
f32 GetSampleCosine(s32 index) {
    s32 i = index & (SampleCount - 1);
    if (i > SampleCount / 2) i = SampleCount - i;
    return i <= QuarterCount ? QuarterCosines[i] : -QuarterCosines[SampleCount / 2 - i];
}

f32 GetSampleSine(s32 index) { return GetSampleCosine(index - QuarterCount); }

}  // namespace

void SinCosSample(f32* pOutSin, f32* pOutCos, f32 radian) {
    // 1 / 2^32 turns: the top 8 bits are the table's index, the rest is how far it is to the next
    constexpr f32 UnitsPerRadian = 683565248.0f;
    constexpr s32 FractionBits = 24;
    constexpr s64 FractionOne = 1ll << FractionBits;
    const s64 angle = static_cast<s64>(radian * UnitsPerRadian);
    const s32 index = static_cast<s32>(angle >> FractionBits & (SampleCount - 1));
    const f32 ratio = static_cast<f32>(angle & (FractionOne - 1)) / static_cast<f32>(FractionOne);
    const f32 sine = GetSampleSine(index);
    const f32 cosine = GetSampleCosine(index);
    *pOutSin = sine + (GetSampleSine(index + 1) - sine) * ratio;
    *pOutCos = cosine + (GetSampleCosine(index + 1) - cosine) * ratio;
}

}  // namespace nn::util
