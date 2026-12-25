#include "nn/os/os_SyncApi.h"

#include "nn/os/os_Mutex.h"

using namespace nn::os;

extern "C" {

void nn_os_mutex_lock(uint64_t mutex) { LockMutex(reinterpret_cast<MutexType*>(mutex)); }
void nn_os_mutex_unlock(uint64_t mutex) { UnlockMutex(reinterpret_cast<MutexType*>(mutex)); }

}  // extern "C"
