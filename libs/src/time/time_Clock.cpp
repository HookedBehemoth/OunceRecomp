#include "nn/time/time_Clock.h"

#include <algorithm>
#include <chrono>
#include <cstring>

#include "host/host_Clock.h"
#include "host/host_Settings.h"
#include "ounce/ounce_SettingKeys.h"

namespace nn::time {

namespace {

constexpr s64 kSecondNs = 1000000000;

PosixTime GetNow() {
    static const s64 s_Fixed = host::GetSettings().Get(ounce::setting::FIXED_TIME), s_StartNs = host::NowNs();
    return {s_Fixed != 0 ? s_Fixed + (host::NowNs() - s_StartNs) / kSecondNs : std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count()};
}

}  // namespace

u32 StandardUserSystemClock::GetCurrentTime(PosixTime* pOut) {
    *pOut = GetNow();
    return 0;
}
u32 StandardNetworkSystemClock::GetCurrentTime(PosixTime* pOut) {
    *pOut = GetNow();
    return 0;
}
s64 StandardSteadyClock::GetNow() { return host::NowNs() / kSecondNs; }

CalendarTime ToCalendarTimeInUtc(const PosixTime& time) {
    using namespace std::chrono;
    // (years that the game's 16 bits hold)
    constexpr s64 kFirst = sys_seconds(sys_days(year(0) / 1 / 1)).time_since_epoch().count(), kLast = sys_seconds(sys_days(year(9999) / 12 / 31)).time_since_epoch().count();
    const sys_seconds at{seconds(std::clamp(time.seconds, kFirst, kLast))};
    const sys_days day = floor<days>(at);
    const year_month_day date(day);
    const hh_mm_ss clock(at - day);
    return {static_cast<s16>(static_cast<int>(date.year())), static_cast<s8>(static_cast<unsigned>(date.month())), static_cast<s8>(static_cast<unsigned>(date.day())),
            static_cast<s8>(clock.hours().count()), static_cast<s8>(clock.minutes().count()), static_cast<s8>(clock.seconds().count())};
}
PosixTime ToPosixTimeFromUtc(const CalendarTime& time) {
    using namespace std::chrono;
    const sys_days day = sys_days(year(time.year) / month(static_cast<unsigned>(time.month)) / 1) + days(time.day - 1);
    return {(sys_seconds(day) + hours(time.hour) + minutes(time.minute) + seconds(time.second)).time_since_epoch().count()};
}
u32 ToCalendarTime(CalendarTime* pOut, CalendarAdditionalInfo* pOutInfo, const PosixTime& time) {
    using namespace std::chrono;
    const host::Zone zone = host::GetZone(time.seconds);
    *pOut = ToCalendarTimeInUtc({time.seconds + zone.offset});
    if (!pOutInfo) return 0;
    const sys_days first = sys_days(year(pOut->year) / 1 / 1), day = sys_days(year(pOut->year) / static_cast<unsigned>(pOut->month) / static_cast<unsigned>(pOut->day));
    *pOutInfo = {.dayOfWeek = static_cast<s32>(weekday(day).c_encoding()), .dayOfYear = static_cast<s32>((day - first).count()), .zoneName = {}, .isSummerTime = zone.isSummerTime, .offset = zone.offset};
    std::strncpy(pOutInfo->zoneName, zone.name, sizeof(pOutInfo->zoneName) - 1);
    return 0;
}

void ClockSnapshot::Construct() { *this = {}; }
u32 ClockSnapshot::CreateWithStandardSystemClock(ClockSnapshot* pOut) {
    *pOut = {};
    pOut->time = GetNow();
    return 0;
}
u32 CalculateSpanBetween(s64* pOut, const ClockSnapshot& from, const ClockSnapshot& to) {
    *pOut = (to.time.seconds - from.time.seconds) * kSecondNs;
    return 0;
}

}  // namespace nn::time
