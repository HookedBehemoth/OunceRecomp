#include "nn/os/os_SyncApi.h"

#include "nn/os/os_Event.h"
#include "nn/os/os_Mutex.h"

using namespace nn::os;

extern "C" {

void hos_system_event_init(uint64_t event, int is_auto_clear) {
    InitializeSystemEvent(reinterpret_cast<SystemEventType*>(event), false, is_auto_clear != 0 ? EventClearMode_AutoClear : EventClearMode_ManualClear);
}
void hos_system_event_signal(uint64_t event) { SignalSystemEvent(reinterpret_cast<SystemEventType*>(event)); }

void nn_os_mutex_lock(uint64_t mutex) { LockMutex(reinterpret_cast<MutexType*>(mutex)); }
void nn_os_mutex_unlock(uint64_t mutex) { UnlockMutex(reinterpret_cast<MutexType*>(mutex)); }

}  // extern "C"
