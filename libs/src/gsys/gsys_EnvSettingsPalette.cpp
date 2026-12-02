#include "gsys/gsys_EnvPalette.h"

namespace gsys {

bool EnvSettings::HasFlag(s32 index) const {
    using Param = EnvSettingsParam;
    using Result = EnvSettingsResult;
    const auto has06 = [this] { return HasGroup(Result::Sets06, &Param::sets06, &Param::ownSets06); };
    const auto has0c = [this] { return HasGroup(Result::Sets0c, &Param::sets0c, &Param::ownSets0c); };
    const auto has34 = [this] { return HasGroup(Result::Sets34, &Param::sets34, &Param::ownSets34); };
    switch (index) {
    case 0x00:
        return HasGroup(Result::Sets00, &Param::sets00, &Param::ownSets00);
    case 0x02:
        return HasGroup(Result::Sets02, &Param::sets02, &Param::ownSets02);
    case 0x04:
        return HasGroup(Result::Sets04, &Param::sets04, &Param::ownSets04);
    case 0x06:
        return has06();
    case 0x08:
        return has06() && HasGroup(Result::Sets08, &Param::sets08, &Param::ownSets08);
    case 0x0a:
        return has06() && HasGroup(Result::Sets0a, &Param::sets0a, &Param::ownSets0a);
    case 0x0c:
        return has0c();
    case 0x0d:
        return has0c() && HasGroup(Result::Sets0d, &Param::sets0d, &Param::ownSets0d);
    case 0x14:
        return has0c() && HasGroup(Result::Sets14, &Param::sets14, &Param::ownSets14);
    case 0x1c:
        return has0c() && HasGroup(Result::Sets1c, &Param::sets1c, &Param::ownSets1c);
    case 0x24:
        return HasGroup(Result::Sets24, &Param::sets24, &Param::ownSets24);
    case 0x25:
        return HasGroup(Result::Sets25, &Param::sets25, &Param::ownSets25);
    case 0x26:
        return HasGroup(Result::Sets26, &Param::sets26, &Param::ownSets26);
    case 0x2c:
        return HasGroup(Result::Sets2c, &Param::sets2c, &Param::ownSets2c);
    case 0x2d:
        return HasGroup(Result::Sets2d, &Param::sets2d, &Param::ownSets2d);
    case 0x2e:
        return HasGroup(Result::Sets2e, &Param::sets2e, &Param::ownSets2e);
    case 0x33:
        return HasGroup(Result::Sets33, &Param::sets33, &Param::ownSets33);
    case 0x34:
        return has34();
    case 0x35:
        return has34() && HasGroup(Result::Sets35, &Param::sets35, &Param::ownSets35);
    case 0x37:
        return has34() && HasGroup(Result::Sets37, &Param::sets37, &Param::ownSets37);
    case 0x39:
        return has34() && HasGroup(Result::Sets39, &Param::sets39, &Param::ownSets39);
    case 0x3b:
        return HasGroup(Result::Sets3b, &Param::sets3b, &Param::ownSets3b);
    case 0x3f:
        return HasGroup(Result::Sets3f, &Param::sets3f, &Param::ownSets3f);
    case 0x43:
        return HasGroup(Result::Sets43, &Param::sets43, &Param::ownSets43);
    case 0x45:
        return HasGroup(Result::Sets45, &Param::sets45, &Param::ownSets45);
    case 0x47:
        return HasGroup(Result::Sets47, &Param::sets47, &Param::ownSets47);
    case 0x4a:
        return HasGroup(Result::Sets4a, &Param::sets4a, &Param::ownSets4a);
    case 0x4f:
        return HasGroup(Result::Sets4f, &Param::sets4f, &Param::ownSets4f);
    case 0x52:
        return HasGroup(Result::Sets52, &Param::sets52, &Param::ownSets52);
    case 0x53:
        return HasGroup(Result::Sets53, &Param::sets53, &Param::ownSets53);
    case 0x54:
        return HasGroup(Result::Sets54, &Param::sets54, &Param::ownSets54);
    case 0x5d:
        return HasGroup(Result::Sets5d, &Param::sets5d, &Param::ownSets5d);
    case 0x5f:
        return HasGroup(Result::Sets5f, &Param::sets5f, &Param::ownSets5f);
    case 0x63:
        return HasGroup(Result::Sets63, &Param::sets63, &Param::ownSets63);
    case 0x67:
        return HasGroup(Result::Sets67, &Param::sets67, &Param::ownSets67);
    default:
        return false;
    }
}

nn::util::Float4 EnvSettings::GetColor(s32 index) const {
    using Param = EnvSettingsParam;
    using Color = nn::util::Float4;
    const auto get = [this](Color EnvSettingsResult::*pOfResult, Color Param::*pOfParam, u8 Param::*pOwn) -> Color {
        if (pResult != nullptr) return pResult->*pOfResult;
        const Param* pParam = GetParam();
        if (pParam == nullptr) return defaultColor;
        return agl::utl::GetInheritedValue(pParam, pOfParam, pOwn, EnvSettingsParamTypeId);
    };
    switch (index) {
    case 0x28:
        return get(&EnvSettingsResult::color28, &Param::color28, &Param::ownColor28);
    case 0x30:
        return get(&EnvSettingsResult::color30, &Param::color30, &Param::ownColor30);
    case 0x3a:
        return get(&EnvSettingsResult::color3a, &Param::color3a, &Param::ownColor3a);
    case 0x5b:
        return get(&EnvSettingsResult::color5b, &Param::color5b, &Param::ownColor5b);
    case 0x66:
        return get(&EnvSettingsResult::color66, &Param::color66, &Param::ownColor66);
    default:
        return {0.0f, 0.0f, 0.0f, 1.0f};
    }
}

nn::util::Float3 EnvSettings::GetVector(s32 index) const {
    using Param = EnvSettingsParam;
    using Vector = nn::util::Float3;
    const auto get = [this](Vector EnvSettingsResult::*pOfResult, Vector Param::*pOfParam, u8 Param::*pOwn) -> Vector {
        if (pResult != nullptr) return pResult->*pOfResult;
        const Param* pParam = GetParam();
        if (pParam == nullptr) return {};
        return agl::utl::GetInheritedValue(pParam, pOfParam, pOwn, EnvSettingsParamTypeId);
    };
    switch (index) {
    case 0x38:
        return get(&EnvSettingsResult::vector38, &Param::vector38, &Param::ownVector38);
    case 0x44:
        return get(&EnvSettingsResult::vector44, &Param::vector44, &Param::ownVector44);
    case 0x50:
        return get(&EnvSettingsResult::vector50, &Param::vector50, &Param::ownVector50);
    case 0x51:
        return get(&EnvSettingsResult::vector51, &Param::vector51, &Param::ownVector51);
    default:
        return {};
    }
}

}  // namespace gsys
