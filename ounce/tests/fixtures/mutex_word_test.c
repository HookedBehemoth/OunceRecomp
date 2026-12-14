/* libs' nn::os mutex (libs/src/os/os_Mutex.cpp) through its C interface (nn/os/os_SyncApi.h), with pthreads: its state
   is in the guest's MutexType (the owner's thread id, the recursion count, the futex word: 0 free, 1 held, 2 held with
   sleepers). Threads lock and unlock shared mutexes (recursively too) around plain counters; sleepers are woken; a
   count past the old 11-bit field holds; another thread's try fails and its unlock is ignored; release_all and relock
   (a condition variable's wait) keep the count. */
#define _GNU_SOURCE
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <time.h>

#include "nn/os/os_SyncApi.h"

enum { THREADS = 8, ROUNDS = 200000, MUTEXES = 4, SLEEPERS = 4 };
/* (MutexType: 0x20 bytes) */
static _Alignas(16) uint8_t mutexes[MUTEXES][0x20];
static _Alignas(16) uint8_t one[0x20];
static long counters[MUTEXES];

/* The bytes as the API takes them */
static nn_os_MutexType *mutex_of(uint8_t *p) { return (nn_os_MutexType *)(void *)p; }

static uint32_t state_of(const nn_os_MutexType *m, uint32_t *owner, uint32_t *count) {
    uint32_t o, c, s;
    nn_os_mutex_debug_info(m, &o, &c, &s);
    if (owner) *owner = o;
    if (count) *count = c;
    return s;
}

static void *worker(void *arg) {
    unsigned r = (unsigned)(uintptr_t)arg * 2654435761u;
    for (int i = 0; i < ROUNDS; i++) {
        r = r * 1103515245u + 12345u;
        const unsigned k = (r >> 8) % MUTEXES;
        nn_os_mutex_lock(mutex_of(mutexes[k]));
        if (r & 0x10000) nn_os_mutex_lock(mutex_of(mutexes[k]));   /* (again by its owner) */
        counters[k]++;
        if (r & 0x10000) nn_os_mutex_unlock(mutex_of(mutexes[k]));
        nn_os_mutex_unlock(mutex_of(mutexes[k]));
    }
    return NULL;
}

static long slept;
static void *sleeper(void *arg) {
    (void)arg;
    nn_os_mutex_lock(mutex_of(one));
    slept++;
    nn_os_mutex_unlock(mutex_of(one));
    return NULL;
}

static int other_try, other_unlocked;
static void *other(void *arg) {
    (void)arg;
    other_try = nn_os_mutex_try_lock(mutex_of(one));
    if (other_try) nn_os_mutex_unlock(mutex_of(one));
    nn_os_mutex_unlock(mutex_of(one));   /* (not its owner: ignored) */
    other_unlocked = 1;
    return NULL;
}
static int try_from_another(void) {
    pthread_t t;
    pthread_create(&t, NULL, other, NULL);
    pthread_join(t, NULL);
    return other_try;
}

int main(void) {
    for (int i = 0; i < MUTEXES; i++) nn_os_mutex_init(mutex_of(mutexes[i]), true, 0);
    pthread_t t[THREADS];
    for (int i = 0; i < THREADS; i++) pthread_create(&t[i], NULL, worker, (void *)(uintptr_t)(i + 1));
    for (int i = 0; i < THREADS; i++) pthread_join(t[i], NULL);
    long total = 0;
    for (int i = 0; i < MUTEXES; i++) total += counters[i];
    if (total != (long)THREADS * ROUNDS) { printf("FAIL: %ld increments under the mutexes, want %ld\n", total, (long)THREADS * ROUNDS); return 1; }
    for (int i = 0; i < MUTEXES; i++) {
        uint32_t owner, count;
        const uint32_t s = state_of(mutex_of(mutexes[i]), &owner, &count);
        if (s || owner) { printf("FAIL: mutex %d left held (state %u, owner %u, count %u)\n", i, s, owner, count); return 1; }
    }

    /* sleepers: held while SLEEPERS threads lock it, the word goes to 2 (held with sleepers), and the unlock wakes them all */
    nn_os_mutex_init(mutex_of(one), true, 0);
    nn_os_mutex_lock(mutex_of(one));
    pthread_t s[SLEEPERS];
    for (int i = 0; i < SLEEPERS; i++) pthread_create(&s[i], NULL, sleeper, NULL);
    for (int i = 0; i < 2000 && state_of(mutex_of(one), NULL, NULL) != 2; i++) nanosleep(&(struct timespec){0, 1000000}, NULL);
    if (state_of(mutex_of(one), NULL, NULL) != 2) { puts("FAIL: a mutex with threads waiting on it is not marked as having sleepers"); return 1; }
    nn_os_mutex_unlock(mutex_of(one));
    for (int i = 0; i < SLEEPERS; i++) pthread_join(s[i], NULL);
    if (slept != SLEEPERS || state_of(mutex_of(one), NULL, NULL)) { printf("FAIL: %ld of %d sleepers took the mutex, its word %u\n", slept, SLEEPERS, state_of(mutex_of(one), NULL, NULL)); return 1; }

    /* counts past the old field's 2047 */
    for (int i = 0; i < 3000; i++) nn_os_mutex_lock(mutex_of(one));
    for (int i = 0; i < 2999; i++) nn_os_mutex_unlock(mutex_of(one));
    uint32_t count;
    if (!state_of(mutex_of(one), NULL, &count) || count != 1 || !nn_os_mutex_is_locked_by_current_thread(mutex_of(one))) {
        puts("FAIL: a mutex locked 3000 times was not held once after 2999 unlocks"); return 1;
    }
    /* held: another thread's try fails and its unlock changes nothing */
    if (try_from_another() || !other_unlocked || !nn_os_mutex_is_locked_by_current_thread(mutex_of(one))) {
        puts("FAIL: another thread took or let go a held mutex"); return 1;
    }
    nn_os_mutex_unlock(mutex_of(one));
    if (state_of(mutex_of(one), NULL, NULL)) { puts("FAIL: a mutex locked and unlocked 3000 times is still held"); return 1; }
    if (!try_from_another()) { puts("FAIL: another thread's try failed on a free mutex"); return 1; }

    /* a condition variable's wait: release_all lets it go whatever its count, relock takes the count back */
    for (int i = 0; i < 3; i++) nn_os_mutex_lock(mutex_of(one));
    const int n = nn_os_mutex_release_all(mutex_of(one));
    if (n != 3 || state_of(mutex_of(one), NULL, NULL) || !try_from_another()) { printf("FAIL: release_all gave %d (want 3) and left the mutex held\n", n); return 1; }
    nn_os_mutex_relock(mutex_of(one), n);
    for (int i = 0; i < 3; i++) nn_os_mutex_unlock(mutex_of(one));
    if (state_of(mutex_of(one), NULL, NULL)) { puts("FAIL: relock did not restore the count: the mutex is held after as many unlocks"); return 1; }
    printf("ok: %d threads x %d recursive lock pairs on %d mutexes\n", THREADS, ROUNDS, MUTEXES);
    return 0;
}
