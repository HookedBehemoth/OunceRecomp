/* nn_os_sync.c's multi-wait (the watched-address table, poke_multiwait_key, event_peek and the multi-wait section: the
   holders, Link/Unlink/UnlinkAll/MoveAll, holder_ready and wait_any) over test guest memory, the objects' states (libs'
   nn::os events, timers, semaphores and queues) faked by address. Counts WakeAllConditionVariable-style wakes, every read
   of an object's state, and every sleep; mw_lock's holder is tracked. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef struct { int x; } os_mutex;
typedef struct { int x; } os_cond;
#define OS_MUTEX_INIT {0}
#define OS_COND_INIT {0}
#define OS_FOREVER ((int64_t)-1)
static int lock_depth, wakes, state_reads, blocking_waits;
static int fail_next_realloc;
static void *test_realloc(void *p, size_t n) {
    if (fail_next_realloc) { fail_next_realloc = 0; return NULL; }
    return realloc(p, n);
}
#define realloc test_realloc
#define os_atomic_load(p) (*(p))
#define os_atomic_inc(p) (++*(p))
#define os_atomic_dec(p) (--*(p))
static void *mw_lock_at;   /* (set in main) */
static int mw_held;        /* (mw_lock itself held: any sleep then must let it go) */
static void os_mutex_lock(os_mutex *l) { lock_depth++; if ((void *)l == mw_lock_at) mw_held++; }
static void os_mutex_unlock(os_mutex *l) { lock_depth--; if ((void *)l == mw_lock_at) mw_held--; }
static void os_cond_broadcast(os_cond *cv) { (void)cv; wakes++; }
static int64_t hos_now_ns(void) { static int64_t t = 1000; return t += 100000; }   /* (0.1 ms a call: timed waits end) */
static void (*on_sleep)(void);
static int os_cond_wait(void *cv, void *lk, int64_t ns) {
    (void)cv; (void)ns;
    if (lock_depth > 1) { puts("FAIL: a sleep holding another lock beside mw_lock"); exit(1); }
    if (mw_held && lk != mw_lock_at) { puts("FAIL: a sleep with mw_lock held that does not let mw_lock go"); exit(1); }
    if (on_sleep) on_sleep();   /* (an untimed WaitAny: something gets signaled while it sleeps) */
    return 0;
}
/* test guest memory: a multi-wait, a holder or an object every 64 bytes */
static uint8_t guest[1 << 16] __attribute__((aligned(64)));
#define GP(a) ((void *)(guest + (a)))
static uint64_t K(int n) { return 64u * (uint64_t)n; }
/* the objects' states, by address (libs keeps them in the guest's structs) */
typedef struct { int signaled, autoclear, sema, qlen, qcap; int64_t due; } Fake;
static Fake *fake(const void *p) { state_reads++; return (Fake *)p; }
extern "C" {
static bool nn_os_event_wait(void *e, int64_t timeout_ns, bool try_only) {
    if (timeout_ns || !try_only) blocking_waits++;
    Fake *f = fake(e);
    if (!f->signaled) return false;
    if (f->autoclear) f->signaled = 0;
    return true;
}
static bool nn_os_timer_is_ready(const void *t) { const Fake *f = fake(t); return f->due && hos_now_ns() >= f->due; }
static int64_t nn_os_timer_due_ns(const void *t) { return fake(t)->due; }
static bool nn_os_sema_is_available(const void *s) { return fake(s)->sema > 0; }
static bool nn_os_queue_is_empty(const void *q) { return fake(q)->qlen == 0; }
static bool nn_os_queue_is_full(const void *q) { const Fake *f = fake(q); return f->qlen >= f->qcap; }
}
typedef struct { uint64_t x[8]; } Ctx;
#define ARG(i) (c->x[i])
#define RET(v) (c->x[0] = (uint64_t)(v))
#define HLE(name) static void name(Ctx *c)
static os_mutex mw_lock = OS_MUTEX_INIT;
static os_cond mw_cv = OS_COND_INIT;
static volatile int32_t mw_waiting;
@FUNCTIONS@
static int bad;
static int count(uint64_t k) { const int i = mw_watched_at_locked(k); return i < 0 ? 0 : mw_watched[i].n; }
static void expect(const char *step, uint64_t e1, int n1, uint64_t e2, int n2) {
    if (count(e1) != n1 || count(e2) != n2) {
        printf("FAIL after %s: %#llx watched by %d (want %d), %#llx by %d (want %d)\n", step, (unsigned long long)e1, count(e1), n1,
               (unsigned long long)e2, count(e2), n2);
        bad = 1;
    }
}
static int poked(uint64_t k, int waiting) { mw_waiting = waiting; wakes = 0; poke_multiwait_key(k); return wakes; }
static void call(void (*f)(Ctx *), uint64_t a, uint64_t b = 0, uint64_t d = 0) { Ctx c = {{a, b, d}}; f(&c); }
static GuestMultiWaitHolder *holder_at(uint64_t k) { return gmwh_of(k); }
int main(void) {
    mw_lock_at = &mw_lock;
    const uint64_t E1 = K(1), E2 = K(2), T = K(3), A = K(10), B = K(11), h1 = K(20), h2 = K(21), h3 = K(22), h4 = K(23);
    call(INIT_MW, A), call(INIT_MW, B);
    call(HOLDER_EVENT, h1, E1), call(HOLDER_EVENT, h2, E1), call(HOLDER_EVENT, h3, E2), call(HOLDER_THREAD, h4, T);
    if (poked(E1, 1)) { puts("FAIL: an unwatched change woke WaitAny"); bad = 1; }
    for (uint64_t h = h1; h <= h4; h += 64) call(LINK, A, h);
    expect("four links", E1, 2, E2, 1);
    if (count(T)) { puts("FAIL: a thread's holder (never ready) is watched"); bad = 1; }
    if (poked(E1, 1) != 1 || poked(E2, 1) != 1) { puts("FAIL: a watched change did not wake WaitAny"); bad = 1; }
    if (poked(K(5), 1)) { puts("FAIL: an unwatched change woke WaitAny with holders linked"); bad = 1; }
    if (poked(E1, 0)) { puts("FAIL: a wake with no WaitAny waiting"); bad = 1; }
    call(UNLINK, h2);
    expect("unlink one", E1, 1, E2, 1);
    call(UNLINK, h2);
    expect("unlink it again", E1, 1, E2, 1);
    memset(GP(E1), 0, 64);   /* (event 1 initialized again, its holder still linked: watched by address) */
    if (poked(E1, 1) != 1) { puts("FAIL: a re-initialized watched event no longer wakes WaitAny"); bad = 1; }
    call(MOVEALL, B, A);
    expect("move all", E1, 1, E2, 1);
    if (holder_at(h1)->mw != gmw_of(B) || gmw_of(A)->nlinks) { puts("FAIL: move all did not move the holders"); bad = 1; }
    memset(GP(E2), 0xff, 64);   /* (event 2 finalized, its memory reused, before its holder is unlinked) */
    call(UNLINKALL, B);
    expect("unlink all", E1, 0, E2, 0);
    call(LINK, A, h1);
    call(UNLINKALL, B);
    expect("link again, unlink all of the other", E1, 1, E2, 0);
    call(UNLINK, h1);
    expect("unlink the last", E1, 0, E2, 0);
    if (mw_nwatched) { printf("FAIL: %d addresses still watched\n", mw_nwatched); bad = 1; }
    if (state_reads) { printf("FAIL: link, unlink, move or a poke read a watched object's state %d times\n", state_reads); bad = 1; }

    /* an allocation failure in the watched-address table: wakes are kept (every change wakes WaitAny from then on) */
    const uint64_t M = K(40);
    call(INIT_MW, M);
    gmw_of(M)->links = (GuestMultiWaitHolder **)realloc(NULL, 32 * sizeof *gmw_of(M)->links);   /* (the holders' array has room) */
    gmw_of(M)->caplinks = 32;
    for (int k = 1; k <= 17; k++) {
        call(HOLDER_EVENT, K(200 + k), K(300 + k));
        if (k <= 16) call(LINK, M, K(200 + k));
    }
    fail_next_realloc = 1;
    call(LINK, M, K(217));
    if (fail_next_realloc || poked(K(317), 1) != 1) { puts("FAIL: failed watch registration lost a wake"); bad = 1; }
    call(UNLINK, K(201));   /* free a table slot, then link a second holder over the same address */
    call(HOLDER_EVENT, K(218), K(317));
    call(LINK, M, K(218));
    call(UNLINK, K(217));
    if (poked(K(317), 1) != 1) { puts("FAIL: unlink of an uncounted holder hid another live holder"); bad = 1; }
    call(UNLINKALL, M);
    if (mw_nwatched) { puts("FAIL: watches remain after the allocation failure's cleanup"); bad = 1; }

    /* WaitAny's scan (holds mw_lock): a holder of every kind holder_ready reads; only the try form of an event wait, and
       sleeps that let mw_lock go */
    const uint64_t W = K(42);
    call(INIT_MW, W);
    const uint64_t ev = K(110), tm = K(111), se = K(112), qe = K(113), qf = K(114);
    call(HOLDER_EVENT, K(100), ev), call(HOLDER_TIMER, K(101), tm), call(HOLDER_SEMA, K(102), se);
    call(HOLDER_QUEUE, K(103), qe, 1), call(HOLDER_QUEUE, K(104), qf, 0);   /* (MessageQueueWaitType: 1 not empty, 0 not full) */
    ((Fake *)GP(tm))->due = (int64_t)1 << 60;   /* (a timer not yet due: the scan reads its deadline too) */
    ((Fake *)GP(qf))->qlen = ((Fake *)GP(qf))->qcap = 1;
    for (uint64_t h = K(100); h <= K(104); h += 64) call(LINK, W, h);
    for (int ac = 0; ac < 2; ac++) {
        Fake *e = (Fake *)GP(ev);
        e->signaled = 0, e->autoclear = ac;
        if (wait_any(W, 0)) { puts("FAIL: TryWaitAny found a holder ready when none was"); bad = 1; }
        if (wait_any(W, 5000000)) { puts("FAIL: a timed WaitAny found a holder ready when none was"); bad = 1; }
        static int sleeps;
        sleeps = 0;
        on_sleep = [] { if (++sleeps == 3) ((Fake *)GP(K(110)))->signaled = 1; };
        if (wait_any(W, -1) != K(100) || sleeps < 3) { puts("FAIL: an untimed WaitAny did not return the event set while it slept"); bad = 1; }
        on_sleep = nullptr;
        e->signaled = 1;
        if (wait_any(W, 0) != K(100)) { puts("FAIL: TryWaitAny missed the set event's holder"); bad = 1; }
        if (e->signaled != !ac) { puts("FAIL: an auto-clear event not cleared by TryWaitAny"); bad = 1; }
    }
    ((Fake *)GP(ev))->signaled = 0;
    ((Fake *)GP(se))->sema = 1;
    if (wait_any(W, 0) != K(102)) { puts("FAIL: TryWaitAny missed the available semaphore's holder"); bad = 1; }
    if (blocking_waits) { printf("FAIL: WaitAny's scan made %d event waits that are not tries\n", blocking_waits); bad = 1; }
    if (lock_depth) { puts("FAIL: a lock left held"); bad = 1; }
    call(UNLINKALL, W);
    puts(bad ? "FAILED" : "ok");
    return bad;
}
