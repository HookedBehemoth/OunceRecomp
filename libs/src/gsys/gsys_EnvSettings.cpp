#include "gsys/gsys_EnvValues.h"

namespace gsys {

const agl::utl::ParameterTypeId EnvSettingsParamTypeId{&EnvSettingsParamTypeId};

bool EnvSettings::HasGroup(u64 flag, u8 EnvSettingsParam::*pSets, u8 EnvSettingsParam::*pOwn) const {
    if (pResult != nullptr) return (pResult->flags & flag) != 0;
    if (pResource == nullptr || pResource->pParam == nullptr) return false;
    return (agl::utl::GetInheritedValue(pResource->pParam, pSets, pOwn, EnvSettingsParamTypeId) & 1) != 0;
}

bool EnvSettings::HasValue(s32 index) const {
    using Param = EnvSettingsParam;
    using Result = EnvSettingsResult;
    switch (index) {
    case 0x27:
    case 0x29:
    case 0x2a:
    case 0x2b:
        return HasGroup(Result::Sets26, &Param::sets26, &Param::ownSets26);
    case 0x2f:
    case 0x31:
    case 0x32:
        return HasGroup(Result::Sets2e, &Param::sets2e, &Param::ownSets2e);
    case 0x36:
        return HasGroup(Result::Sets34, &Param::sets34, &Param::ownSets34) &&
               HasGroup(Result::Sets35, &Param::sets35, &Param::ownSets35);
    case 0x3c:
    case 0x3d:
    case 0x3e:
        return HasGroup(Result::Sets3b, &Param::sets3b, &Param::ownSets3b);
    case 0x41:
    case 0x42:
    case 0x4d:
        return HasGroup(Result::Sets3f, &Param::sets3f, &Param::ownSets3f);
    case 0x46:
        return HasGroup(Result::Sets45, &Param::sets45, &Param::ownSets45);
    case 0x48:
    case 0x49:
        return HasGroup(Result::Sets47, &Param::sets47, &Param::ownSets47);
    case 0x4b:
    case 0x4c:
        return HasGroup(Result::Sets4a, &Param::sets4a, &Param::ownSets4a);
    case 0x56:
    case 0x57:
    case 0x5a:
        return HasGroup(Result::Sets52, &Param::sets52, &Param::ownSets52);
    case 0x5e:
        return HasGroup(Result::Sets5d, &Param::sets5d, &Param::ownSets5d);
    case 0x60:
    case 0x61:
    case 0x62:
        return HasGroup(Result::Sets5f, &Param::sets5f, &Param::ownSets5f);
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
