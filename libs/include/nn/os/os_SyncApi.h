#pragma once

#include <stdbool.h>
#include <stdint.h>

/* The objects these take: nn::os's in C++, opaque in C (the runtime passes guest pointers) */
#ifdef __cplusplus
namespace nn::os {
struct MutexType;
struct EventType;
struct ReaderWriterLockType;
struct ConditionVariableType;
struct TimerEventType;
struct SemaphoreType;
struct MessageQueueType;
}  // namespace nn::os
typedef nn::os::MutexType nn_os_MutexType;
typedef nn::os::EventType nn_os_EventType;
typedef nn::os::ReaderWriterLockType nn_os_ReaderWriterLockType;
typedef nn::os::ConditionVariableType nn_os_ConditionVariableType;
typedef nn::os::TimerEventType nn_os_TimerEventType;
typedef nn::os::SemaphoreType nn_os_SemaphoreType;
typedef nn::os::MessageQueueType nn_os_MessageQueueType;
#else
typedef struct nn_os_MutexType nn_os_MutexType;
typedef struct nn_os_EventType nn_os_EventType;
typedef struct nn_os_ReaderWriterLockType nn_os_ReaderWriterLockType;
typedef struct nn_os_ConditionVariableType nn_os_ConditionVariableType;
typedef struct nn_os_TimerEventType nn_os_TimerEventType;
typedef struct nn_os_SemaphoreType nn_os_SemaphoreType;
typedef struct nn_os_MessageQueueType nn_os_MessageQueueType;
#endif

#ifdef __cplusplus
extern "C" {
#endif

void nn_os_mutex_init(nn_os_MutexType* mutex, bool recursive, int32_t lock_level);
void nn_os_mutex_fini(nn_os_MutexType* mutex);
void nn_os_mutex_lock(nn_os_MutexType* mutex);
bool nn_os_mutex_try_lock(nn_os_MutexType* mutex);
void nn_os_mutex_unlock(nn_os_MutexType* mutex);
bool nn_os_mutex_is_locked_by_current_thread(const nn_os_MutexType* mutex);
int nn_os_mutex_release_all(nn_os_MutexType* mutex);
void nn_os_mutex_relock(nn_os_MutexType* mutex, int count);
void nn_os_mutex_debug_info(const nn_os_MutexType* mutex, uint32_t* owner, uint32_t* count, uint32_t* state);

void nn_os_event_init(nn_os_EventType* event, bool signaled, int clear_mode);
void nn_os_event_fini(nn_os_EventType* event);
void nn_os_event_signal(nn_os_EventType* event);
void nn_os_event_clear(nn_os_EventType* event);
bool nn_os_event_wait(nn_os_EventType* event, int64_t timeout_ns, bool try_only);

void nn_os_rwlock_init(nn_os_ReaderWriterLockType* lock);
void nn_os_rwlock_fini(nn_os_ReaderWriterLockType* lock);
void nn_os_rwlock_acquire_read(nn_os_ReaderWriterLockType* lock);
bool nn_os_rwlock_try_acquire_read(nn_os_ReaderWriterLockType* lock);
void nn_os_rwlock_release_read(nn_os_ReaderWriterLockType* lock);
void nn_os_rwlock_acquire_write(nn_os_ReaderWriterLockType* lock);
bool nn_os_rwlock_try_acquire_write(nn_os_ReaderWriterLockType* lock);
void nn_os_rwlock_release_write(nn_os_ReaderWriterLockType* lock);
bool nn_os_rwlock_is_write_lock_held_by_current_thread(const nn_os_ReaderWriterLockType* lock);

void nn_os_cond_init(nn_os_ConditionVariableType* cond);
void nn_os_cond_fini(nn_os_ConditionVariableType* cond);
void nn_os_cond_signal(nn_os_ConditionVariableType* cond);
void nn_os_cond_broadcast(nn_os_ConditionVariableType* cond);
void nn_os_cond_wait(nn_os_ConditionVariableType* cond, nn_os_MutexType* mutex);
bool nn_os_cond_timed_wait(nn_os_ConditionVariableType* cond, nn_os_MutexType* mutex, int64_t timeout_ns);

void nn_os_timer_init(nn_os_TimerEventType* timer, int clear_mode);
void nn_os_timer_fini(nn_os_TimerEventType* timer);
void nn_os_timer_start_periodic(nn_os_TimerEventType* timer, int64_t first_ns, int64_t interval_ns);
void nn_os_timer_signal(nn_os_TimerEventType* timer);
void nn_os_timer_clear(nn_os_TimerEventType* timer);
void nn_os_timer_wait(nn_os_TimerEventType* timer);
bool nn_os_timer_try_wait(nn_os_TimerEventType* timer);
bool nn_os_timer_is_ready(const nn_os_TimerEventType* timer);
int64_t nn_os_timer_due_ns(const nn_os_TimerEventType* timer);

void nn_os_sema_init(nn_os_SemaphoreType* sema, int initial, int max_count);
void nn_os_sema_fini(nn_os_SemaphoreType* sema);
void nn_os_sema_acquire(nn_os_SemaphoreType* sema);
bool nn_os_sema_try_acquire(nn_os_SemaphoreType* sema);
void nn_os_sema_release(nn_os_SemaphoreType* sema, int count);
bool nn_os_sema_is_available(const nn_os_SemaphoreType* sema);

void nn_os_queue_init(nn_os_MessageQueueType* queue, int capacity);
void nn_os_queue_fini(nn_os_MessageQueueType* queue);
bool nn_os_queue_put(nn_os_MessageQueueType* queue, uint64_t data, bool jam, bool try_only);
bool nn_os_queue_get(nn_os_MessageQueueType* queue, uint64_t* out_data, bool take, int64_t timeout_ns);
bool nn_os_queue_is_empty(const nn_os_MessageQueueType* queue);
bool nn_os_queue_is_full(const nn_os_MessageQueueType* queue);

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
