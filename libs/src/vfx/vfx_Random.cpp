#include "nn/util/util_Math.h"
#include "nn/vfx/vfx_Random.h"

#include "nn/util/util_Trigonometric.h"

namespace nn::vfx {

void Random::Seed(u32 seed) {
    m_Generator.Initialize(seed);
    m_Seeded = 1;
}

u32 Random::GetU32() {
    return m_Generator.GenerateRandomU32();
}

f32 Random::GetF32() {
    return static_cast<f32>(m_Generator.GenerateRandomU32() >> 8) / 16777216.0f;
}

f32 Random::GetF32Signed() {
    return Random::GetF32() * 2.0f - 1.0f;
}

u32 Random::GetU32Below(u32 end) {
    return end != 0 ? Random::GetU32() % end : 0;
}

nn::util::Float3 GetRandomUnitVector(Random* pRandom) {
    const f32 y = pRandom->GetF32Signed();
    const f32 radius = nn::util::math::sqrt(nn::util::math::fma(-y, y, 1.0f));
    const f32 unit = pRandom->GetF32();
    f32 sine, cosine;
    nn::util::VectorSinCosEst(&sine, &cosine, (unit + unit) * 3.1415927f);
    return {radius * cosine, y, radius * sine};
}

}  // namespace nn::vfx
