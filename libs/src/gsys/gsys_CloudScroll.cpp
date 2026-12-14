#include "gsys/gsys_CloudScroll.h"
#include "nn/util/util_Math.h"
#include "nn/util/util_MinMax.h"

#include "sead/sead_Random.h"

namespace gsys {

const agl::utl::ParameterTypeId CloudLayerParamTypeId{};

namespace {

constexpr f32 kTwoPi = 6.2831855f;
constexpr f32 kInverseTwoPi = 0.15915494f;

f32 Fraction(f32 x) {
    return x - nn::util::math::floor(x);
}

}  // namespace

void CloudScroll::Update(const CloudWind& frameWind) {
    wind = frameWind;
    isRestarted = 0;

    // A tenth of the wind's speed is the full strength
    const f32 strength = nn::util::Clamp(frameWind.speed * 0.1f, 0.0f, 1.0f);
    scrollSpeed = strength * 0.0003f;
    phaseSpeed = strength * 0.3f;

    if (frameWind.isTranslationSet == 1) {
        translation = frameWind.translation;
    } else {
        const f32 distance = frameWind.frames * 0.000525f * strength;
        translation.x += distance * frameWind.direction.x;
        translation.y += distance * frameWind.direction.y;
    }
    translation.x = Fraction(translation.x);
    translation.y = Fraction(translation.y);

    for (CloudLayer& layer : layers) {
        layer.frames = frameWind.frames;
        layer.direction = frameWind.direction;
        layer.scrollSpeed = scrollSpeed;
        layer.phaseSpeed = phaseSpeed;
        const f32 phase = layer.phase + layer.pOwner->pParam->Inherited<&CloudLayerParam::phaseSpeed>() * (frameWind.frames * phaseSpeed);
        layer.phase = phase - kTwoPi * nn::util::math::floor(phase * kInverseTwoPi);
    }
}

void CloudScroll::Restart(u32 seed, const nn::util::Float2& position) {
    sead::Random random(seed);
    for (CloudLayer& layer : layers) {
        layer.phase = random.GetF32() * kTwoPi;
        for (nn::util::Float2& offset : layer.offsets) {
            offset.x = position.x + random.GetF32() * 100.0f;
            offset.y = position.y + random.GetF32() * 100.0f;
        }
    }
    isRestarted = 1;
}

}  // namespace gsys
