#include "gsys/gsys_VolumeFogArea.h"
#include "nn/util/util_Math.h"

namespace gsys {

namespace {

f32 ToDensity(f32 exponent) {
    return nn::util::math::fma(exponent, -8.0f, 7.0f);
}

}  // namespace

void VolumeFogArea::FillRecord(EnvFogRecord& record, const VolumeFogCommonParam& param) const {
    record.enableHeightDecreasingDensity =
        param.EnableHeightDecreasingDensity();
    if (record.enableHeightDecreasingDensity == 1) {
        record.useHeightMap = param.UseHeightMap();
        record.heightAndNoise.x = param.HeightFalloff();
        const f32 paramHeight = param.HeightYOffset();
        record.heightAndNoise.y = (record.useHeightMap & 1) == 0 ? height + paramHeight : paramHeight;
    }
    record.heightAndNoise.z = param.NoiseStrength();

    record.nearDensity = param.NearDensity();
    record.nearFadeStart = param.NearFadeStart();
    record.nearFadeEnd = param.NearFadeEnd();
    record.farDensity = param.FarDensity();
    record.farFadeStart = param.FarFadeStart();
    record.farFadeEnd = param.FarFadeEnd();

    record.color = param.MieScatterRate();
    record.colorDensity = ToDensity(record.color.w);
    record.mieAnisotropy = param.MieScatterAnisotropy();
    record.rayleighDensity = ToDensity(param.RayleighScatterRate());
    record.mulColor = param.AbsorptionRate();
    record.mulColorDensity = ToDensity(record.mulColor.w);
    record.emissionColor = param.EmissionRate();
    record.emissionDensity = ToDensity(record.emissionColor.w);
}

}  // namespace gsys
