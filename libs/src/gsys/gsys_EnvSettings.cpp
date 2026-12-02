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

f32 EnvSettings::GetValueOf(f32 EnvSettingsResult::*pOfResult, f32 EnvSettingsParam::*pOfParam,
                            u8 EnvSettingsParam::*pOwn) const {
    if (pResult != nullptr) return pResult->*pOfResult;
    if (pResource == nullptr || pResource->pParam == nullptr) return 0.0f;
    return agl::utl::GetInheritedValue(pResource->pParam, pOfParam, pOwn, EnvSettingsParamTypeId);
}

f32 EnvSettings::GetValue(s32 index) const {
    using Param = EnvSettingsParam;
    using Result = EnvSettingsResult;
    switch (index) {
    case 0x01:
        return GetValueOf(&Result::value01, &Param::value01, &Param::ownValue01);
    case 0x03:
        return GetValueOf(&Result::value03, &Param::value03, &Param::ownValue03);
    case 0x05:
        return GetValueOf(&Result::value05, &Param::value05, &Param::ownValue05);
    case 0x07:
        return GetValueOf(&Result::value07, &Param::value07, &Param::ownValue07);
    case 0x09:
        return GetValueOf(&Result::value09, &Param::value09, &Param::ownValue09);
    case 0x0b:
        return GetValueOf(&Result::value0b, &Param::value0b, &Param::ownValue0b);
    case 0x0e:
        return GetValueOf(&Result::value0e, &Param::value0e, &Param::ownValue0e);
    case 0x0f:
        return GetValueOf(&Result::value0f, &Param::value0f, &Param::ownValue0f);
    case 0x10:
        return GetValueOf(&Result::value10, &Param::value10, &Param::ownValue10);
    case 0x11:
        return GetValueOf(&Result::value11, &Param::value11, &Param::ownValue11);
    case 0x12:
        return GetValueOf(&Result::value12, &Param::value12, &Param::ownValue12);
    case 0x13:
        return GetValueOf(&Result::value13, &Param::value13, &Param::ownValue13);
    case 0x15:
        return GetValueOf(&Result::value15, &Param::value15, &Param::ownValue15);
    case 0x16:
        return GetValueOf(&Result::value16, &Param::value16, &Param::ownValue16);
    case 0x17:
        return GetValueOf(&Result::value17, &Param::value17, &Param::ownValue17);
    case 0x18:
        return GetValueOf(&Result::value18, &Param::value18, &Param::ownValue18);
    case 0x19:
        return GetValueOf(&Result::value19, &Param::value19, &Param::ownValue19);
    case 0x1a:
        return GetValueOf(&Result::value1a, &Param::value1a, &Param::ownValue1a);
    case 0x1b:
        return GetValueOf(&Result::value1b, &Param::value1b, &Param::ownValue1b);
    case 0x1d:
        return GetValueOf(&Result::value1d, &Param::value1d, &Param::ownValue1d);
    case 0x1e:
        return GetValueOf(&Result::value1e, &Param::value1e, &Param::ownValue1e);
    case 0x1f:
        return GetValueOf(&Result::value1f, &Param::value1f, &Param::ownValue1f);
    case 0x20:
        return GetValueOf(&Result::value20, &Param::value20, &Param::ownValue20);
    case 0x21:
        return GetValueOf(&Result::value21, &Param::value21, &Param::ownValue21);
    case 0x22:
        return GetValueOf(&Result::value22, &Param::value22, &Param::ownValue22);
    case 0x23:
        return GetValueOf(&Result::value23, &Param::value23, &Param::ownValue23);
    case 0x27:
        return GetValueOf(&Result::value27, &Param::value27, &Param::ownValue27);
    case 0x29:
        return GetValueOf(&Result::value29, &Param::value29, &Param::ownValue29);
    case 0x2a:
        return GetValueOf(&Result::value2a, &Param::value2a, &Param::ownValue2a);
    case 0x2b:
        return GetValueOf(&Result::value2b, &Param::value2b, &Param::ownValue2b);
    case 0x2f:
        return GetValueOf(&Result::value2f, &Param::value2f, &Param::ownValue2f);
    case 0x31:
        return GetValueOf(&Result::value31, &Param::value31, &Param::ownValue31);
    case 0x32:
        return GetValueOf(&Result::value32, &Param::value32, &Param::ownValue32);
    case 0x36:
        return GetValueOf(&Result::value36, &Param::value36, &Param::ownValue36);
    case 0x3c:
        return GetValueOf(&Result::value3c, &Param::value3c, &Param::ownValue3c);
    case 0x3d:
        return GetValueOf(&Result::value3d, &Param::value3d, &Param::ownValue3d);
    case 0x3e:
        return GetValueOf(&Result::value3e, &Param::value3e, &Param::ownValue3e);
    case 0x41:
        return GetValueOf(&Result::value41, &Param::value41, &Param::ownValue41);
    case 0x42:
        return GetValueOf(&Result::value42, &Param::value42, &Param::ownValue42);
    case 0x46:
        if (!HasGroup(Result::Sets45, &Param::sets45, &Param::ownSets45)) return 0.0f;
        return GetValueOf(&Result::value46, &Param::value46, &Param::ownValue46);
    case 0x48:
        return GetValueOf(&Result::value48, &Param::value48, &Param::ownValue48);
    case 0x49:
        return GetValueOf(&Result::value49, &Param::value49, &Param::ownValue49);
    case 0x4b:
        return GetValueOf(&Result::value4b, &Param::value4b, &Param::ownValue4b);
    case 0x4c:
        return GetValueOf(&Result::value4c, &Param::value4c, &Param::ownValue4c);
    case 0x4d:
        return GetValueOf(&Result::value4d, &Param::value4d, &Param::ownValue4d);
    case 0x4e:
        return GetValueOf(&Result::value4e, &Param::value4e, &Param::ownValue4e);
    case 0x56:
        return GetValueOf(&Result::value56, &Param::value56, &Param::ownValue56);
    case 0x57:
        return GetValueOf(&Result::value57, &Param::value57, &Param::ownValue57);
    case 0x5a:
        return GetValueOf(&Result::value5a, &Param::value5a, &Param::ownValue5a);
    case 0x5e:
        return GetValueOf(&Result::value5e, &Param::value5e, &Param::ownValue5e);
    case 0x60:
        return GetValueOf(&Result::value60, &Param::value60, &Param::ownValue60);
    case 0x61:
        return GetValueOf(&Result::value61, &Param::value61, &Param::ownValue61);
    case 0x62:
        return GetValueOf(&Result::value62, &Param::value62, &Param::ownValue62);
    default:
        return 0.0f;
    }
}

void EnvSettings::Clear() {
    pResult = nullptr;
    pResource = nullptr;
    name.clear();
}

void EnvValues448::Set(const sead::SafeString& previousName, const sead::SafeString& nextName, f32 weight,
                       bool usesFile) {
    if (!next.IsSet() || !next.name.isEqual(nextName)) next.Load(nextName, usesFile);
    if (!previous.IsSet() || !previous.name.isEqual(previousName)) previous.Load(previousName, usesFile);
    blend = weight;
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
