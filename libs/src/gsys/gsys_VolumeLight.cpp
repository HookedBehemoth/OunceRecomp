#include "gsys/gsys_VolumeFlags.h"

namespace gsys {

namespace {

constexpr f32 AnglePerDegree = 11930465.0f;   // 2^32 / 360

u32 ToAngle(f32 degrees) {
    return static_cast<u32>(static_cast<s64>(degrees * AnglePerDegree));
}

}  // namespace

void Directivity::ReadBase(const DirectivityParam& param) {
    isUsingDecibelMode = param.IsUsingDecibelMode();

    const u32 inner = ToAngle(param.InnerConeAngle());
    const u32 outer = ToAngle(param.OuterConeAngle());
    if (inner <= outer) {
        innerConeAngle = inner;
        outerConeAngle = outer;
    }

    if ((param.IsUsingDecibelMode() & 1) == 0) {
        outerDirect = param.OuterDirect();
        outerRoom0 = param.OuterRoom0();
        outerRoom1 = param.OuterRoom1();
    } else {
        outerDirect = param.OuterDirect_dB();
        outerRoom0 = param.OuterRoom0_dB();
        outerRoom1 = param.OuterRoom1_dB();
    }
    outerFilter0 = param.OuterFilter0();
    outerFilter1 = param.OuterFilter1();

    const f32 compression = param.ConeCompression();
    if (compression >= 0.0f && compression <= 1.0f) {
        coneCompression = compression;
        hasConeCompression = 1;
    }
}

}  // namespace gsys
