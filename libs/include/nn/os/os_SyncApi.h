#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void nn_os_mutex_init(void* mutex, bool recursive, int32_t lock_level);
void nn_os_mutex_fini(void* mutex);
void nn_os_mutex_lock(void* mutex);
bool nn_os_mutex_try_lock(void* mutex);
void nn_os_mutex_unlock(void* mutex);
bool nn_os_mutex_is_locked_by_current_thread(const void* mutex);
int nn_os_mutex_release_all(void* mutex);
void nn_os_mutex_relock(void* mutex, int count);
void nn_os_mutex_debug_info(const void* mutex, uint32_t* owner, uint32_t* count, uint32_t* state);

void nn_os_event_init(void* event, bool signaled, int clear_mode);
void nn_os_event_fini(void* event);
void nn_os_event_signal(void* event);
void nn_os_event_clear(void* event);
bool nn_os_event_wait(void* event, int64_t timeout_ns, bool try_only);

void nn_os_rwlock_init(void* lock);
void nn_os_rwlock_fini(void* lock);
void nn_os_rwlock_acquire_read(void* lock);
bool nn_os_rwlock_try_acquire_read(void* lock);
void nn_os_rwlock_release_read(void* lock);
void nn_os_rwlock_acquire_write(void* lock);
bool nn_os_rwlock_try_acquire_write(void* lock);
void nn_os_rwlock_release_write(void* lock);
bool nn_os_rwlock_is_write_lock_held_by_current_thread(const void* lock);

#ifdef __cplusplus
}
#endif
