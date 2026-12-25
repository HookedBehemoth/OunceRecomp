#pragma once

#include "engine/engine_Boundary.h"
#include "nn/types.h"

/// The PC's clock and time zone. fixed_time: the clock starts at that second, in UTC
namespace nn::time {

struct PosixTime {
    s64 seconds;
};
struct CalendarTime {
    s16 year;
    s8 month, day, hour, minute, second;
};
static_assert(sizeof(CalendarTime) == 8);
struct CalendarAdditionalInfo {
    s32 dayOfWeek;   ///< 0: Sunday
    s32 dayOfYear;   ///< from 0
    char zoneName[8];
    bool isSummerTime;
    s32 offset;   ///< seconds east of UTC
};
static_assert(sizeof(CalendarAdditionalInfo) == 0x18);

GUEST_ANSWER_SDK(0, "0 (success): the PC's clock is always there") u32 Initialize();
GUEST_ANSWER_SDK(0, "0 (success): the PC's clock is always there") u32 Finalize();
GUEST_ANSWER_SDK(1, "true: the PC's clock is always there") bool IsInitialized();

struct StandardUserSystemClock {
    GUEST_REPLACE_SDK() static u32 GetCurrentTime(PosixTime* pOut);
};
struct StandardNetworkSystemClock {
    GUEST_REPLACE_SDK() static u32 GetCurrentTime(PosixTime* pOut);
};
struct StandardSteadyClock {
    /// Seconds since some time before the start
    GUEST_REPLACE_SDK(_ZN2nn4time19StandardSteadyClock3nowEv) static s64 GetNow();
};

GUEST_REPLACE_SDK() u32 ToCalendarTime(CalendarTime* pOut, CalendarAdditionalInfo* pOutInfo, const PosixTime& time);
GUEST_REPLACE_SDK() CalendarTime ToCalendarTimeInUtc(const PosixTime& time);
GUEST_REPLACE_SDK() PosixTime ToPosixTimeFromUtc(const CalendarTime& time);

/// The clocks at a moment. The SDK keeps all of them; the host the time
class ClockSnapshot {
public:
    GUEST_REPLACE_SDK(_ZN2nn4time13ClockSnapshotC1Ev) void Construct();
    GUEST_REPLACE_SDK() static u32 CreateWithStandardSystemClock(ClockSnapshot* pOut);

    PosixTime time;
    u8 unused[0xC8];
};
static_assert(sizeof(ClockSnapshot) == 0xD0);
/// ns (nn::TimeSpan)
GUEST_REPLACE_SDK(_ZN2nn4time20CalculateSpanBetweenEPNS_8TimeSpanERKNS0_13ClockSnapshotES5_)
u32 CalculateSpanBetween(s64* pOut, const ClockSnapshot& from, const ClockSnapshot& to);
GUEST_ANSWER_SDK(0, "0 ns: how far the user has set the clock is not known") s64 CalculateStandardUserSystemClockDifferenceByUser(const ClockSnapshot& from, const ClockSnapshot& to);

}  // namespace nn::time
