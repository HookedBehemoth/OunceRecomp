#include "host/host_Process.h"

#include <atomic>

namespace host {

namespace {

constinit std::atomic<void (*)()> s_BeforeExit{nullptr};

}  // namespace

void SetBeforeExit(void (*callback)()) { s_BeforeExit.store(callback, std::memory_order_release); }

void ExitProcess(int code) {
    if (void (*callback)() = s_BeforeExit.exchange(nullptr, std::memory_order_acq_rel)) callback();
    AbandonProcess(code);
}

}  // namespace host
