#include "nn/service/service_Offline.h"

#include <span>

#include "host/host_Clock.h"
#include "host/host_Log.h"

namespace nn {

void err::ShowError(Result result) { host::Log("err: the game shows error %#x (module %u, description %u)", result.value, result.value & 0x1FF, result.value >> 9 & 0x1FFF); }

void nfp::AttachAvailabilityChangeEvent(os::SystemEventType* pEvent) { os::InitializeSystemEvent(pEvent, false, os::EventClearMode_AutoClear); }

void nsd::GetEnvironmentIdentifier(EnvironmentIdentifier* pOut) { *pOut = {"lp1"}; }

const u8* pl::GetSharedFontAddress(SharedFontType) {
    alignas(0x1000) static constexpr u8 kEmpty[0x1000] = {};
    return kEmpty;
}

u32 prepo::AsyncContext::GetCompletionEvent(os::SystemEvent* pOut) {
    os::InitializeSystemEvent(&pOut->base, true, os::EventClearMode_ManualClear);
    return 0;
}

int socket::detail::Poll(PollEntry* pFiles, u64 count, int timeoutMs) {
    constexpr int kLongestMs = 50;
    for (PollEntry& file : std::span(pFiles, count)) file.foundEvents = 0;
    if (timeoutMs != 0) host::SleepNs(s64{timeoutMs < 0 || timeoutMs > kLongestMs ? kLongestMs : timeoutMs} * 1000000);
    return 0;
}
int socket::detail::PollFiles(PollEntry* pFiles, u64 count, int timeoutMs) { return Poll(pFiles, count, timeoutMs); }

}  // namespace nn
