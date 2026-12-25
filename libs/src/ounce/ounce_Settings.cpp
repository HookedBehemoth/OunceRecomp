// The table of settings (ounce_Settings.h) and C's way to it. The store is host's (host_Settings.h), which knows no key.
#include "ounce/ounce_Settings.h"

#include "host/host_Log.h"
#include "host/host_Settings.h"
#include "hos.h"

namespace {

using host::SettingInfo;
using host::SettingType;

constexpr host::SettingScope DEV = host::SettingScope::Dev, USER = host::SettingScope::User;
constexpr SettingInfo kInfos[SET_COUNT] = {
#define OUNCE_BOOL_(id, key, scope, def, use) {key, SettingType::Bool, scope, def, 0, 1, nullptr, nullptr, use},
#define OUNCE_INT_(id, key, scope, def, low, high, use) \
    {key, SettingType::Int, scope, def, static_cast<double>(low), static_cast<double>(high), nullptr, nullptr, use},
#define OUNCE_FLOAT_(id, key, scope, def, low, high, use) {key, SettingType::Float, scope, def, low, high, nullptr, nullptr, use},
#define OUNCE_CHOICE_(id, key, scope, def, choices, use) {key, SettingType::Choice, scope, def, 0, 0, choices, nullptr, use},
#define OUNCE_STRING_(id, key, scope, def, use) {key, SettingType::String, scope, 0, 0, 0, nullptr, def, use},
    OUNCE_SETTINGS(OUNCE_BOOL_, OUNCE_INT_, OUNCE_FLOAT_, OUNCE_CHOICE_, OUNCE_STRING_)
#undef OUNCE_BOOL_
#undef OUNCE_INT_
#undef OUNCE_FLOAT_
#undef OUNCE_CHOICE_
#undef OUNCE_STRING_
};
constinit host::SettingValue s_Values[SET_COUNT];

/// The store, with the table: main's first call registers it, or a constructor's read before main
host::Settings& Store() {
    host::Settings& settings = host::GetSettings();
    if (!settings.IsRegistered()) [[unlikely]] settings.Register(kInfos, s_Values);
    return settings;
}

}  // namespace

extern "C" {

int settings_init(int argc, char** argv) { return Store().ReadArguments(argc, argv, "ounce_options.ini"); }
void settings_report(void) { Store().Report(); }

int setting_bool(setting_id id) { return Store().Read(id) != 0; }
int64_t setting_int(setting_id id) { return static_cast<int64_t>(Store().Read(id)); }
double setting_float(setting_id id) { return Store().Read(id); }
const char* setting_str(setting_id id) { return Store().ReadText(id); }
int setting_given(setting_id id) { return Store().IsGiven(id); }
const char* setting_key(setting_id id) { return Store().GetInfo(id).pKey; }
const char* setting_text(setting_id id, char* out, size_t cap) { return Store().Format(id, out, cap); }
void setting_write_int(setting_id id, int64_t v) { Store().Write(id, static_cast<double>(v)); }
void setting_write_float(setting_id id, double v) { Store().Write(id, v); }

int hos_log_switch(setting_id id) { return setting_bool(id) || setting_bool(SET_DBG_LOGALL); }

}  // extern "C"
