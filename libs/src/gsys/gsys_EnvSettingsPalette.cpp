#include "gsys/gsys_EnvPalette.h"

namespace gsys {

bool EnvSettings::HasFlag(s32 index) const {
    using Param = EnvSettingsParam;
    using Result = EnvSettingsResult;
    const auto has06 = [this] { return HasGroup<&Param::sets06>(Result::Sets06); };
    const auto has0c = [this] { return HasGroup<&Param::sets0c>(Result::Sets0c); };
    const auto has34 = [this] { return HasGroup<&Param::sets34>(Result::Sets34); };
    switch (index) {
    case 0x00:
        return HasGroup<&Param::sets00>(Result::Sets00);
    case 0x02:
        return HasGroup<&Param::sets02>(Result::Sets02);
    case 0x04:
        return HasGroup<&Param::sets04>(Result::Sets04);
    case 0x06:
        return has06();
    case 0x08:
        return has06() && HasGroup<&Param::sets08>(Result::Sets08);
    case 0x0a:
        return has06() && HasGroup<&Param::sets0a>(Result::Sets0a);
    case 0x0c:
        return has0c();
    case 0x0d:
        return has0c() && HasGroup<&Param::sets0d>(Result::Sets0d);
    case 0x14:
        return has0c() && HasGroup<&Param::sets14>(Result::Sets14);
    case 0x1c:
        return has0c() && HasGroup<&Param::sets1c>(Result::Sets1c);
    case 0x24:
        return HasGroup<&Param::sets24>(Result::Sets24);
    case 0x25:
        return HasGroup<&Param::sets25>(Result::Sets25);
    case 0x26:
        return HasGroup<&Param::sets26>(Result::Sets26);
    case 0x2c:
        return HasGroup<&Param::sets2c>(Result::Sets2c);
    case 0x2d:
        return HasGroup<&Param::sets2d>(Result::Sets2d);
    case 0x2e:
        return HasGroup<&Param::sets2e>(Result::Sets2e);
    case 0x33:
        return HasGroup<&Param::sets33>(Result::Sets33);
    case 0x34:
        return has34();
    case 0x35:
        return has34() && HasGroup<&Param::sets35>(Result::Sets35);
    case 0x37:
        return has34() && HasGroup<&Param::sets37>(Result::Sets37);
    case 0x39:
        return has34() && HasGroup<&Param::sets39>(Result::Sets39);
    case 0x3b:
        return HasGroup<&Param::sets3b>(Result::Sets3b);
    case 0x3f:
        return HasGroup<&Param::sets3f>(Result::Sets3f);
    case 0x43:
        return HasGroup<&Param::sets43>(Result::Sets43);
    case 0x45:
        return HasGroup<&Param::sets45>(Result::Sets45);
    case 0x47:
        return HasGroup<&Param::sets47>(Result::Sets47);
    case 0x4a:
        return HasGroup<&Param::sets4a>(Result::Sets4a);
    case 0x4f:
        return HasGroup<&Param::sets4f>(Result::Sets4f);
    case 0x52:
        return HasGroup<&Param::sets52>(Result::Sets52);
    case 0x53:
        return HasGroup<&Param::sets53>(Result::Sets53);
    case 0x54:
        return HasGroup<&Param::sets54>(Result::Sets54);
    case 0x5d:
        return HasGroup<&Param::sets5d>(Result::Sets5d);
    case 0x5f:
        return HasGroup<&Param::sets5f>(Result::Sets5f);
    case 0x63:
        return HasGroup<&Param::sets63>(Result::Sets63);
    case 0x67:
        return HasGroup<&Param::sets67>(Result::Sets67);
    default:
        return false;
    }
}

template <nn::util::Float4 EnvSettingsParam::*OfParam>
nn::util::Float4 EnvSettings::GetColorOf(nn::util::Float4 EnvSettingsResult::*pOfResult) const {
    if (pResult != nullptr) return pResult->*pOfResult;
    const EnvSettingsParam* pParam = GetParam();
    if (pParam == nullptr) return defaultColor;
    return pParam->Inherited<OfParam>();
}

template <nn::util::Float3 EnvSettingsParam::*OfParam>
nn::util::Float3 EnvSettings::GetVectorOf(nn::util::Float3 EnvSettingsResult::*pOfResult) const {
    if (pResult != nullptr) return pResult->*pOfResult;
    const EnvSettingsParam* pParam = GetParam();
    if (pParam == nullptr) return {};
    return pParam->Inherited<OfParam>();
}

nn::util::Float4 EnvSettings::GetColor(s32 index) const {
    using Param = EnvSettingsParam;
    using Color = nn::util::Float4;
    switch (index) {
    case 0x28:
        return GetColorOf<&Param::color28>(&EnvSettingsResult::color28);
    case 0x30:
        return GetColorOf<&Param::color30>(&EnvSettingsResult::color30);
    case 0x3a:
        return GetColorOf<&Param::color3a>(&EnvSettingsResult::color3a);
    case 0x5b:
        return GetColorOf<&Param::color5b>(&EnvSettingsResult::color5b);
    case 0x66:
        return GetColorOf<&Param::color66>(&EnvSettingsResult::color66);
    default:
        return {0.0f, 0.0f, 0.0f, 1.0f};
    }
}

nn::util::Float3 EnvSettings::GetVector(s32 index) const {
    using Param = EnvSettingsParam;
    using Vector = nn::util::Float3;
    switch (index) {
    case 0x38:
        return GetVectorOf<&Param::vector38>(&EnvSettingsResult::vector38);
    case 0x44:
        return GetVectorOf<&Param::vector44>(&EnvSettingsResult::vector44);
    case 0x50:
        return GetVectorOf<&Param::vector50>(&EnvSettingsResult::vector50);
    case 0x51:
        return GetVectorOf<&Param::vector51>(&EnvSettingsResult::vector51);
    default:
        return {};
    }
}

}  // namespace gsys
