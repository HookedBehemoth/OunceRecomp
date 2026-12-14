#include "gsys/gsys_EnvValues.h"

namespace gsys {

const agl::utl::ParameterTypeId EnvSettingsParamTypeId{};

bool EnvSettings::HasValue(s32 index) const {
    using Param = EnvSettingsParam;
    using Result = EnvSettingsResult;
    switch (index) {
    case 0x27:
    case 0x29:
    case 0x2a:
    case 0x2b:
        return HasGroup<&Param::sets26>(Result::Sets26);
    case 0x2f:
    case 0x31:
    case 0x32:
        return HasGroup<&Param::sets2e>(Result::Sets2e);
    case 0x36:
        return HasGroup<&Param::sets34>(Result::Sets34) &&
               HasGroup<&Param::sets35>(Result::Sets35);
    case 0x3c:
    case 0x3d:
    case 0x3e:
        return HasGroup<&Param::sets3b>(Result::Sets3b);
    case 0x41:
    case 0x42:
    case 0x4d:
        return HasGroup<&Param::sets3f>(Result::Sets3f);
    case 0x46:
        return HasGroup<&Param::sets45>(Result::Sets45);
    case 0x48:
    case 0x49:
        return HasGroup<&Param::sets47>(Result::Sets47);
    case 0x4b:
    case 0x4c:
        return HasGroup<&Param::sets4a>(Result::Sets4a);
    case 0x56:
    case 0x57:
    case 0x5a:
        return HasGroup<&Param::sets52>(Result::Sets52);
    case 0x5e:
        return HasGroup<&Param::sets5d>(Result::Sets5d);
    case 0x60:
    case 0x61:
    case 0x62:
        return HasGroup<&Param::sets5f>(Result::Sets5f);
    default:
        return pResult != nullptr || (pResource != nullptr && pResource->pParam != nullptr);
    }
}

f32 EnvValues448::Get(s32 index, u32) const {
    const bool hasNext = next.HasValue(index);
    const bool hasPrevious = previous.HasValue(index);
    if (!hasNext) return hasPrevious ? previous.GetValue(index) : 0.0f;
    if (!hasPrevious || blend >= 1.0f) return next.GetValue(index);
    if (blend <= 0.0f) return previous.GetValue(index);

    const f32 from = previous.GetValue(index);
    const f32 to = next.GetValue(index);
    return BlendEnvValues(GetEnvSettingsBlendType(index), from, to, blend);
}

}  // namespace gsys
