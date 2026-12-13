#include "gsys/gsys_VolumeFogArea.h"

namespace gsys {

const agl::utl::ParameterTypeId VolumeFogAreaParamTypeId{};

namespace {

template <typename T>
T GetValue(const VolumeFogAreaParam& param, T VolumeFogAreaParam::*pValue, u8 VolumeFogAreaParam::*pOwn) {
    return agl::utl::GetInheritedValue(&param, pValue, pOwn, VolumeFogAreaParamTypeId);
}

f32 ToDensity(f32 exponent) {
    return exponent * -8.0f + 7.0f;
}

}  // namespace

void VolumeFogArea::FillRecord(EnvFogRecord& record, const VolumeFogAreaParam& param) const {
    using Param = VolumeFogAreaParam;
    record.enableHeightDecreasingDensity =
        GetValue(param, &Param::enableHeightDecreasingDensity, &Param::ownEnableHeightDecreasingDensity);
    if (record.enableHeightDecreasingDensity == 1) {
        record.useHeightMap = GetValue(param, &Param::useHeightMap, &Param::ownUseHeightMap);
        record.heightAndNoise.x = GetValue(param, &Param::heightFalloff, &Param::ownHeightFalloff);
        const f32 paramHeight = GetValue(param, &Param::heightYOffset, &Param::ownHeightYOffset);
        record.heightAndNoise.y = (record.useHeightMap & 1) == 0 ? height + paramHeight : paramHeight;
    }
    record.heightAndNoise.z = GetValue(param, &Param::noiseStrength, &Param::ownNoiseStrength);

    record.nearDensity = GetValue(param, &Param::nearDensity, &Param::ownNearDensity);
    record.nearFadeStart = GetValue(param, &Param::nearFadeStart, &Param::ownNearFadeStart);
    record.nearFadeEnd = GetValue(param, &Param::nearFadeEnd, &Param::ownNearFadeEnd);
    record.farDensity = GetValue(param, &Param::farDensity, &Param::ownFarDensity);
    record.farFadeStart = GetValue(param, &Param::farFadeStart, &Param::ownFarFadeStart);
    record.farFadeEnd = GetValue(param, &Param::farFadeEnd, &Param::ownFarFadeEnd);

    record.color = GetValue(param, &Param::mieScatterRate, &Param::ownMieScatterRate);
    record.colorDensity = ToDensity(record.color.w);
    record.mieAnisotropy = GetValue(param, &Param::mieScatterAnisotropy, &Param::ownMieScatterAnisotropy);
    record.rayleighDensity = ToDensity(GetValue(param, &Param::rayleighScatterRate, &Param::ownRayleighScatterRate));
    record.mulColor = GetValue(param, &Param::absorptionRate, &Param::ownAbsorptionRate);
    record.mulColorDensity = ToDensity(record.mulColor.w);
    record.emissionColor = GetValue(param, &Param::emissionRate, &Param::ownEmissionRate);
    record.emissionDensity = ToDensity(record.emissionColor.w);
}

}  // namespace gsys
