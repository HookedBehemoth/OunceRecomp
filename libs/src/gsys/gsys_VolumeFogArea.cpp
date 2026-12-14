#include "gsys/gsys_VolumeFogArea.h"

namespace gsys {

const agl::utl::ParameterTypeId VolumeFogAreaParamTypeId{};

namespace {

f32 ToDensity(f32 exponent) {
    return exponent * -8.0f + 7.0f;
}

}  // namespace

void VolumeFogArea::FillRecord(EnvFogRecord& record, const VolumeFogAreaParam& param) const {
    using Param = VolumeFogAreaParam;
    record.enableHeightDecreasingDensity =
        param.Inherited<&Param::enableHeightDecreasingDensity>();
    if (record.enableHeightDecreasingDensity == 1) {
        record.useHeightMap = param.Inherited<&Param::useHeightMap>();
        record.heightAndNoise.x = param.Inherited<&Param::heightFalloff>();
        const f32 paramHeight = param.Inherited<&Param::heightYOffset>();
        record.heightAndNoise.y = (record.useHeightMap & 1) == 0 ? height + paramHeight : paramHeight;
    }
    record.heightAndNoise.z = param.Inherited<&Param::noiseStrength>();

    record.nearDensity = param.Inherited<&Param::nearDensity>();
    record.nearFadeStart = param.Inherited<&Param::nearFadeStart>();
    record.nearFadeEnd = param.Inherited<&Param::nearFadeEnd>();
    record.farDensity = param.Inherited<&Param::farDensity>();
    record.farFadeStart = param.Inherited<&Param::farFadeStart>();
    record.farFadeEnd = param.Inherited<&Param::farFadeEnd>();

    record.color = param.Inherited<&Param::mieScatterRate>();
    record.colorDensity = ToDensity(record.color.w);
    record.mieAnisotropy = param.Inherited<&Param::mieScatterAnisotropy>();
    record.rayleighDensity = ToDensity(param.Inherited<&Param::rayleighScatterRate>());
    record.mulColor = param.Inherited<&Param::absorptionRate>();
    record.mulColorDensity = ToDensity(record.mulColor.w);
    record.emissionColor = param.Inherited<&Param::emissionRate>();
    record.emissionDensity = ToDensity(record.emissionColor.w);
}

}  // namespace gsys
