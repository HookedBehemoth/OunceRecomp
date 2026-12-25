#pragma once

#include <atomic>
#include <cstdint>

/// The system's waits under host_Futex.h's, which a listener may take over
namespace host {

void SystemWait(std::atomic<uint32_t>* pWord, uint32_t expected);
void SystemWaitTimeout(std::atomic<uint32_t>* pWord, uint32_t expected, int64_t timeoutNs);
bool SystemWaitUntil(std::atomic<uint32_t>* pWord, uint32_t expected, int64_t deadlineNs);
void SystemWake(std::atomic<uint32_t>* pWord, int count);
void SystemWakeAll(std::atomic<uint32_t>* pWord);

}  // namespace host
