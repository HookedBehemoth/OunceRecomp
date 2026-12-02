// The SDK's mutexes for the engine code hr runs: one for all of them, as hr's steps hold them only shortly.
#include "nn/os/os_Mutex.h"

#include <mutex>

namespace {
std::recursive_mutex g_mutex;
}

namespace nn::os {
void LockMutex(MutexType*) { g_mutex.lock(); }
void UnlockMutex(MutexType*) { g_mutex.unlock(); }
}  // namespace nn::os
