#include "gsys/gsys_EnvBlendType.h"
#include "gsys/gsys_EnvValues.h"

namespace gsys {

template <f32 EnvSettingsParam::*OfParam>
f32 EnvSettings::GetValueOf(f32 EnvSettingsResult::*pOfResult) const {
    if (pResult != nullptr) return pResult->*pOfResult;
    if (pResource == nullptr || pResource->pParam == nullptr) return 0.0f;
    return pResource->pParam->Inherited<OfParam>();
}

f32 EnvSettings::GetValue(s32 index) const {
    using Param = EnvSettingsParam;
    using Result = EnvSettingsResult;
    switch (index) {
    case 0x01:
        return GetValueOf<&Param::value01>(&Result::value01);
    case 0x03:
        return GetValueOf<&Param::value03>(&Result::value03);
    case 0x05:
        return GetValueOf<&Param::value05>(&Result::value05);
    case 0x07:
        return GetValueOf<&Param::value07>(&Result::value07);
    case 0x09:
        return GetValueOf<&Param::value09>(&Result::value09);
    case 0x0b:
        return GetValueOf<&Param::value0b>(&Result::value0b);
    case 0x0e:
        return GetValueOf<&Param::value0e>(&Result::value0e);
    case 0x0f:
        return GetValueOf<&Param::value0f>(&Result::value0f);
    case 0x10:
        return GetValueOf<&Param::value10>(&Result::value10);
    case 0x11:
        return GetValueOf<&Param::value11>(&Result::value11);
    case 0x12:
        return GetValueOf<&Param::value12>(&Result::value12);
    case 0x13:
        return GetValueOf<&Param::value13>(&Result::value13);
    case 0x15:
        return GetValueOf<&Param::value15>(&Result::value15);
    case 0x16:
        return GetValueOf<&Param::value16>(&Result::value16);
    case 0x17:
        return GetValueOf<&Param::value17>(&Result::value17);
    case 0x18:
        return GetValueOf<&Param::value18>(&Result::value18);
    case 0x19:
        return GetValueOf<&Param::value19>(&Result::value19);
    case 0x1a:
        return GetValueOf<&Param::value1a>(&Result::value1a);
    case 0x1b:
        return GetValueOf<&Param::value1b>(&Result::value1b);
    case 0x1d:
        return GetValueOf<&Param::value1d>(&Result::value1d);
    case 0x1e:
        return GetValueOf<&Param::value1e>(&Result::value1e);
    case 0x1f:
        return GetValueOf<&Param::value1f>(&Result::value1f);
    case 0x20:
        return GetValueOf<&Param::value20>(&Result::value20);
    case 0x21:
        return GetValueOf<&Param::value21>(&Result::value21);
    case 0x22:
        return GetValueOf<&Param::value22>(&Result::value22);
    case 0x23:
        return GetValueOf<&Param::value23>(&Result::value23);
    case 0x27:
        return GetValueOf<&Param::value27>(&Result::value27);
    case 0x29:
        return GetValueOf<&Param::value29>(&Result::value29);
    case 0x2a:
        return GetValueOf<&Param::value2a>(&Result::value2a);
    case 0x2b:
        return GetValueOf<&Param::value2b>(&Result::value2b);
    case 0x2f:
        return GetValueOf<&Param::value2f>(&Result::value2f);
    case 0x31:
        return GetValueOf<&Param::value31>(&Result::value31);
    case 0x32:
        return GetValueOf<&Param::value32>(&Result::value32);
    case 0x36:
        return GetValueOf<&Param::value36>(&Result::value36);
    case 0x3c:
        return GetValueOf<&Param::value3c>(&Result::value3c);
    case 0x3d:
        return GetValueOf<&Param::value3d>(&Result::value3d);
    case 0x3e:
        return GetValueOf<&Param::value3e>(&Result::value3e);
    case 0x41:
        return GetValueOf<&Param::value41>(&Result::value41);
    case 0x42:
        return GetValueOf<&Param::value42>(&Result::value42);
    case 0x46:
        if (!HasGroup<&Param::sets45>(Result::Sets45)) return 0.0f;
        return GetValueOf<&Param::value46>(&Result::value46);
    case 0x48:
        return GetValueOf<&Param::value48>(&Result::value48);
    case 0x49:
        return GetValueOf<&Param::value49>(&Result::value49);
    case 0x4b:
        return GetValueOf<&Param::value4b>(&Result::value4b);
    case 0x4c:
        return GetValueOf<&Param::value4c>(&Result::value4c);
    case 0x4d:
        return GetValueOf<&Param::value4d>(&Result::value4d);
    case 0x4e:
        return GetValueOf<&Param::value4e>(&Result::value4e);
    case 0x56:
        return GetValueOf<&Param::value56>(&Result::value56);
    case 0x57:
        return GetValueOf<&Param::value57>(&Result::value57);
    case 0x5a:
        return GetValueOf<&Param::value5a>(&Result::value5a);
    case 0x5e:
        return GetValueOf<&Param::value5e>(&Result::value5e);
    case 0x60:
        return GetValueOf<&Param::value60>(&Result::value60);
    case 0x61:
        return GetValueOf<&Param::value61>(&Result::value61);
    case 0x62:
        return GetValueOf<&Param::value62>(&Result::value62);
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

EnvBlendType GetEnvSettingsBlendType(s32 index) {
    const WmParamSet* pSet = WmParamSet::s_pInstance;
    const WmGlobalParam* pParam = pSet != nullptr ? pSet->FindGlobalParam() : nullptr;
    if (pParam == nullptr) return EnvBlendType::Linear;
    return pParam->Inherited<&WmGlobalParam::settingsBlendTypes>()
        .Get(static_cast<u32>(index));
}

}  // namespace gsys
