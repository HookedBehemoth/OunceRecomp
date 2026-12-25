#pragma once

#include "host/host_Settings.h"
#include "ounce/ounce_Settings.h"

/// The settings at their defaults, for a test of what reads them: g_Values takes what a case sets
namespace ounce_test {

inline constexpr host::SettingInfo kInfos[SET_COUNT] = {
#define BOOL_(id, key, scope, def, use) {key, host::SettingType::Bool, host::SettingScope::Dev, def, 0, 1, nullptr, nullptr, use},
#define INT_(id, key, scope, def, low, high, use) \
    {key, host::SettingType::Int, host::SettingScope::Dev, def, static_cast<double>(low), static_cast<double>(high), nullptr, nullptr, use},
#define FLOAT_(id, key, scope, def, low, high, use) {key, host::SettingType::Float, host::SettingScope::User, def, low, high, nullptr, nullptr, use},
#define CHOICE_(id, key, scope, def, choices, use) {key, host::SettingType::Choice, host::SettingScope::Dev, def, 0, 0, choices, nullptr, use},
#define STRING_(id, key, scope, def, use) {key, host::SettingType::String, host::SettingScope::Dev, 0, 0, 0, nullptr, def, use},
    OUNCE_SETTINGS(BOOL_, INT_, FLOAT_, CHOICE_, STRING_)};
inline host::SettingValue g_Values[SET_COUNT];

inline void RegisterSettings() { host::GetSettings().Register(kInfos, g_Values); }

}  // namespace ounce_test
