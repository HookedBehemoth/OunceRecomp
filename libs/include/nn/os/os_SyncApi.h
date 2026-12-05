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

void nn_os_cond_init(void* cond);
void nn_os_cond_fini(void* cond);
void nn_os_cond_signal(void* cond);
void nn_os_cond_broadcast(void* cond);
void nn_os_cond_wait(void* cond, void* mutex);
bool nn_os_cond_timed_wait(void* cond, void* mutex, int64_t timeout_ns);

void nn_os_timer_init(void* timer, int clear_mode);
void nn_os_timer_fini(void* timer);
void nn_os_timer_start_periodic(void* timer, int64_t first_ns, int64_t interval_ns);
void nn_os_timer_signal(void* timer);
void nn_os_timer_clear(void* timer);
void nn_os_timer_wait(void* timer);
bool nn_os_timer_try_wait(void* timer);
bool nn_os_timer_is_ready(const void* timer);
int64_t nn_os_timer_due_ns(const void* timer);

void nn_os_sema_init(void* sema, int initial, int max_count);
void nn_os_sema_fini(void* sema);
void nn_os_sema_acquire(void* sema);
bool nn_os_sema_try_acquire(void* sema);
void nn_os_sema_release(void* sema, int count);
bool nn_os_sema_is_available(const void* sema);

void nn_os_queue_init(void* queue, int capacity);
void nn_os_queue_fini(void* queue);
bool nn_os_queue_put(void* queue, uint64_t data, bool jam, bool try_only);
bool nn_os_queue_get(void* queue, uint64_t* out_data, bool take, int64_t timeout_ns);
bool nn_os_queue_is_empty(const void* queue);
bool nn_os_queue_is_full(const void* queue);

bool nn_os_tls_alloc(uint32_t* out_slot);
void nn_os_tls_free(uint32_t slot);
uint64_t nn_os_tls_get(uint32_t slot);
void nn_os_tls_set(uint32_t slot, uint64_t value);

int nn_os_thread_cores(void);
int nn_os_thread_core_of(int ideal_core, uint64_t core_mask);
void nn_os_thread_set_current_core(int ideal_core, uint64_t core_mask);

#ifdef __cplusplus
}
#endif
