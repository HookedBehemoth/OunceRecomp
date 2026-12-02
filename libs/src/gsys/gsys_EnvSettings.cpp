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
        return HasGroup(Result::Sets27, &Param::sets27, &Param::ownSets27);
    case 0x2f:
    case 0x31:
    case 0x32:
        return HasGroup(Result::Sets2f, &Param::sets2f, &Param::ownSets2f);
    case 0x36:
        return HasGroup(Result::Sets36, &Param::sets36, &Param::ownSets36) &&
               HasGroup(Result::Sets36b, &Param::sets36b, &Param::ownSets36b);
    case 0x3c:
    case 0x3d:
    case 0x3e:
        return HasGroup(Result::Sets3c, &Param::sets3c, &Param::ownSets3c);
    case 0x41:
    case 0x42:
    case 0x4d:
        return HasGroup(Result::Sets41, &Param::sets41, &Param::ownSets41);
    case 0x46:
        return HasGroup(Result::Sets46, &Param::sets46, &Param::ownSets46);
    case 0x48:
    case 0x49:
        return HasGroup(Result::Sets48, &Param::sets48, &Param::ownSets48);
    case 0x4b:
    case 0x4c:
        return HasGroup(Result::Sets4b, &Param::sets4b, &Param::ownSets4b);
    case 0x56:
    case 0x57:
    case 0x5a:
        return HasGroup(Result::Sets56, &Param::sets56, &Param::ownSets56);
    case 0x5e:
        return HasGroup(Result::Sets5e, &Param::sets5e, &Param::ownSets5e);
    case 0x60:
    case 0x61:
    case 0x62:
        return HasGroup(Result::Sets60, &Param::sets60, &Param::ownSets60);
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
