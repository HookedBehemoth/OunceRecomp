#include "gsys/gsys_VolumeFlags.h"

namespace gsys {

const agl::utl::ParameterTypeId VolumeLightParamTypeId{&VolumeLightParamTypeId};

namespace {

constexpr f32 AnglePerDegree = 11930465.0f;   // 2^32 / 360

u32 ToAngle(f32 degrees) {
    return static_cast<u32>(static_cast<s64>(degrees * AnglePerDegree));
}

template <typename T>
T GetValue(const VolumeLightParam& param, T VolumeLightParam::*pValue, u8 VolumeLightParam::*pOwn) {
    return agl::utl::GetInheritedValue(&param, pValue, pOwn, VolumeLightParamTypeId);
}

}  // namespace

void VolumeLight::ReadBase(const VolumeLightParam& param) {
    using Param = VolumeLightParam;
    useB = GetValue(param, &Param::useB, &Param::ownUseB);

    const u32 inner = ToAngle(GetValue(param, &Param::innerAngle, &Param::ownInnerAngle));
    const u32 outer = ToAngle(GetValue(param, &Param::outerAngle, &Param::ownOuterAngle));
    if (inner <= outer) {
        innerAngle = inner;
        outerAngle = outer;
    }

    if ((GetValue(param, &Param::useB, &Param::ownUseB) & 1) == 0) {
        unk08 = GetValue(param, &Param::unk44, &Param::ownUnk44);
        unk0c = GetValue(param, &Param::unk54, &Param::ownUnk54);
        unk10 = GetValue(param, &Param::unk5c, &Param::ownUnk5c);
    } else {
        unk08 = GetValue(param, &Param::unk44b, &Param::ownUnk44b);
        unk0c = GetValue(param, &Param::unk54b, &Param::ownUnk54b);
        unk10 = GetValue(param, &Param::unk5cb, &Param::ownUnk5cb);
    }
    unk14 = GetValue(param, &Param::unk4c, &Param::ownUnk4c);
    unk18 = GetValue(param, &Param::unk50, &Param::ownUnk50);

    const f32 newRatio = GetValue(param, &Param::ratio, &Param::ownRatio);
    if (newRatio >= 0.0f && newRatio <= 1.0f) {
        ratio = newRatio;
        hasRatio = 1;
    }
}

}  // namespace gsys
