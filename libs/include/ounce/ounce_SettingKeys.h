#pragma once

#include "host/host_Settings.h"
#include "ounce/ounce_Settings.h"

/// OUNCE_SETTINGS' rows as typed keys of host's store: `GetSettings().Get(ounce::setting::MOTION)` is a bool, and a key of
/// another type does not compile. For C++; C and the renderer read through ounce_Settings.h's functions
namespace ounce::setting {

#define OUNCE_BOOL_KEY_(id, ...) inline constexpr host::SettingKey<bool> id{SET_##id};
#define OUNCE_INT_KEY_(id, ...) inline constexpr host::SettingKey<int64_t> id{SET_##id};
#define OUNCE_FLOAT_KEY_(id, ...) inline constexpr host::SettingKey<double> id{SET_##id};
#define OUNCE_CHOICE_KEY_(id, ...) inline constexpr host::SettingKey<host::SettingChoice> id{SET_##id};
#define OUNCE_STRING_KEY_(id, ...) inline constexpr host::SettingKey<const char*> id{SET_##id};
OUNCE_SETTINGS(OUNCE_BOOL_KEY_, OUNCE_INT_KEY_, OUNCE_FLOAT_KEY_, OUNCE_CHOICE_KEY_, OUNCE_STRING_KEY_)
#undef OUNCE_BOOL_KEY_
#undef OUNCE_INT_KEY_
#undef OUNCE_FLOAT_KEY_
#undef OUNCE_CHOICE_KEY_
#undef OUNCE_STRING_KEY_

}  // namespace ounce::setting
