#include "nn/oe/oe_Applet.h"

#include <atomic>
#include <cstring>

#include "host/host_Clock.h"
#include "host/host_Log.h"
#include "host/host_Settings.h"
#include "ounce/ounce_Picture.h"
#include "ounce/ounce_SettingKeys.h"
#include "ounce/ounce_Settings.h"

namespace nn::oe {

namespace {

constinit std::atomic<s64> s_StartNs{0};

bool IsHandheld() {
    static const bool s_IsHandheld = host::GetSettings().Get(ounce::setting::HANDHELD);
    return s_IsHandheld;
}

}  // namespace

void Initialize() {
    s64 none = 0;
    s_StartNs.compare_exchange_strong(none, host::NowNs(), std::memory_order_relaxed);
}
void FinishStartupLogo() { host::Log("oe: startup logo finished"); }

settings::LanguageCode GetDesiredLanguage() {
    static const settings::LanguageCode s_Language = [] {
        char text[16] = "";
        host::GetSettings().Format(SET_LANGUAGE, text, sizeof(text));
        host::Log("oe: language %s", text);
        settings::LanguageCode code{};
        std::memcpy(code.text, text, strnlen(text, sizeof(code.text)));
        return code;
    }();
    return s_Language;
}
void GetDisplayVersion(DisplayVersion* pOut) { *pOut = {"1.8.0"}; }

OperationMode GetOperationMode() { return IsHandheld() ? OperationMode::Handheld : OperationMode::Console; }
PerformanceMode GetPerformanceMode() { return IsHandheld() ? PerformanceMode::Normal : PerformanceMode::Boost; }
GraphicsScale GetCurrentGraphicsScale() { return ounce::HasOwnOutputSize() ? GraphicsScale::Full : GraphicsScale::FourFifths; }
s64 GetProgramTotalActiveTime() { return host::NowNs() - s_StartNs.load(std::memory_order_relaxed); }
u32 PopNotificationMessage() {
    for (;;) host::SleepNs(1000000000);
}

}  // namespace nn::oe
