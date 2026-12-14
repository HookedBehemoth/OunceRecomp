#include "gsys/gsys_VolumeFlags.h"

namespace gsys {

const agl::utl::ParameterTypeId DirectivityParamTypeId{};

namespace {

constexpr f32 AnglePerDegree = 11930465.0f;   // 2^32 / 360

u32 ToAngle(f32 degrees) {
    return static_cast<u32>(static_cast<s64>(degrees * AnglePerDegree));
}

}  // namespace

void Directivity::ReadBase(const DirectivityParam& param) {
    using Param = DirectivityParam;
    isUsingDecibelMode = param.Inherited<&Param::isUsingDecibelMode>();

    const u32 inner = ToAngle(param.Inherited<&Param::innerConeAngle>());
    const u32 outer = ToAngle(param.Inherited<&Param::outerConeAngle>());
    if (inner <= outer) {
        innerConeAngle = inner;
        outerConeAngle = outer;
    }

    if ((param.Inherited<&Param::isUsingDecibelMode>() & 1) == 0) {
        outerDirect = param.Inherited<&Param::outerDirect>();
        outerRoom0 = param.Inherited<&Param::outerRoom0>();
        outerRoom1 = param.Inherited<&Param::outerRoom1>();
    } else {
        outerDirect = param.Inherited<&Param::outerDirectDb>();
        outerRoom0 = param.Inherited<&Param::outerRoom0Db>();
        outerRoom1 = param.Inherited<&Param::outerRoom1Db>();
    }
    outerFilter0 = param.Inherited<&Param::outerFilter0>();
    outerFilter1 = param.Inherited<&Param::outerFilter1>();

    const f32 compression = param.Inherited<&Param::coneCompression>();
    if (compression >= 0.0f && compression <= 1.0f) {
        coneCompression = compression;
        hasConeCompression = 1;
    }
}

}  // namespace gsys
