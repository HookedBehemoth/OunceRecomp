#include "gsys/gsys_SceneShadingAnalyzer.h"
#include "nn/os/os_Atomic.h"
#include "nn/util/util_Math.h"

#include <limits>

namespace gsys {

const agl::utl::ParameterTypeId SceneShadingAnalyzerParamTypeId{&engine::pSceneShadingAnalyzerParamType,
                                                                engine::pParamTypeVtable};

namespace {

using nn::util::Float3;
using nn::util::Float4;

constexpr f32 SumScale = 1.0f / 256.0f;

/// The block's current copy, ready for the CPU to read
template <typename T>
T& BeginRead(const agl::ShaderStorageBlock& block) {
    block.InvalidateCurrentCopy();
    block.AskCpuRead(sizeof(T));
    return *reinterpret_cast<T*>(block.GetMemberAddress(0));
}

f32 AtLeast(f32 value, f32 least) { return value < least ? least : value; }   // (a NaN stays)

f32 Saturate(f32 value) {
    if (value < 0.0f) return 0.0f;
    return value > 1.0f ? 1.0f : value;
}

Float3 NormalizeNegative(const Float3& v) {
    constexpr f32 ShortestLength = 9.094947e-14f;
    constexpr f32 OverflowScale = 3.1298223e-20f;
    const auto length = [](const Float3& a) { return nn::util::math::sqrt(nn::util::math::fma(a.z, a.z, nn::util::math::fma(a.y, a.y, a.x * a.x))); };
    Float3 negative{-v.x, -v.y, -v.z};
    f32 size = length(negative);
    if (size <= ShortestLength) return {0.0f, 0.0f, 0.0f};
    if (size == std::numeric_limits<f32>::infinity()) {
        negative = {negative.x * OverflowScale, negative.y * OverflowScale, negative.z * OverflowScale};
        size = length(negative);
    }
    const f32 scale = 1.0f / size;
    return {negative.x * scale, negative.y * scale, negative.z * scale};
}

}  // namespace

void MovingAverage::Add(f32 value, s32 frameCount) {
    ++count;
    if (count > frameCount) {
        count = static_cast<u8>(frameCount);
        sum -= GetSlot();
    }
    GetSlot() = value;
    sum += value;
    mean = sum / static_cast<f32>(count);
    const s32 next = position + 1;
    position = static_cast<u8>(frameCount != 0 ? next % frameCount : next);
}

void SceneShadingAnalyzer::UpdateA(bool restarts) {
    const bool isFixed = NN_UTIL_HAS_ANY(fixedFlags, SceneShadingFixedFlag::A);
    f32 value = mode == Mode::One ? 1.0f : 0.0f;
    if (mode == Mode::Read) {
        auto& sums = BeginRead<LightSumBlock>(sumsA);
        value = isFixed ? fixedA : nn::util::math::fma(scaleA * SumScale, sums.sum - 256.0f, 1.0f);
        sums.sum = 0.0f;
        sumsA.FlushCurrentCopy();
    }
    if (restarts && !isFixed) return;

    averageA.Add(value, pParamResource->pParam->Inherited<&SceneShadingAnalyzerParam::shadowRatioSmoothingFrameNum>());
    fixedFlags = fixedFlags & ~SceneShadingFixedFlag::A;
}

void SceneShadingAnalyzer::UpdateB(bool skips) {
    auto& sums = BeginRead<LightSumBlock>(sumsB);
    const bool isFixed = NN_UTIL_HAS_ANY(fixedFlags, SceneShadingFixedFlag::B);
    f32 value = fixedB;
    if (!isFixed) {
        value = 0.0f;
        if (highB > lowB) {
            const f32 sum = sums.unk0c * SumScale;
            value = Saturate(((nn::util::math::isnan(sum) ? lowB : sum) - lowB) / (highB - lowB));
        }
    }
    if (isFixed || !skips) {
        averageB.Add(1.0f - value,
                     pParamResource->pParam->Inherited<&SceneShadingAnalyzerParam::probeRatioSmoothingFrameNum>());
        fixedFlags = fixedFlags & ~SceneShadingFixedFlag::B;
    }
    sums.sum = 0.0f;
    sums.unk04 = 0.0f;
    sums.unk08 = 0.0f;
    sums.unk0c = 0.0f;
    sumsB.FlushCurrentCopy();
}

void SceneShadingAnalyzer::UpdateTint(const RmScene& scene) {
    auto& block = BeginRead<SceneTintBlock>(tint);
    const f32 scale = scene.baseExposureScale;
    const Float4 color{tintColor.x * scale, tintColor.y * scale, tintColor.z * scale, tintColor.w * scale};
    block = {};
    for (Float4& blockTint : block.tints) blockTint = color;
    tint.FlushCurrentCopy();
    tint.InvalidateCurrentCopy();
}

void SceneShadingAnalyzer::UpdateC() {
    auto& sums = BeginRead<LightSumBlock>(sumsC);
    const f32 value = NN_UTIL_HAS_ANY(fixedFlags, SceneShadingFixedFlag::C) ? fixedC : sums.sum * SumScale;
    fixedFlags = fixedFlags & ~SceneShadingFixedFlag::C;
    sums.sum = 0.0f;
    sumsC.FlushCurrentCopy();
    averageC.Add(value,
                 pParamResource->pParam->Inherited<&SceneShadingAnalyzerParam::innerMaskRatioSmoothingFrameNum>());
}

void SceneShadingAnalyzer::UpdateLight(const RmScene& scene) {
    const RmSkyGround& sky = *scene.pSkySource;
    SceneLightBlock block;
    block.direction = NormalizeNegative(sky.sunDirection);
    block.zenithAngleScale = sky.zenithAngleScale;
    block.unk10 = unk37c;
    block.adhocFogDensity = scene.exposureScale * sky.adhocFogColor.w;
    const bool isLit = block.adhocFogDensity > 0.0f;
    block.adhocFogAttenuationGround = isLit ? AtLeast(sky.adhocFogAttenuationGround, 0.0f) : 0.0f;
    block.adhocFogAttenuationSky = isLit ? AtLeast(sky.adhocFogAttenuationSky, 0.5f) : 1.0f;
    block.adhocFogAttenuationSkyMinScale = isLit ? AtLeast(sky.adhocFogAttenuationSkyMinScale, 0.0f) : 1.0f;
    block.adhocFogColor = {sky.adhocFogColor.x, sky.adhocFogColor.y, sky.adhocFogColor.z, 1.0f};

    light.FlipCopy();
    *reinterpret_cast<SceneLightBlock*>(light.GetMemberAddress(0)) = block;
    light.FlushCurrentCopy();
}

void SceneShadingAnalyzer::Update(u32 flags) {
    if ((flags & 1) == 0) return;

    nn::os::AtomicRef<u32> state(stateFlags);
    const u32 seen = state.load();
    const bool restarts = (seen & State_Restart) != 0;
    const bool restarted = (seen & State_Restarted) != 0;
    if (restarts) {
        state.fetch_and(~State_Restart);
        state.fetch_or(State_Restarted);
    }
    if (restarted) state.fetch_and(~State_Restarted);

    if (skipsUpdate == 1) {
        skipsUpdate = 0;
        return;
    }
    const RmScene& scene = *s_pEnvPlayer->pScene;
    UpdateA(restarts);
    UpdateB(restarts || restarted);
    UpdateTint(scene);
    UpdateC();
    UpdateLight(scene);
}

}  // namespace gsys
