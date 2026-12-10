// The numbers of the depth of field's final picture.
#include <algorithm>

#include "agl/agl_OcclusionDepth.h"
#include "gsys/gsys_PostStage.h"
#include "nn/util/util_Math.h"
#include "nn/util/util_MinMax.h"

namespace gsys {

namespace {

constexpr f32 kMinDepthRange = 0.1f;

/// A depth's weight is depth * scale + offset
struct DepthWeight {
    f32 scale = 0.0f;
    f32 offset = 0.0f;
};

/// From no weight at `zero` to all of it at `one`; depths are fractions of the range for a linear depth
DepthWeight MakeDepthWeight(const DofDraw& draw, f32 zero, f32 one) {
    const f32 range = draw.farZ - draw.nearZ;
    const bool isLinear = draw.flagA == 1;
    DepthWeight weight;
    weight.scale = (isLinear ? range : 1.0f) / (one - zero);
    weight.offset = -((isLinear ? (zero - draw.nearZ) / range : zero) * weight.scale);
    return weight;
}

/// More with the distance
DepthWeight MakeFarWeight(const DofDraw& draw, f32 a, f32 b) {
    const f32 first = nn::util::Min(a, b);
    f32 last = nn::util::Max(a, b);
    if (last - first < kMinDepthRange) last += kMinDepthRange;
    return MakeDepthWeight(draw, first, last);
}

/// Less with the distance
DepthWeight MakeNearWeight(const DofDraw& draw, f32 a, f32 b) {
    const f32 first = nn::util::Min(a, b);
    f32 last = nn::util::Max(a, b);
    if (last - first < kMinDepthRange) last += kMinDepthRange;
    return MakeDepthWeight(draw, last, first);
}

/// The depth buffer's value of a distance
f32 CalcClipDepth(const DofDraw& draw, f32 z) {
    const f32 n = draw.nearZ;
    const f32 f = draw.farZ;
    const u32 mode = agl::s_GraphicsDepthMode;
    if (draw.flagB == 1) {
        if (mode == 0) return (z * (f + n) - n * (f + f)) / (z * (n - f));
        return mode == 1 ? n * (z - f) / (z * (n - f)) : 0.0f;
    }
    if (mode == 0) return (z - f) / (n - f) * 2.0f - 1.0f;
    return mode == 1 ? (z - f) / (n - f) : 0.0f;
}

/// The weights of the far blur, the near blur and the color control's two ranges
void MakeWeights(f32 (&outScales)[4], f32 (&outOffsets)[4], const DofDraw& draw) {
    const DofContext& context = *draw.pContext;
    const DepthWeight farWeight = MakeFarWeight(draw, context.start.ref(), context.end.ref());
    DepthWeight nearWeight;
    DepthWeight color;
    DepthWeight reverse;
    if (context.nearEnable.ref() == 1) nearWeight = MakeNearWeight(draw, context.farStart.ref(), context.farEnd.ref());
    if (context.enableColorControl.ref() == 1) {
        const nn::util::Float4& depth = context.colorCtrlDepth.ref();
        color = MakeFarWeight(draw, depth.x, depth.y);
        if (context.enableColorReverse.ref() == 1) {
            // (the difference is never above 0: the engine always moves the first)
            reverse = MakeDepthWeight(draw, nn::util::Max(depth.z, depth.w), nn::util::Min(depth.z, depth.w) + kMinDepthRange);
        } else {
            reverse.scale = 1.0f;
            reverse.offset = 1.0f;
        }
    }
    const f32 scales[4] = {farWeight.scale, nearWeight.scale, color.scale, reverse.scale};
    const f32 offsets[4] = {farWeight.offset, nearWeight.offset, color.offset, reverse.offset};
    std::copy(scales, scales + 4, outScales);
    std::copy(offsets, offsets + 4, outOffsets);
}

}  // namespace

void DofFinalUniform::MakeRange(f32 (&out)[4], const DofDraw& draw) {
    const DofContext& context = *draw.pContext;
    out[0] = 1.0f / draw.nearZ;
    out[1] = (1.0f - draw.nearZ / draw.farZ) / draw.nearZ;
    out[2] = CalcClipDepth(draw, nn::util::Min(context.start.ref(), context.end.ref()));
    out[3] = 0.0f;
    if (context.nearEnable.ref() != 0) out[3] = CalcClipDepth(draw, nn::util::Max(context.farStart.ref(), context.farEnd.ref()));
}

/// Where a program samples depths: from the clip space, and which half of it
void DofFinalUniform::MakeDepthMode(f32 (&out)[4]) {
    const u32 mode = agl::s_GraphicsDepthMode;
    out[0] = mode == 0 ? -1.0f : 0.0f;
    out[1] = mode < 2 ? 1.0f : 0.0f;
}

void DofFinalUniform::MakeNearRange(f32 (&out)[4], const DofDraw& draw) {
    const DepthWeight weight = MakeNearWeight(draw, draw.pContext->farStart.ref(), draw.pContext->farEnd.ref());
    out[0] = 1.0f / draw.nearZ;
    out[1] = (1.0f - draw.nearZ / draw.farZ) / draw.nearZ;
    out[2] = weight.scale;
    out[3] = weight.offset;
}

DofFinalUniform DofFinalUniform::Make(const DofDraw& draw) {
    const DofContext& context = *draw.pContext;
    DofFinalUniform uniform;
    f32 farMax = context.dofFarMax.ref();
    if (draw.flagA == 1) farMax = (farMax - draw.nearZ) / (draw.farZ - draw.nearZ);
    uniform.level[0] = context.level.ref();
    uniform.level[1] = nn::util::math::exp2(context.level.ref());
    uniform.level[2] = farMax;
    uniform.level[3] = 1.0f - context.saturateMin.ref();
    MakeRange(uniform.range, draw);
    MakeDepthMode(uniform.depthMode);
    MakeWeights(uniform.scale, uniform.offset, draw);
    return uniform;
}

bool DofContext::IsIndirectFromFull() const {
    return IsIndirectUsed() && (nn::util::math::floor(level.ref()) == 0.0f || enableIndirectFromFull.ref() == 1);
}

bool DofContext::IsBlurUsed() const {
    return (nearEnable.ref() == 1 || farEnable.ref() == 1) && (level.ref() > 0.0f || IsIndirectFromFull());
}

bool DofStage::IsFinalUsed(const DofContext& context) {
    const bool isEnabled = context.nearEnable.ref() == 1 || context.farEnable.ref() == 1 || context.enableVignettingBlur.ref() == 1;
    return isEnabled && (context.level.ref() > 0.0f || context.IsIndirectFromFull());
}

}  // namespace gsys
