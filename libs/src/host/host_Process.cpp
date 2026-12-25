#include "host/host_Process.h"

#include <atomic>

#include "host/host_Clock.h"
#include "host/host_Thread.h"

namespace host {

namespace {

constinit std::atomic<void (*)()> s_BeforeExit[2]{};   ///< (ExitStep's)
constinit std::atomic<uint32_t> s_Ending{0};   ///< the thread that ends the process

}  // namespace

void SetBeforeExit(ExitStep step, void (*callback)()) { s_BeforeExit[static_cast<int>(step)].store(callback, std::memory_order_release); }

void ExitProcess(int code) {
    // (a second one, by another thread, waits for the first: the callback may be waiting for a save)
    uint32_t none = 0;
    const uint32_t self = CurrentThreadId();
    if (s_Ending.compare_exchange_strong(none, self, std::memory_order_acq_rel)) {
        for (const auto& step : s_BeforeExit) {
            if (void (*callback)() = step.load(std::memory_order_acquire)) callback();
        }
    } else if (none != self) {
        for (;;) SleepNs(1000000000);
    }
    AbandonProcess(code);
}

}  // namespace host
