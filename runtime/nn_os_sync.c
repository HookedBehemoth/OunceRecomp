/* nn::os synchronization: mutexes, condition variables, events (light, normal, system, timer), semaphores,
   message queues, reader/writer locks, multi-wait.

   All primitives store their state directly in the guest's nn::os struct (mutexes, condition variables, events,
   semaphores, message queues, reader/writer locks, and timer events via libs/src/os; multi-wait and its holders
   in-struct below). */
#include "hos.h"
#include <stdlib.h>
#include <stddef.h>
#include <string.h>
#include "os.h"
#include "nn/os/os_SyncApi.h"

/* ---- multi-wait wake-ups: any event change pokes waiting WaitAny calls --------------------------------- */
static os_mutex mw_lock = OS_MUTEX_INIT;
static os_cond mw_cv = OS_COND_INIT;
static volatile int32_t mw_waiting;
/* The guest addresses linked holders watch (events, timers, semaphores, queues), each with how many holders watch it.
   Kept by address under mw_lock, not on the Obj: objects are re-initialized and their memory reused by address (fresh,
   the tombstone path in obj_lookup) while holders still link them, and Link/Unlink never look the target up. */
typedef struct { uint64_t key; int n; } MwWatched;
static MwWatched *mw_watched;
static int mw_nwatched, mw_capwatched;
static int mw_watch_incomplete;   /* failed registration: keep old global wakes for this process */
static int mw_watched_at_locked(uint64_t key) {
    for (int i = 0; i < mw_nwatched; i++)
        if (mw_watched[i].key == key) return i;
    return -1;
}
static void mw_watch_add_locked(uint64_t key) {
    const int i = mw_watched_at_locked(key);
    if (i >= 0) { mw_watched[i].n++; return; }
    if (mw_nwatched == mw_capwatched) {
        MwWatched *w = (MwWatched *)realloc(mw_watched, (mw_capwatched ? mw_capwatched * 2 : 16) * sizeof *w);
        if (!w) { mw_watch_incomplete = 1; return; }
        mw_watched = w;
        mw_capwatched = mw_capwatched ? mw_capwatched * 2 : 16;
    }
    mw_watched[mw_nwatched].key = key, mw_watched[mw_nwatched].n = 1;
    mw_nwatched++;
}
static void mw_watch_remove_locked(uint64_t key) {
    const int i = mw_watched_at_locked(key);
    if (i >= 0 && --mw_watched[i].n <= 0) mw_watched[i] = mw_watched[--mw_nwatched];
}
/* o: the object that changed. Only an object some holder links into a multi-wait can make a WaitAny ready, so the
   others no longer wake every WaitAny: each event, semaphore or queue change anywhere woke them all, and OoT's three
   nn.npln threads (offline: their own events never set) woke ~8,500 times a second each to sleep again, 57% of the game's
   context switches. The check is under mw_lock, as Link and WaitAny's scan are: a link before it is seen here, one after
   it is followed by a scan that sees the stored state. */
static void poke_multiwait_key(uint64_t key) {
    if (!os_atomic_load(&mw_waiting)) return;
    os_mutex_lock(&mw_lock);
    const int wake = mw_watch_incomplete || !key || mw_watched_at_locked(key) >= 0;
    os_mutex_unlock(&mw_lock);
    if (wake) os_cond_broadcast(&mw_cv);
}

/* how long a wait spins before it sleeps, in ns: threads.spin_us (default 5 us; 0: no spin). The default was 20 us; one
   market bench per setting at ea6b61d8 gave CPU over 600 frames 16.02 s at 20 us, 14.75 s at 5, 14.77 s at 0, frame
   mean and median unchanged, p99 10.06 / 10.07 / 10.46 ms. Also the arbitration mutex's spin (libs/src/guest/guest_Kernel.cpp) */
int64_t hos_spin_ns(void) {
    static int64_t ns = -1;
    if (ns < 0) {
        ns = setting_int(SET_SPIN_US) * 1000;
    }
    return ns;
}

/* ---- mutex: in-struct futex in libs/src/os/os_Mutex.cpp -------------------------------------------------- */
static uint64_t watch_mutex(void) {
    static int looked;
    static uint64_t addr;
    if (!looked) { addr = strtoull(setting_str(SET_MUTEX_WATCH), NULL, 16); looked = 1; }
    return addr;
}
static volatile uint64_t watch_cvs[8];
static void watch_log(const char *what, uint64_t m, uint64_t cv, Ctx *c) {
    HosThread *self = hos_self();
    uint32_t owner = 0, count = 0, state = 0;
    if (m) nn_os_mutex_debug_info(GP(m), &owner, &count, &state);
    hos_log("watch %s: mutex %#llx cv %#llx by %s (lr %#llx); owner %u count %u state %u", what, (unsigned long long)m,
            (unsigned long long)cv, self ? hos_thread_name(self) : "?", (unsigned long long)(c ? c->x[30] : 0),
            owner, count, state);
}
static int watched(uint64_t m) { return m && m == watch_mutex(); }
static int watched_cv(uint64_t cv) {
    if (!watch_mutex()) return 0;
    for (int i = 0; i < 8; i++) if (watch_cvs[i] == cv) return 1;
    return 0;
}

static inline void mx_lock(uint64_t key) { nn_os_mutex_lock(GP(key)); }
static inline void mx_unlock(uint64_t key) { nn_os_mutex_unlock(GP(key)); }

HLE(_ZN2nn2os15InitializeMutexEPNS0_9MutexTypeEbi) {
    nn_os_mutex_init(GP(ARG(0)), (ARG(1) & 1) != 0, (int32_t)ARG(2));
    if (watched(ARG(0))) watch_log("init", ARG(0), 0, c);
}
HLE(_ZN2nn2os13FinalizeMutexEPNS0_9MutexTypeE) {
    if (watched(ARG(0))) watch_log("finalize", ARG(0), 0, c);
    nn_os_mutex_fini(GP(ARG(0)));
}
HLE(_ZN2nn2os9LockMutexEPNS0_9MutexTypeE) {
    if (watched(ARG(0))) watch_log("lock", ARG(0), 0, c);
    mx_lock(ARG(0));
    if (watched(ARG(0))) watch_log("locked", ARG(0), 0, c);
}
HLE(_ZN2nn2os11UnlockMutexEPNS0_9MutexTypeE) {
    if (watched(ARG(0))) watch_log("unlock", ARG(0), 0, c);
    mx_unlock(ARG(0));
}
HLE(_ZN2nn2os12TryLockMutexEPNS0_9MutexTypeE) {
    const int ok = nn_os_mutex_try_lock(GP(ARG(0))) ? 1 : 0;
    if (watched(ARG(0))) watch_log(ok ? "trylock ok" : "trylock failed", ARG(0), 0, c);
    RET(ok);
}
HLE(_ZN2nn2os28IsMutexLockedByCurrentThreadEPKNS0_9MutexTypeE) {
    RET(nn_os_mutex_is_locked_by_current_thread(GP(ARG(0))) ? 1 : 0);
}

/* ---- condition variable: in-struct futex in libs/src/os/os_ConditionVariable.cpp -------------------------- */
HLE(_ZN2nn2os27InitializeConditionVariableEPNS0_21ConditionVariableTypeE) { nn_os_cond_init(GP(ARG(0))); }
HLE(_ZN2nn2os25FinalizeConditionVariableEPNS0_21ConditionVariableTypeE) { nn_os_cond_fini(GP(ARG(0))); }
HLE(_ZN2nn2os23SignalConditionVariableEPNS0_21ConditionVariableTypeE) {
    if (watched_cv(ARG(0))) watch_log("signal", watch_mutex(), ARG(0), c);
    nn_os_cond_signal(GP(ARG(0)));
}
/* every waiter */
HLE(_ZN2nn2os26BroadcastConditionVariableEPNS0_21ConditionVariableTypeE) {
    if (watched_cv(ARG(0))) watch_log("broadcast", watch_mutex(), ARG(0), c);
    nn_os_cond_broadcast(GP(ARG(0)));
}
HLE(_ZN2nn2os21WaitConditionVariableEPNS0_21ConditionVariableTypeEPNS0_9MutexTypeE) {
    const int w = watched(ARG(1));
    if (w) {
        int i = 0;
        while (i < 8 && watch_cvs[i] && watch_cvs[i] != ARG(0)) i++;
        if (i < 8) watch_cvs[i] = ARG(0);
        watch_log("cv wait", ARG(1), ARG(0), c);
    }
    nn_os_cond_wait(GP(ARG(0)), GP(ARG(1)));
    if (w) watch_log("cv relocked", ARG(1), ARG(0), c);
}

/* log.wake_latency (diagnostic): for message queue waits by thread, every 5 s */
static int wake_lat_on(void) {
    static int on = -1;
    if (on < 0) on = setting_bool(SET_LOG_MUTEX_WAKE);
    return on;
}
static void wake_lat_note(int how, int64_t lat_ns) {   /* how: 0 ready, 1 spun, 2 slept */
    static os_mutex lk = OS_MUTEX_INIT;
    static struct { const char *thread; int64_t n[3], lat, max; } tab[32];
    static int64_t last;
    const char *thread = hos_thread_name(hos_self());
    os_mutex_lock(&lk);
    int i = 0;
    while (i < 32 && tab[i].thread && tab[i].thread != thread) i++;
    if (i < 32) {
        tab[i].thread = thread;
        tab[i].n[how]++;
        if (how == 2) {
            tab[i].lat += lat_ns;
            if (lat_ns > tab[i].max) tab[i].max = lat_ns;
        }
    }
    const int64_t now = hos_now_ns();
    if (now - last > 5000000000LL) {
        last = now;
        for (int k = 0; k < 32 && tab[k].thread; k++)
            if (tab[k].n[2] > 100)
                hos_log("wake: %s: %lld ready, %lld after spinning, %lld after sleeping (signal to running %.1f us average, "
                        "%.0f us longest)", tab[k].thread, (long long)tab[k].n[0], (long long)tab[k].n[1],
                        (long long)tab[k].n[2], tab[k].lat / 1e3 / (double)tab[k].n[2], tab[k].max / 1e3);
        memset(tab, 0, sizeof tab);
    }
    os_mutex_unlock(&lk);
}

/* ---- events (EventType, LightEventType, SystemEventType share this) ------------------------------------------ */
static void event_init(uint64_t key, int signaled, int clear_mode) { nn_os_event_init(GP(key), signaled != 0, clear_mode); }
static void event_fini(uint64_t key) { nn_os_event_fini(GP(key)); }
static void event_signal(uint64_t key) {
    nn_os_event_signal(GP(key));
    poke_multiwait_key(key);
}
static void event_clear(uint64_t key) { nn_os_event_clear(GP(key)); }
static int event_peek(uint64_t key) { return nn_os_event_wait(GP(key), 0, true) ? 1 : 0; }
static int event_wait(uint64_t key, int64_t timeout_ns, int try_only) {
    return nn_os_event_wait(GP(key), timeout_ns, try_only != 0) ? 1 : 0;
}

/* SignalEvent from host code (any host thread): devices the OS layer emulates, the video decoder for one. */
void hos_event_signal(uint64_t guest_event) { event_signal(guest_event); }

HLE(_ZN2nn2os15InitializeEventEPNS0_9EventTypeEbNS0_14EventClearModeE) { event_init(ARG(0), (int)(ARG(1) & 1), (int)ARG(2)); }
HLE(_ZN2nn2os13FinalizeEventEPNS0_9EventTypeE) { event_fini(ARG(0)); }
HLE(_ZN2nn2os11SignalEventEPNS0_9EventTypeE) { event_signal(ARG(0)); }
HLE(_ZN2nn2os10ClearEventEPNS0_9EventTypeE) { event_clear(ARG(0)); }

/* log.waits (diagnostic): event waits by guest caller and thread every 5 s (count, total, longest), the
   longest first: what a thread blocks on */
static int logged_wait(Ctx *c, uint64_t key, int64_t timeout_ns, int try_only, const char *what) {
    static int on = -1, long_waits = -1;
    if (on < 0) on = setting_bool(SET_LOG_WAITS);
    /* log.long_waits (diagnostic): an untimed wait still blocked after 5 s is logged (thread, caller), then goes on:
       what a stuck game waits for */
    if (long_waits < 0) long_waits = setting_bool(SET_LOG_LONG_WAITS);
    if (long_waits && !try_only && timeout_ns == 0) {
        static int logged;
        if (event_wait(key, 5000000000LL, 0)) return 1;
        if (logged++ < 64) hos_log("wait: %s blocked 5 s on a %s event %#llx (lr %#llx)", hos_thread_name(hos_self()), what,
                (unsigned long long)key, (unsigned long long)c->x[30]);
        const int r = event_wait(key, 0, 0);
        if (logged < 64) hos_log("wait: %s's %s event %#llx came (lr %#llx)", hos_thread_name(hos_self()), what,
                (unsigned long long)key, (unsigned long long)c->x[30]);
        return r;
    }
    if (!on || try_only) return event_wait(key, timeout_ns, try_only);
    const int64_t t0 = hos_now_ns();
    const int r = event_wait(key, timeout_ns, try_only);
    const int64_t took = hos_now_ns() - t0;
    static os_mutex lk = OS_MUTEX_INIT;
    static struct { uint64_t lr; const char *thread, *what; int64_t n, total, max; } tab[128];
    static int64_t last;
    const char *thread = hos_thread_name(hos_self());
    os_mutex_lock(&lk);
    int i = 0;
    while (i < 128 && tab[i].lr && !(tab[i].lr == c->x[30] && tab[i].thread == thread)) i++;
    if (i < 128) {
        tab[i].lr = c->x[30];
        tab[i].thread = thread;
        tab[i].what = what;
        tab[i].n++;
        tab[i].total += took;
        if (took > tab[i].max) tab[i].max = took;
    }
    const int64_t now = hos_now_ns();
    if (now - last > 5000000000LL) {
        last = now;
        for (int k = 0; k < 12; k++) {   /* the 12 longest totals */
            int best = -1;
            for (int j = 0; j < 128 && tab[j].lr; j++)
                if (tab[j].n && (best < 0 || tab[j].total > tab[best].total)) best = j;
            if (best < 0) break;
            hos_log("wait: %s %s lr %#llx: %lld waits, %.1f ms in all, longest %.2f ms", tab[best].thread ? tab[best].thread : "?",
                    tab[best].what, (unsigned long long)tab[best].lr, (long long)tab[best].n, tab[best].total / 1e6,
                    tab[best].max / 1e6);
            tab[best].n = 0;
        }
        memset(tab, 0, sizeof tab);
    }
    os_mutex_unlock(&lk);
    return r;
}

HLE(_ZN2nn2os20InitializeLightEventEPNS0_14LightEventTypeEbNS0_14EventClearModeE) { event_init(ARG(0), (int)(ARG(1) & 1), (int)ARG(2)); }
HLE(_ZN2nn2os18FinalizeLightEventEPNS0_14LightEventTypeE) { event_fini(ARG(0)); }
/* wait.who=<thread name> (diagnostic): which threads (and guest callers) signal the light events that thread
   waits on, every 5 s: the other end of its waits */
static const char *who_thread;
static uint64_t who_keys[64];
static int nwho_keys;
static void who_note_wait(Ctx *c, uint64_t key) {   /* wait.who_lr=<hex>: only waits from that caller */
    static int on = -1;
    static uint64_t only_lr;
    if (on < 0) {
        who_thread = setting_str(SET_WAIT_WHO);
        on = *who_thread != 0;
        only_lr = strtoull(setting_str(SET_WAIT_WHO_LR), NULL, 16);
    }
    if (!on || strcmp(hos_thread_name(hos_self()), who_thread) || (only_lr && c->x[30] != only_lr)) return;
    for (int i = 0; i < nwho_keys; i++)
        if (who_keys[i] == key) return;
    static int next;
    if (nwho_keys < 64) who_keys[nwho_keys++] = key;
    else who_keys[next++ & 63] = key;
}
static void who_note_signal(Ctx *c, uint64_t key) {
    if (!who_thread) return;
    int hit = 0;
    for (int i = 0; i < nwho_keys && !hit; i++) hit = who_keys[i] == key;
    if (!hit) return;
    static os_mutex lk = OS_MUTEX_INIT;
    static struct { uint64_t key, lr; const char *thread; int64_t n; } tab[64];
    static int64_t last;
    const char *thread = hos_thread_name(hos_self());
    os_mutex_lock(&lk);
    int i = 0;
    while (i < 64 && tab[i].key && !(tab[i].key == key && tab[i].lr == c->x[30] && tab[i].thread == thread)) i++;
    if (i < 64) {
        tab[i].key = key, tab[i].lr = c->x[30], tab[i].thread = thread;
        tab[i].n++;
    }
    const int64_t now = hos_now_ns();
    if (now - last > 5000000000LL) {
        last = now;
        for (int k = 0; k < 64 && tab[k].key; k++)
            hos_log("who: %s's event %#llx signaled by %s (lr %#llx) %lld times", who_thread,
                    (unsigned long long)tab[k].key, tab[k].thread, (unsigned long long)tab[k].lr, (long long)tab[k].n);
        memset(tab, 0, sizeof tab);
    }
    os_mutex_unlock(&lk);
}
HLE(_ZN2nn2os16SignalLightEventEPNS0_14LightEventTypeE) {
    who_note_signal(c, ARG(0));
    event_signal(ARG(0));
}
HLE(_ZN2nn2os15ClearLightEventEPNS0_14LightEventTypeE) { event_clear(ARG(0)); }
HLE(_ZN2nn2os14WaitLightEventEPNS0_14LightEventTypeE) {
    who_note_wait(c, ARG(0));
    logged_wait(c, ARG(0), 0, 0, "light");
}
HLE(_ZN2nn2os19TimedWaitLightEventEPNS0_14LightEventTypeENS_8TimeSpanE) {
    RET(event_wait(ARG(0), (int64_t)ARG(1) > 0 ? (int64_t)ARG(1) : 1, (int64_t)ARG(1) <= 0));
}

/* System events are created by other HLE APIs (vsync, audio device changes ...) with hos_system_event_init. */
void hos_system_event_init(uint64_t key, int autoclear) { event_init(key, 0, autoclear); }
void hos_system_event_signal(uint64_t key) { event_signal(key); }
HLE(_ZN2nn2os18DestroySystemEventEPNS0_15SystemEventTypeE) { event_fini(ARG(0)); }
HLE(_ZN2nn2os16ClearSystemEventEPNS0_15SystemEventTypeE) { event_clear(ARG(0)); }
HLE(_ZN2nn2os15WaitSystemEventEPNS0_15SystemEventTypeE) { logged_wait(c, ARG(0), 0, 0, "system"); }
HLE(_ZN2nn2os18TryWaitSystemEventEPNS0_15SystemEventTypeE) { RET(event_wait(ARG(0), 0, 1)); }

/* ---- timer events: in-struct futex in libs/src/os/os_TimerEvent.cpp ---------------------------------------- */
HLE(_ZN2nn2os20InitializeTimerEventEPNS0_14TimerEventTypeENS0_14EventClearModeE) {
    nn_os_timer_init(GP(ARG(0)), (int)ARG(1));
}
HLE(_ZN2nn2os18FinalizeTimerEventEPNS0_14TimerEventTypeE) { nn_os_timer_fini(GP(ARG(0))); }
/* StartPeriodicTimerEvent(TimerEventType*, TimeSpan first, TimeSpan interval) */
HLE(_ZN2nn2os23StartPeriodicTimerEventEPNS0_14TimerEventTypeENS_8TimeSpanES3_) {
    nn_os_timer_start_periodic(GP(ARG(0)), (int64_t)ARG(1), (int64_t)ARG(2));
    poke_multiwait_key(ARG(0));
}
HLE(_ZN2nn2os16SignalTimerEventEPNS0_14TimerEventTypeE) {
    nn_os_timer_signal(GP(ARG(0)));
    poke_multiwait_key(ARG(0));
}
HLE(_ZN2nn2os15ClearTimerEventEPNS0_14TimerEventTypeE) { nn_os_timer_clear(GP(ARG(0))); }
HLE(_ZN2nn2os14WaitTimerEventEPNS0_14TimerEventTypeE) { nn_os_timer_wait(GP(ARG(0))); }

/* ---- semaphores (normal and light): in-struct futex in libs/src/os/os_Semaphore.cpp --------------------- */
static void sema_init(uint64_t key, int initial, int max) { nn_os_sema_init(GP(key), initial, max); }
static void sema_fini(uint64_t key) { nn_os_sema_fini(GP(key)); }
static void sema_acquire(uint64_t key) { nn_os_sema_acquire(GP(key)); }
static void sema_release(uint64_t key, int n) {
    nn_os_sema_release(GP(key), n);
    poke_multiwait_key(key);
}
HLE(_ZN2nn2os19InitializeSemaphoreEPNS0_13SemaphoreTypeEii) { sema_init(ARG(0), (int)ARG(1), (int)ARG(2)); }
HLE(_ZN2nn2os17FinalizeSemaphoreEPNS0_13SemaphoreTypeE) { sema_fini(ARG(0)); }
HLE(_ZN2nn2os16AcquireSemaphoreEPNS0_13SemaphoreTypeE) { sema_acquire(ARG(0)); }
HLE(_ZN2nn2os16ReleaseSemaphoreEPNS0_13SemaphoreTypeEi) { sema_release(ARG(0), (int)ARG(1)); }
HLE(_ZN2nn2os24InitializeLightSemaphoreEPNS0_18LightSemaphoreTypeEii) { sema_init(ARG(0), (int)ARG(1), (int)ARG(2)); }
HLE(_ZN2nn2os22FinalizeLightSemaphoreEPNS0_18LightSemaphoreTypeE) { sema_fini(ARG(0)); }
HLE(_ZN2nn2os21AcquireLightSemaphoreEPNS0_18LightSemaphoreTypeE) { sema_acquire(ARG(0)); }
HLE(_ZN2nn2os21ReleaseLightSemaphoreEPNS0_18LightSemaphoreTypeE) { sema_release(ARG(0), 1); }
/* (runtime) the count overload, which OoT imports: left to the guest SDK it would bypass the host's state */
HLE(_ZN2nn2os21ReleaseLightSemaphoreEPNS0_18LightSemaphoreTypeEi) { sema_release(ARG(0), (int)ARG(1)); }

/* ---- message queues (normal and light): in-struct futex in libs/src/os/os_MessageQueue.cpp --------------- */
static void queue_init(uint64_t key, int capacity) { nn_os_queue_init(GP(key), capacity); }
static void queue_fini(uint64_t key) { nn_os_queue_fini(GP(key)); }
/* (mkw-recomp) log.queues: the first 400 puts (thread, queue, value) */
static void queue_trace(uint64_t key, uint64_t v, const char *what) {
    static int on = -1;
    static volatile int32_t n;
    if (on < 0) on = setting_bool(SET_LOG_QUEUES);
    if (on && os_atomic_inc(&n) <= 400)
        hos_log("queue: %s %s %#llx value %#llx", hos_thread_name(hos_self()), what, (unsigned long long)key,
                (unsigned long long)v);
}
/* mode: 0 send (back), 1 jam (front). try: do not block. Returns 1 if done. */
static int queue_put(uint64_t key, uint64_t v, int jam, int try_only) {
    queue_trace(key, v, jam ? "jam" : "send");
    if (!nn_os_queue_put(GP(key), v, jam != 0, try_only != 0)) return 0;
    poke_multiwait_key(key);
    return 1;
}
/* take: remove it; timeout_ns: < 0 forever, 0 try, > 0 timed. Returns 1 if a value was read. */
static int queue_get(uint64_t key, uint64_t *out, int take, int64_t timeout_ns) {
    const int64_t t0 = timeout_ns != 0 && wake_lat_on() ? hos_now_ns() : 0;
    if (!nn_os_queue_get(GP(key), out, take != 0, timeout_ns)) return 0;
    if (t0) wake_lat_note(2, hos_now_ns() - t0);
    if (take) poke_multiwait_key(key);
    return 1;
}

HLE(_ZN2nn2os22InitializeMessageQueueEPNS0_16MessageQueueTypeEPmm) { queue_init(ARG(0), (int)ARG(2)); }
HLE(_ZN2nn2os20FinalizeMessageQueueEPNS0_16MessageQueueTypeE) { queue_fini(ARG(0)); }
HLE(_ZN2nn2os16SendMessageQueueEPNS0_16MessageQueueTypeEm) { queue_put(ARG(0), ARG(1), 0, 0); }
HLE(_ZN2nn2os19ReceiveMessageQueueEPmPNS0_16MessageQueueTypeE) {
    uint64_t v;
    queue_get(ARG(1), &v, 1, -1);
    G64(ARG(0)) = v;
}

HLE(_ZN2nn2os27InitializeLightMessageQueueEPNS0_21LightMessageQueueTypeEPmm) { queue_init(ARG(0), (int)ARG(2)); }
HLE(_ZN2nn2os25FinalizeLightMessageQueueEPNS0_21LightMessageQueueTypeE) { queue_fini(ARG(0)); }
HLE(_ZN2nn2os21SendLightMessageQueueEPNS0_21LightMessageQueueTypeEm) { queue_put(ARG(0), ARG(1), 0, 0); }
HLE(_ZN2nn2os24TrySendLightMessageQueueEPNS0_21LightMessageQueueTypeEm) { RET(queue_put(ARG(0), ARG(1), 0, 1)); }
HLE(_ZN2nn2os20JamLightMessageQueueEPNS0_21LightMessageQueueTypeEm) { queue_put(ARG(0), ARG(1), 1, 0); }
HLE(_ZN2nn2os23TryJamLightMessageQueueEPNS0_21LightMessageQueueTypeEm) { RET(queue_put(ARG(0), ARG(1), 1, 1)); }
HLE(_ZN2nn2os24ReceiveLightMessageQueueEPmPNS0_21LightMessageQueueTypeE) {
    uint64_t v;
    queue_get(ARG(1), &v, 1, -1);
    G64(ARG(0)) = v;
}
HLE(_ZN2nn2os27TryReceiveLightMessageQueueEPmPNS0_21LightMessageQueueTypeE) {
    uint64_t v;
    int ok = queue_get(ARG(1), &v, 1, 0);
    if (ok) G64(ARG(0)) = v;
    RET(ok);
}
HLE(_ZN2nn2os24TryPeekLightMessageQueueEPmPKNS0_21LightMessageQueueTypeE) {
    uint64_t v;
    int ok = queue_get(ARG(1), &v, 0, 0);
    if (ok) G64(ARG(0)) = v;
    RET(ok);
}
HLE(_ZN2nn2os26TimedPeekLightMessageQueueEPmPKNS0_21LightMessageQueueTypeENS_8TimeSpanE) {
    uint64_t v;
    int64_t t = (int64_t)ARG(2);
    int ok = queue_get(ARG(1), &v, 0, t > 0 ? t : 0);
    if (ok) G64(ARG(0)) = v;
    RET(ok);
}

/* ---- reader/writer locks: in-struct futex in libs/src/os/os_ReaderWriterLock.cpp -------------------------- */
static void rw_init(uint64_t key) { nn_os_rwlock_init(GP(key)); }
static void rw_fini(uint64_t key) { nn_os_rwlock_fini(GP(key)); }
static void rw_read(uint64_t key) { nn_os_rwlock_acquire_read(GP(key)); }
static int rw_try_read(uint64_t key) { return nn_os_rwlock_try_acquire_read(GP(key)) ? 1 : 0; }
static void rw_unread(uint64_t key) { nn_os_rwlock_release_read(GP(key)); }
static int rw_write(uint64_t key, int try_only) {
    if (try_only) return nn_os_rwlock_try_acquire_write(GP(key)) ? 1 : 0;
    nn_os_rwlock_acquire_write(GP(key));
    return 1;
}
static void rw_unwrite(uint64_t key) { nn_os_rwlock_release_write(GP(key)); }
static int rw_is_write_held(uint64_t key) {
    return nn_os_rwlock_is_write_lock_held_by_current_thread(GP(key)) ? 1 : 0;
}
HLE(_ZN2nn2os26InitializeReaderWriterLockEPNS0_20ReaderWriterLockTypeE) { rw_init(ARG(0)); }
HLE(_ZN2nn2os24FinalizeReaderWriterLockEPNS0_20ReaderWriterLockTypeE) { rw_fini(ARG(0)); }
HLE(_ZN2nn2os15AcquireReadLockEPNS0_20ReaderWriterLockTypeE) { rw_read(ARG(0)); }
HLE(_ZN2nn2os18TryAcquireReadLockEPNS0_20ReaderWriterLockTypeE) { RET(rw_try_read(ARG(0))); }
HLE(_ZN2nn2os15ReleaseReadLockEPNS0_20ReaderWriterLockTypeE) { rw_unread(ARG(0)); }
HLE(_ZN2nn2os16AcquireWriteLockEPNS0_20ReaderWriterLockTypeE) { rw_write(ARG(0), 0); }
HLE(_ZN2nn2os19TryAcquireWriteLockEPNS0_20ReaderWriterLockTypeE) { RET(rw_write(ARG(0), 1)); }
HLE(_ZN2nn2os16ReleaseWriteLockEPNS0_20ReaderWriterLockTypeE) { rw_unwrite(ARG(0)); }
HLE(_ZN2nn2os30IsWriteLockHeldByCurrentThreadEPKNS0_20ReaderWriterLockTypeE) { RET(rw_is_write_held(ARG(0))); }

/* ---- multi-wait: holders over events, timers, threads, semaphores, queues; WaitAny returns the first ready one -- */
enum { H_EVENT, H_TIMER, H_THREAD, H_SEMA, H_QUEUE_NOT_EMPTY, H_QUEUE_NOT_FULL, H_NATIVE };
typedef struct GuestMultiWaitHolder GuestMultiWaitHolder;
typedef struct GuestMultiWait {
    GuestMultiWaitHolder **links;
    int nlinks, caplinks;
} GuestMultiWait;
struct GuestMultiWaitHolder {
    uint64_t key;       /* guest address of this holder (returned by WaitAny) */
    uint64_t event;     /* guest address of the watched object */
    uint64_t user_data;
    GuestMultiWait *mw;
    int kind;
};
static inline GuestMultiWait *gmw_of(uint64_t key) { return (GuestMultiWait *)GP(key); }
static inline GuestMultiWaitHolder *gmwh_of(uint64_t key) { return (GuestMultiWaitHolder *)GP(key); }

static void holder(Ctx *c, int what) {
    GuestMultiWaitHolder *h = gmwh_of(ARG(0));
    memset(h, 0, sizeof *h);
    h->key = ARG(0);
    h->event = ARG(1);
    h->kind = what;
}
/* Ready now? Consumes an auto-clear event's signal, as the kernel does when a wait is satisfied by it. */
static int holder_ready(GuestMultiWaitHolder *h) {
    switch (h->kind) {
    case H_EVENT: return event_peek(h->event);
    case H_TIMER: return nn_os_timer_is_ready(GP(h->event)) ? 1 : 0;
    case H_THREAD: return 0;   /* thread exit is not tracked as an object yet */
    case H_SEMA: return nn_os_sema_is_available(GP(h->event)) ? 1 : 0;
    case H_QUEUE_NOT_EMPTY: return !nn_os_queue_is_empty(GP(h->event)) ? 1 : 0;
    case H_QUEUE_NOT_FULL: return !nn_os_queue_is_full(GP(h->event)) ? 1 : 0;
    default: return 0;         /* native handles: never, without a kernel behind them */
    }
}
/* The guest address a holder watches, whose changes poke WaitAny (poke_multiwait_key); 0: threads and native handles, never
   ready. The address alone: no object lookup (Unlink runs at teardown, often after the object was finalized) */
static uint64_t holder_watch(const GuestMultiWaitHolder *h) {
    return h->kind == H_THREAD || h->kind == H_NATIVE ? 0 : h->event;
}
HLE(_ZN2nn2os19InitializeMultiWaitEPNS0_13MultiWaitTypeE) { memset(gmw_of(ARG(0)), 0, sizeof(GuestMultiWait)); }
HLE(_ZN2nn2os17FinalizeMultiWaitEPNS0_13MultiWaitTypeE) {
    GuestMultiWait *mw = gmw_of(ARG(0));
    free(mw->links);
    memset(mw, 0, sizeof *mw);
}
HLE(_ZN2nn2os25InitializeMultiWaitHolderEPNS0_19MultiWaitHolderTypeEPNS0_9EventTypeE) { holder(c, H_EVENT); }
HLE(_ZN2nn2os25InitializeMultiWaitHolderEPNS0_19MultiWaitHolderTypeEPNS0_15SystemEventTypeE) { holder(c, H_EVENT); }
HLE(_ZN2nn2os25InitializeMultiWaitHolderEPNS0_19MultiWaitHolderTypeEPNS0_14TimerEventTypeE) { holder(c, H_TIMER); }
HLE(_ZN2nn2os25InitializeMultiWaitHolderEPNS0_19MultiWaitHolderTypeEPNS0_10ThreadTypeE) { holder(c, H_THREAD); }
HLE(_ZN2nn2os25InitializeMultiWaitHolderEPNS0_19MultiWaitHolderTypeEPNS0_13SemaphoreTypeE) { holder(c, H_SEMA); }
HLE(_ZN2nn2os25InitializeMultiWaitHolderEPNS0_19MultiWaitHolderTypeEPNS0_16MessageQueueTypeENS0_20MessageQueueWaitTypeE) {
    holder(c, (int)ARG(2) == 0 ? H_QUEUE_NOT_FULL : H_QUEUE_NOT_EMPTY);   /* MessageQueueWaitType: ForNotFull = 0 (assumed) */
}
HLE(_ZN2nn2os25InitializeMultiWaitHolderEPNS0_19MultiWaitHolderTypeEj) { holder(c, H_NATIVE); }
HLE(_ZN2nn2os26SetMultiWaitHolderUserDataEPNS0_19MultiWaitHolderTypeEm) { gmwh_of(ARG(0))->user_data = ARG(1); }
HLE(_ZN2nn2os26GetMultiWaitHolderUserDataEPKNS0_19MultiWaitHolderTypeE) { RET(gmwh_of(ARG(0))->user_data); }
HLE(_ZN2nn2os23FinalizeMultiWaitHolderEPNS0_19MultiWaitHolderTypeE) { memset(gmwh_of(ARG(0)), 0, sizeof(GuestMultiWaitHolder)); }
HLE(_ZN2nn2os19LinkMultiWaitHolderEPNS0_13MultiWaitTypeEPNS0_19MultiWaitHolderTypeE) {
    GuestMultiWait *mw = gmw_of(ARG(0));
    GuestMultiWaitHolder *h = gmwh_of(ARG(1));
    os_mutex_lock(&mw_lock);
    if (mw->nlinks == mw->caplinks) {
        mw->caplinks = mw->caplinks ? mw->caplinks * 2 : 8;
        mw->links = (GuestMultiWaitHolder **)realloc(mw->links, mw->caplinks * sizeof *mw->links);
    }
    mw->links[mw->nlinks++] = h;
    h->mw = mw;
    if (holder_watch(h)) mw_watch_add_locked(holder_watch(h));
    os_mutex_unlock(&mw_lock);
    os_cond_broadcast(&mw_cv);   /* (a WaitAny asleep on this multi-wait looks at the new holder, which may be ready) */
}
HLE(_ZN2nn2os21UnlinkMultiWaitHolderEPNS0_19MultiWaitHolderTypeE) {
    GuestMultiWaitHolder *h = gmwh_of(ARG(0));
    GuestMultiWait *mw = h->mw;
    os_mutex_lock(&mw_lock);
    if (mw) {
        for (int i = 0; i < mw->nlinks; i++)
            if (mw->links[i] == h) { mw->links[i] = mw->links[--mw->nlinks]; break; }
        if (holder_watch(h)) mw_watch_remove_locked(holder_watch(h));
    }
    h->mw = NULL;
    os_mutex_unlock(&mw_lock);
}
/* WaitAny / TimedWaitAny / TryWaitAny -> the first ready holder, or 0. timeout_ns: < 0 forever, 0 try.
   Every change that can make a holder ready pokes mw_cv (event_signal, the semaphore, the queues, the timers' starts,
   a Link); a timer's due time ends the sleep by itself. Threads and native handles are never ready. */
static uint64_t wait_any(uint64_t multiwait, int64_t timeout_ns) {
    GuestMultiWait *mw = gmw_of(multiwait);
    int64_t deadline = timeout_ns > 0 ? hos_now_ns() + timeout_ns : 0;
    os_mutex_lock(&mw_lock);
    os_atomic_inc(&mw_waiting);
    uint64_t found = 0;
    for (;;) {
        int64_t wake = deadline ? deadline : INT64_MAX;
        for (int i = 0; i < mw->nlinks && !found; i++) {
            if (holder_ready(mw->links[i])) found = mw->links[i]->key;
            else if (mw->links[i]->kind == H_TIMER) {
                const int64_t due = nn_os_timer_due_ns(GP(mw->links[i]->event));
                if (due && due < wake) wake = due;
            }
        }
        if (found) break;
        const int64_t now = hos_now_ns();
        if (timeout_ns == 0 || (timeout_ns > 0 && now >= deadline)) break;
        const int64_t left = wake - now;
        os_cond_wait(&mw_cv, &mw_lock, wake == INT64_MAX ? OS_FOREVER : left < 1000 ? 1000 : left);
    }
    os_atomic_dec(&mw_waiting);
    os_mutex_unlock(&mw_lock);
    return found;
}
HLE(_ZN2nn2os7WaitAnyEPNS0_13MultiWaitTypeE) { RET(wait_any(ARG(0), -1)); }
HLE(_ZN2nn2os12TimedWaitAnyEPNS0_13MultiWaitTypeENS_8TimeSpanE) { RET(wait_any(ARG(0), (int64_t)ARG(1) > 0 ? (int64_t)ARG(1) : 0)); }
HLE(_ZN2nn2os10TryWaitAnyEPNS0_13MultiWaitTypeE) { RET(wait_any(ARG(0), 0)); }
HLE(_ZN2nn2os24UnlinkAllMultiWaitHolderEPNS0_13MultiWaitTypeE) {
    GuestMultiWait *mw = gmw_of(ARG(0));
    os_mutex_lock(&mw_lock);
    for (int i = 0; i < mw->nlinks; i++) {
        if (holder_watch(mw->links[i])) mw_watch_remove_locked(holder_watch(mw->links[i]));
        mw->links[i]->mw = NULL;
    }
    mw->nlinks = 0;
    os_mutex_unlock(&mw_lock);
}
HLE(_ZN2nn2os22MoveAllMultiWaitHolderEPNS0_13MultiWaitTypeES2_) {
    GuestMultiWait *to = gmw_of(ARG(0)), *from = gmw_of(ARG(1));
    os_mutex_lock(&mw_lock);
    for (int i = 0; i < from->nlinks; i++) {
        if (to->nlinks == to->caplinks) {
            to->caplinks = to->caplinks ? to->caplinks * 2 : 8;
            to->links = (GuestMultiWaitHolder **)realloc(to->links, to->caplinks * sizeof *to->links);
        }
        to->links[to->nlinks++] = from->links[i];
        from->links[i]->mw = to;
    }
    from->nlinks = 0;
    os_mutex_unlock(&mw_lock);
}

/* ---- system events made by the SDK itself (the game's come from other HLE APIs) ------------------------------- */
/* CreateSystemEvent(SystemEventType*, EventClearMode, bool interProcess) -> Result */
HLE(_ZN2nn2os17CreateSystemEventEPNS0_15SystemEventTypeENS0_14EventClearModeEb) { event_init(ARG(0), 0, (int)ARG(1)); RET(0); }
HLE(_ZN2nn2os17SignalSystemEventEPNS0_15SystemEventTypeE) { event_signal(ARG(0)); }
HLE(_ZN2nn2os20TimedWaitSystemEventEPNS0_15SystemEventTypeENS_8TimeSpanE) {
    RET(logged_wait(c, ARG(0), (int64_t)ARG(1) > 0 ? (int64_t)ARG(1) : 1, (int64_t)ARG(1) <= 0, "system timed"));
}
/* Attaching kernel handles: without a kernel nothing ever signals them, which is what an idle device would do. */
HLE(_ZN2nn2os33AttachReadableHandleToSystemEventEPNS0_15SystemEventTypeEjbNS0_14EventClearModeE) { event_init(ARG(0), 0, (int)ARG(3)); }
HLE(_ZN2nn2os33AttachWritableHandleToSystemEventEPNS0_15SystemEventTypeEjbNS0_14EventClearModeE) { event_init(ARG(0), 0, (int)ARG(3)); }
HLE(_ZN2nn2os17AttachSystemEventEPNS0_15SystemEventTypeEjbjbNS0_14EventClearModeE) { event_init(ARG(0), 0, (int)ARG(5)); }
HLE(_ZN2nn2os33DetachReadableHandleOfSystemEventEPNS0_15SystemEventTypeE) { RET(0xFFFF0001u); }
HLE(_ZN2nn2os33DetachWritableHandleOfSystemEventEPNS0_15SystemEventTypeE) { RET(0xFFFF0002u); }
HLE(_ZN2nn2os30GetReadableHandleOfSystemEventEPKNS0_15SystemEventTypeE) { RET(0xFFFF0001u); }
HLE(_ZN2nn2os30GetWritableHandleOfSystemEventEPKNS0_15SystemEventTypeE) { RET(0xFFFF0002u); }

/* ---- the remaining waits on the HLE's objects ----------------------------------------------------------------- */
HLE(_ZN2nn2os9WaitEventEPNS0_9EventTypeE) { event_wait(ARG(0), 0, 0); }
HLE(_ZN2nn2os12TryWaitEventEPNS0_9EventTypeE) { RET(event_wait(ARG(0), 0, 1)); }
HLE(_ZN2nn2os14TimedWaitEventEPNS0_9EventTypeENS_8TimeSpanE) {
    RET(event_wait(ARG(0), (int64_t)ARG(1) > 0 ? (int64_t)ARG(1) : 1, (int64_t)ARG(1) <= 0));
}
HLE(_ZN2nn2os17TryWaitLightEventEPNS0_14LightEventTypeE) { RET(event_wait(ARG(0), 0, 1)); }
HLE(_ZN2nn2os17TryWaitTimerEventEPNS0_14TimerEventTypeE) { RET(nn_os_timer_try_wait(GP(ARG(0))) ? 1 : 0); }
/* TimedWaitConditionVariable(cv, mutex, TimeSpan) -> ConditionVariableStatus (0 timeout, 1 no timeout) */
HLE(_ZN2nn2os26TimedWaitConditionVariableEPNS0_21ConditionVariableTypeEPNS0_9MutexTypeENS_8TimeSpanE) {
    RET(nn_os_cond_timed_wait(GP(ARG(0)), GP(ARG(1)), (int64_t)ARG(2)) ? 1 : 0);
}

/* ---- (mkw-recomp) MKW's SDK: the variants TOTK never called. Every call on an object the HLE made must reach the
   HLE: one left to the lifted SDK writes the SDK's own structure and never wakes an HLE waiter (the loader threads
   slept forever on ReceiveMessageQueue while the game posted their work with TrySendMessageQueue). ---------------- */
HLE(_ZN2nn2os19TrySendMessageQueueEPNS0_16MessageQueueTypeEm) { RET(queue_put(ARG(0), ARG(1), 0, 1)); }
HLE(_ZN2nn2os15JamMessageQueueEPNS0_16MessageQueueTypeEm) { queue_put(ARG(0), ARG(1), 1, 0); }
HLE(_ZN2nn2os18TryJamMessageQueueEPNS0_16MessageQueueTypeEm) { RET(queue_put(ARG(0), ARG(1), 1, 1)); }
HLE(_ZN2nn2os22TryReceiveMessageQueueEPmPNS0_16MessageQueueTypeE) {
    uint64_t v;
    const int ok = queue_get(ARG(1), &v, 1, 0);
    if (ok) G64(ARG(0)) = v;
    RET(ok);
}
/* ReleaseSemaphore(SemaphoreType*): the Switch 2 SDK's form without a count */
HLE(_ZN2nn2os16ReleaseSemaphoreEPNS0_13SemaphoreTypeE) { sema_release(ARG(0), 1); }
HLE(_ZN2nn2os19TryAcquireSemaphoreEPNS0_13SemaphoreTypeE) { RET(nn_os_sema_try_acquire(GP(ARG(0))) ? 1 : 0); }
/* StartOneShotTimerEvent(TimerEventType*, TimeSpan): a periodic timer without a period */
HLE(_ZN2nn2os22StartOneShotTimerEventEPNS0_14TimerEventTypeENS_8TimeSpanE) {
    nn_os_timer_start_periodic(GP(ARG(0)), (int64_t)ARG(1), 0);
    poke_multiwait_key(ARG(0));
}
/* GenerateRandomBytes(void*, size_t) */
HLE(_ZN2nn2os19GenerateRandomBytesEPvm) {
    uint8_t *p = (uint8_t *)GP(ARG(0));
    static volatile int64_t state = 0x9E3779B97F4A7C15LL;
    for (uint64_t i = 0; i < ARG(1); i++) {
        const uint64_t x = (uint64_t)os_atomic_add(&state, (int64_t)0x9E3779B97F4A7C15LL);
        p[i] = (uint8_t)((x ^ (x >> 29) ^ (x >> 47)) * 0xBF58476D1CE4E5B9ULL >> 56);
    }
}
