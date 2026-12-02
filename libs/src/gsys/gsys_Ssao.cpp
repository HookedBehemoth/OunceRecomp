#include "gsys/gsys_Ssao.h"

#include <cmath>


namespace gsys {
namespace {

/// A bell curve over the pixel and those beside it. The outer weights are raised, the middle one is not.
void CalcBlurWeights(SsaoBlurUniform& uniform) {
    constexpr f32 kMinSum = 1.1920929e-7f;
    constexpr f32 kRaise = 0.3f;
    const u32 count = uniform.count;
    if (count == 0) return;

    f32 curve[SsaoBlurUniform::WeightCount] = {};
    const f32 last = static_cast<f32>(count) - 1.0f;
    curve[0] = std::exp(-0.0f / last);
    f32 sum = curve[0];
    for (u32 i = 1; i < count; i++) {
        curve[i] = std::exp(-(static_cast<f32>(i * i) * (1.0f / last)));
        sum += curve[i] * 2.0f;
    }
    if (sum < kMinSum) sum = kMinSum;
    uniform.weights[0].x = curve[0] / sum;
    for (u32 i = 1; i < count; i++) uniform.weights[i].x = curve[i] * (1.0f / sum) + kRaise;
}

}  // namespace

void Ssao::UpdateBlur() {
    constexpr s32 Member_Blur = 0;
    if (isOn != 1) return;
    SsaoBlurUniform uniform;
    uniform.count = static_cast<u32>(blurSize.ref() + 2);
    uniform.unk84 = blurUnk84.ref();
    CalcBlurWeights(uniform);

    blurBlock.FlipCopy();
    u8* pData = blurBlock.GetMemberData(Member_Blur);
    auto& written = *reinterpret_cast<SsaoBlurUniform*>(pData);
    for (u32 i = 0; i < SsaoBlurUniform::WeightCount; i++) written.weights[i].x = uniform.weights[i].x;
    written.count = uniform.count;
    written.unk84 = uniform.unk84;
    blurBlock.FlushCurrentCopy();
}

}  // namespace gsys
