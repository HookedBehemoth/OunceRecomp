#include "gsys/gsys_VolumeFogArea.h"

namespace gsys {

const agl::utl::ParameterTypeId VolumeFogAreaParamTypeId{&VolumeFogAreaParamTypeId};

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
    record.unk04 = GetValue(param, &Param::usesHeight, &Param::ownUsesHeight);
    if (record.unk04 == 1) {
        record.unk05 = GetValue(param, &Param::isHeightFixed, &Param::ownIsHeightFixed);
        record.unk4c.x = GetValue(param, &Param::unk64, &Param::ownUnk64);
        const f32 paramHeight = GetValue(param, &Param::height, &Param::ownHeight);
        record.unk4c.y = (record.unk05 & 1) == 0 ? height + paramHeight : paramHeight;
    }
    record.unk4c.z = GetValue(param, &Param::unk8c, &Param::ownUnk8c);

    record.unk58 = GetValue(param, &Param::unk80, &Param::ownUnk80);
    record.unk5c = GetValue(param, &Param::unk88, &Param::ownUnk88);
    record.unk60 = GetValue(param, &Param::unk84, &Param::ownUnk84);
    record.unk64 = GetValue(param, &Param::unk58, &Param::ownUnk58);
    record.unk68 = GetValue(param, &Param::unk60, &Param::ownUnk60);
    record.unk6c = GetValue(param, &Param::unk5c, &Param::ownUnk5c);

    record.color = GetValue(param, &Param::color, &Param::ownColor);
    record.colorDensity = ToDensity(record.color.w);
    record.unk30 = GetValue(param, &Param::unk6c, &Param::ownUnk6c);
    record.unk34 = ToDensity(GetValue(param, &Param::unk90, &Param::ownUnk90));
    record.mulColor = GetValue(param, &Param::mulColor, &Param::ownMulColor);
    record.mulColorDensity = ToDensity(record.mulColor.w);
    record.unk0c = GetValue(param, &Param::unk48, &Param::ownUnk48);
    record.unk0cDensity = ToDensity(record.unk0c.w);
}

}  // namespace gsys
