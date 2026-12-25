#include "gsys/gsys_Ssao.h"
#include "nn/util/util_Math.h"

#include <iterator>

namespace gsys {
namespace {

/// The turns of the samples' spiral, for 1 to 16 samples (chosen so that the samples do not line up)
constexpr f32 kSpiralAngles[] = {18.849556f, 18.849556f, 31.415928f, 31.415928f, 56.548668f, 43.9823f, 56.548668f, 43.9823f,
                                 43.9823f,   43.9823f,   43.9823f,   43.9823f,   56.548668f, 31.415928f, 31.415928f, 31.415928f};
constexpr f32 kOtherSpiralAngle = 43.9823f;

/// A bell curve over the pixel and those beside it. The outer weights are raised, the middle one is not.
void CalcBlurWeights(SsaoBlurUniform& uniform) {
    constexpr f32 kMinSum = 1.1920929e-7f;
    constexpr f32 kRaise = 0.3f;
    const u32 count = uniform.count;
    if (count == 0) return;

    f32 curve[SsaoBlurUniform::WeightCount] = {};
    const f32 last = static_cast<f32>(count) - 1.0f;
    curve[0] = nn::util::math::exp(-0.0f / last);
    f32 sum = curve[0];
    for (u32 i = 1; i < count; i++) {
        curve[i] = nn::util::math::exp(-(static_cast<f32>(i * i) * (1.0f / last)));
        sum += curve[i] * 2.0f;
    }
    if (sum < kMinSum) sum = kMinSum;
    uniform.weights[0].x = curve[0] / sum;
    for (u32 i = 1; i < count; i++) uniform.weights[i].x = curve[i] * (1.0f / sum) + kRaise;
}

}  // namespace

void SsaoDetectUniform::SetRadius(f32 newRadius) {
    radius = newRadius;
    invRadiusSquare = 1.0f / (newRadius * newRadius);
}

void SsaoDetectUniform::SetSampleCount(u32 count) {
    const u32 spiral = count - 1;
    spiralAngle = spiral < std::size(kSpiralAngles) ? kSpiralAngles[spiral] : kOtherSpiralAngle;
    sampleCount = count;
    invSampleCount = 1.0f / static_cast<f32>(count);
}

void Ssao::UpdateBlur() {
    constexpr s32 Member_Blur = 0;
    if (isOn != 1) return;
    SsaoBlurUniform uniform;
    uniform.count = static_cast<u32>(blurSize.ref() + 2);
    uniform.depthThreshold = blurDepthThreshold.ref();
    CalcBlurWeights(uniform);

    blurBlock.FlipCopy();
    u8* pData = blurBlock.GetMemberData(Member_Blur);
    auto& written = *reinterpret_cast<SsaoBlurUniform*>(pData);
    for (u32 i = 0; i < SsaoBlurUniform::WeightCount; i++) written.weights[i].x = uniform.weights[i].x;
    written.count = uniform.count;
    written.depthThreshold = uniform.depthThreshold;
    blurBlock.FlushCurrentCopy();
}

void Ssao::UpdateView(const sead::Frustum& frustum, u32 viewIndex) {
    constexpr s32 Member_Detect = 0;
    if (isOn != 1) return;
    SsaoDetectUniform uniform;
    uniform.view.defaultFovy = 1.0f;
    uniform.view.invAspect = 0.5625f;
    uniform.view.Set(frustum);
    const f32 tangent = frustum.tanHalfFovy;
    uniform.screenToViewScale = {-(tangent * frustum.aspect), -tangent};
    uniform.screenToViewOffset = {uniform.screenToViewScale.x * (frustum.offset.x + frustum.offset.x),
                                  tangent * -2.0f * frustum.offset.y};
    uniform.SetRadius(radius.ref());
    uniform.maxRadius = maxRadius.ref();
    uniform.bias = bias.ref();
    uniform.detectIntensity = detectIntensity.ref();
    uniform.intensity = intensity.ref();
    uniform.SetSampleCount(static_cast<u32>(sampleCount.ref()));
    uniform.mipBias = static_cast<f32>(mipBias.ref());
    uniform.maxMipLevel = static_cast<f32>(maxMipLevel.ref());
    uniform.maxViewZ = maxViewZ.ref();
    uniform.powerExponent = powerExponent.ref();

    agl::UniformBlock& block = pViews[viewIndex < viewCount ? viewIndex : 0].detectBlock;
    block.FlipCopy();
    u8* pData = block.GetMemberData(Member_Detect);
    *reinterpret_cast<SsaoDetectUniform*>(pData) = uniform;
    block.FlushCurrentCopy();
}

}  // namespace gsys
