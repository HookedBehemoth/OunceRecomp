// What the game asks the console about itself: the user, the clock, the language, the picture's size, the services that are not
// there, and the C library
#include <cstdlib>
#include <cstring>
#include <ctime>

#include "child_process.h"
#include "nn/account/account_User.h"
#include "nn/libc/libc_String.h"
#include "nn/oe/oe_Applet.h"
#include "nn/os/os_Event.h"
#include "nn/service/service_Offline.h"
#include "nn/time/time_Clock.h"
#include "ounce/ounce_Picture.h"
#include "settings_table.h"
#include "test_clock.h"
#include "test_harness.h"

extern "C" {
volatile uint64_t hos_wide_out = 0;
uint32_t hos_output_size(int height);
}

namespace {

void TestUser() {
    using namespace nn::account;
    UserHandle handle{};
    Uid uid{}, listed[2] = {};
    s32 count = -1;
    bool isThere = false;
    Nickname name;
    NN_TEST_CHECK(TryOpenPreselectedUser(&handle) && GetUserId(&uid, handle) == 0 && handle.uid == uid && uid.high != 0);
    NN_TEST_CHECK(ListAllUsers(&count, listed, 2) == 0 && count == 1 && listed[0] == uid && listed[1] == Uid{} && ListAllUsers(&count, nullptr, 0) == 0 && count == 0);
    NN_TEST_CHECK(GetUserExistence(&isThere, uid) == 0 && isThere && GetUserExistence(&isThere, {1, 2}) == 0 && !isThere);
    NN_TEST_CHECK(GetNickname(&name, uid) == 0 && std::strcmp(name.text, "Player") == 0);
    NetworkServiceAccountId id{5};
    NN_TEST_CHECK(GetNetworkServiceAccountId(&id, handle) != 0 && id.value == 0);
}

void TestCalendar() {
    using namespace nn::time;
    const auto is = [](const CalendarTime& time, int year, int month, int day, int hour, int minute, int second) {
        return time.year == year && time.month == month && time.day == day && time.hour == hour && time.minute == minute && time.second == second;
    };
    NN_TEST_CHECK(is(ToCalendarTimeInUtc({0}), 1970, 1, 1, 0, 0, 0) && is(ToCalendarTimeInUtc({951782399}), 2000, 2, 28, 23, 59, 59) && is(ToCalendarTimeInUtc({951782400}), 2000, 2, 29, 0, 0, 0));
    NN_TEST_CHECK(is(ToCalendarTimeInUtc({-1}), 1969, 12, 31, 23, 59, 59) && ToCalendarTimeInUtc({INT64_MAX}).year == 9999 && ToCalendarTimeInUtc({INT64_MIN}).year == 0);
    for (const s64 seconds : {s64{-86401}, s64{0}, s64{951782400}, s64{1798761599}, s64{4102444800}}) NN_TEST_CHECK(ToPosixTimeFromUtc(ToCalendarTimeInUtc({seconds})).seconds == seconds);
    NN_TEST_CHECK(ToPosixTimeFromUtc({2026, 12, 25, 12, 30, 5}).seconds == 1798201805);
    // The PC's zone, in winter and in summer, over the change of a day
    setenv("TZ", "CET-1CEST,M3.5.0,M10.5.0/3", 1);
    tzset();
    CalendarTime local;
    CalendarAdditionalInfo info;
    NN_TEST_CHECK(ToCalendarTime(&local, &info, {1798759800}) == 0 && is(local, 2027, 1, 1, 0, 30, 0));   // (31 December, 23:30)
    NN_TEST_CHECK(info.dayOfWeek == 5 && info.dayOfYear == 0 && info.offset == 3600 && !info.isSummerTime && std::strcmp(info.zoneName, "CET") == 0);
    NN_TEST_CHECK(ToCalendarTime(&local, &info, {1782910800}) == 0 && is(local, 2026, 7, 1, 15, 0, 0) && info.isSummerTime && info.offset == 7200 && info.dayOfYear == 181);
    NN_TEST_CHECK(ToCalendarTime(&local, nullptr, {0}) == 0 && is(local, 1970, 1, 1, 1, 0, 0));

    // fixed_time: the clock goes on from there
    ounce_test::g_Values[SET_FIXED_TIME].number = 1000000;
    PosixTime now{}, later{};
    ClockSnapshot first, second;
    first.Construct(), second.Construct();
    NN_TEST_CHECK(StandardUserSystemClock::GetCurrentTime(&now) == 0 && ClockSnapshot::CreateWithStandardSystemClock(&first) == 0);
    const s64 steady = StandardSteadyClock::GetNow();
    test_clock::SleepMs(3000);
    s64 span = 0;
    NN_TEST_CHECK(StandardNetworkSystemClock::GetCurrentTime(&later) == 0 && ClockSnapshot::CreateWithStandardSystemClock(&second) == 0);
    NN_TEST_CHECK(now.seconds >= 1000000 && later.seconds == now.seconds + 3 && StandardSteadyClock::GetNow() == steady + 3);
    NN_TEST_CHECK(CalculateSpanBetween(&span, first, second) == 0 && span == 3000000000 && CalculateSpanBetween(&span, second, first) == 0 && span == -3000000000);
}

void TestApplet() {
    using namespace nn::oe;
    struct Case {
        int output, isHandheld;
        u32 width, height;
        GraphicsScale scale;
        OperationMode mode;
    };
    for (const Case& one : {Case{0, 0, 2560, 1440, GraphicsScale::FourFifths, OperationMode::Console}, Case{1, 0, 2560, 1440, GraphicsScale::Full, OperationMode::Console},
                            Case{2, 0, 3840, 2160, GraphicsScale::Full, OperationMode::Console}, Case{3, 0, 1920, 1080, GraphicsScale::Full, OperationMode::Console},
                            Case{4, 0, 5120, 1440, GraphicsScale::Full, OperationMode::Console}, Case{2, 1, 2560, 1440, GraphicsScale::FourFifths, OperationMode::Handheld}}) {
        NN_TEST_CHECK(RunInChild([&] {
            ounce_test::g_Values[SET_OUTPUT_RES].number = one.output, ounce_test::g_Values[SET_HANDHELD].number = one.isHandheld;
            _exit(hos_output_size(0) == one.width && hos_output_size(1) == one.height && GetCurrentGraphicsScale() == one.scale && GetOperationMode() == one.mode &&
                          (GetPerformanceMode() == PerformanceMode::Boost) == (one.isHandheld == 0) ? 0 : 1);
        }).HasExited(0));
    }
    for (const auto& [index, pText] : {std::pair{0, "en-US"}, std::pair{7, "es-419"}, std::pair{14, "zh-Hans"}}) {
        NN_TEST_CHECK(RunInChild([&] {
            ounce_test::g_Values[SET_LANGUAGE].number = index;
            _exit(std::strncmp(GetDesiredLanguage().text, pText, 8) == 0 ? 0 : 1);
        }).HasExited(0));
    }
    Initialize();
    const s64 before = GetProgramTotalActiveTime();
    test_clock::SleepMs(20);
    Initialize();   // (counts from the first)
    NN_TEST_CHECK(GetProgramTotalActiveTime() - before == 20000000);
}

void TestPool() {
    constexpr u64 kMb = 1 << 20;
    constexpr auto wide = [](u64 width, u64 height) { return height << 32 | width; };
    constexpr ounce::OutputSize kUsual{2560, 1440}, k4K{3840, 2160};
    const struct {
        ounce::OutputSize output;
        u64 widePicture, shippedMb, askedMb, expectedMb;
    } cases[] = {{kUsual, 0, 305, 0, 512},   {k4K, 0, 305, 0, 687},   {kUsual, wide(3440, 1440), 305, 0, 512}, {kUsual, wide(5120, 1440), 305, 0, 610},
                 {k4K, wide(7680, 2160), 305, 0, 687}, {kUsual, wide(1920, 1080), 305, 0, 512}, {kUsual, 0, 305, 256, 256}, {k4K, wide(7680, 2160), 305, 768, 768},
                 {kUsual, 0, 768, 0, 768},   {k4K, 0, 768, 0, 1728}};
    for (const auto& one : cases) NN_TEST_CHECK(ounce::GetRenderTargetPoolSize(one.shippedMb * kMb, one.output, one.widePicture, one.askedMb) == one.expectedMb * kMb);
}

void TestServices() {
    nn::socket::detail::PollEntry files[2] = {{3, 1, 7}, {4, 1, 7}};
    const auto wait = [&](int timeoutMs) {
        const s64 start = host::NowNs();
        NN_TEST_CHECK(nn::socket::detail::Poll(files, 2, timeoutMs) == 0);
        return host::NowNs() - start;
    };
    NN_TEST_CHECK(wait(0) == 0 && files[0].foundEvents == 0 && files[1].foundEvents == 0 && wait(20) == 20000000 && wait(-1) == 50000000 && wait(5000) == 50000000);
    nn::os::SystemEvent event;
    nn::prepo::AsyncContext context;
    NN_TEST_CHECK(context.GetCompletionEvent(&event) == 0 && nn::os::TryWaitSystemEvent(&event.base) && nn::os::TryWaitSystemEvent(&event.base));
    nn::nsd::EnvironmentIdentifier environment;
    nn::nsd::GetEnvironmentIdentifier(&environment);
    NN_TEST_CHECK(std::strcmp(environment.text, "lp1") == 0 && nn::pl::GetSharedFontAddress({}) != nullptr);
}

void TestLibC() {
    using namespace nn::libc;
    u8 bytes[32] = "guest";
    NN_TEST_CHECK(CopyMemory(bytes + 16, bytes, 6) == bytes + 16 && std::strcmp(reinterpret_cast<char*>(bytes + 16), "guest") == 0);
    NN_TEST_CHECK(MoveMemory(bytes + 2, bytes, 6) == bytes + 2 && std::memcmp(bytes, "guguest", 8) == 0 && CopyMemory(bytes, bytes + 2, 6) == bytes && bytes[2] == 'e');
    NN_TEST_CHECK(FillMemory(bytes, 0x141, 4) == bytes && bytes[3] == 0x41 && bytes[4] == 't');
    NN_TEST_CHECK(!CopyMemory(nullptr, nullptr, 0) && !FillMemory(nullptr, 1, 0) && CompareMemory(nullptr, nullptr, 0) == 0);
    const u8 low[] = {1, 2, 3}, high[] = {1, 0xF2, 3};
    NN_TEST_CHECK(CompareMemory(low, high, 3) == 2 - 0xF2 && CompareMemory(high, low, 3) == 0xF2 - 2 && CompareMemory(low, high, 1) == 0);
    NN_TEST_CHECK(GetLength("") == 0 && GetLength("abc") == 3 && CompareText("abc", "abc") == 0 && CompareText("ab", "abc") == -'c' && CompareText("\xF0", "a") == 0xF0 - 'a');
}

}  // namespace

int main() {
    ounce_test::RegisterSettings();
    TestUser();
    TestCalendar();
    TestApplet();
    TestPool();
    TestServices();
    TestLibC();
    if (nn::test::g_Failures == 0) std::printf("test_system: all passed\n");
    return nn::test::g_Failures != 0;
}
