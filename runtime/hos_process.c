/* The process around the guest: the 64-bit guest window's commit (a range check: the window is mapped
   whole), crash reports with the guest's state, the guest backtrace, stats_after, the Switch 2's counter
   (CNTPCT_EL0), and functions that do nothing here (memory checkpoints, GPU submissions, a frame-step input filter). */
#include "hos.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "os.h"

/* ---- the guest window ---------------------------------------------------------------------------------------
   The window is reserved whole (hos_main.c): what the runtime hands out (image, system region, heap, address regions:
   hos_commit) is made usable before the game touches it (os_guest_commit: nothing on Linux, whose pages are made at
   the first touch; committed on Windows). */
void hos_commit(uint64_t addr, uint64_t size) {
    if (!size) return;
    if (hos_mem_commit(addr, size) < 0)
        hos_fatal(NULL, "mem: %#llx bytes at %#llx cannot be committed (the system's commit limit: RAM and "
                  "page file)", (unsigned long long)size, (unsigned long long)addr);
}

/* The guest's part of the crash report (libs/src/host/host_Crash.cpp, which asks for it: ounce_HostStart.cpp): the state of
   the thread, as of its last call out of lifted code, with its frame chain from x29. */
static uint64_t peek_guest(uint64_t a) {
    if (!hos_mapped_range((const void *)(uintptr_t)a, 8)) return 0;
    return G64(a);
}

/* the crash is at an address in no module */
void hos_crash_explain(uintptr_t pc) {
    if ((uint64_t)pc >> 32 == 0)   /* (the lifted BLR / BR call a code pointer as it is: no host function) */
        hos_log("CRASH: the host jumped to %#llx, a code pointer that is no host function (a guest address: a code "
                "pointer the lift did not translate where it was made); the guest lr below is the call's return",
                (unsigned long long)pc);
}
void hos_crash_thread(void) {
    HosThread *self = hos_self();
    Ctx *c = hos_ctx();
    if (!c) hos_log("CRASH: thread %s, no guest state (a host thread)", self ? hos_thread_name(self) : "host");
    if (c) {
        hos_log("CRASH: thread %s, sp %#llx", hos_thread_name(self), (unsigned long long)c->x[31]);
        for (int i = 0; i < 31; i += 4)
            hos_log("CRASH:   x%-2d %016llx  x%-2d %016llx  x%-2d %016llx  x%-2d %016llx", i,
                    (unsigned long long)c->x[i], i + 1, (unsigned long long)c->x[i + 1], i + 2,
                    (unsigned long long)c->x[i + 2], i + 3, i + 3 < 31 ? (unsigned long long)c->x[i + 3] : 0ULL);
        for (int i = 0; i < 31; i++)   /* (a code pointer is a host function pointer: its guest function) */
            if (c->x[i] >> 32 && a64_guest_of(c->x[i]) != c->x[i])
                hos_log("CRASH:   x%d is the code pointer of f_%08llx", i, (unsigned long long)a64_guest_of(c->x[i]));
        char bt[1024];
        int n = snprintf(bt, sizeof bt, "CRASH: guest backtrace: lr %#llx", (unsigned long long)c->x[30]);
        uint64_t fp = c->x[29];
        for (int i = 0; i < 40 && fp && !(fp & 15) && n < (int)sizeof bt - 24; i++) {
            const uint64_t lr = peek_guest(fp + 8), next = peek_guest(fp);
            n += snprintf(bt + n, sizeof bt - n, " %#llx", (unsigned long long)lr);
            if (next <= fp) break;
            fp = next;
        }
        hos_log("%s", bt);
        /* the memory x0, x1 and x19 point to (the object a crash is usually about) */
        static const int dumped[] = {0, 1, 19};
        for (int k = 0; k < 3; k++) {
            const int r = dumped[k];
            const uint64_t base = c->x[r];
            if (base < 0x100000 || !peek_guest(base) && !peek_guest(base + 8) && !peek_guest(base + 0x100)) continue;
            for (int row = 0; row < 0x120; row += 32)
                hos_log("CRASH: [x%d+%#05x] %016llx %016llx %016llx %016llx", r, row,
                        (unsigned long long)peek_guest(base + row), (unsigned long long)peek_guest(base + row + 8),
                        (unsigned long long)peek_guest(base + row + 16), (unsigned long long)peek_guest(base + row + 24));
        }
    }
}

/* debug.crash=<kind>@<present>: a crash on purpose at that present, on the presenting thread (a game thread), for
   checking the crash report and ounce's verdict: segv (a write to an unmapped address), abort (abort() with nothing
   said), fatal (hos_fatal), threads (four threads fault at once: one report) */
static volatile int32_t crash_go;
static void crash_thread(void *p) {
    (void)p;
    while (!__atomic_load_n(&crash_go, __ATOMIC_ACQUIRE)) os_yield();
    *(volatile int *)(uintptr_t)24 = 1;
}
void hos_debug_crash(int64_t present) {
    static int64_t at = -1;
    static char kind[16];
    if (at == -1) {
        const char *s = setting_str(SET_DBG_CRASH);
        at = -2;
        if (s && *s && sscanf(s, "%15[a-z]@%lld", kind, (long long *)&at) != 2) at = -2;
        if (s && *s && at < 0) hos_log("debug.crash: %s is not <segv|abort|fatal|threads>@<present>", s);
    }
    if (present != at) return;
    hos_log("debug.crash: %s at present %lld, on purpose", kind, (long long)present);
    hos_log_flush();
    if (!strcmp(kind, "abort")) abort();
    if (!strcmp(kind, "fatal")) hos_fatal(NULL, "debug.crash: a fatal error on purpose");
    if (!strcmp(kind, "threads")) {
        for (int i = 0; i < 3; i++) os_thread_release(os_thread_start(crash_thread, NULL, 0, "debug.crash"));
        os_sleep_ns(50000000);
        __atomic_store_n(&crash_go, 1, __ATOMIC_RELEASE);
    }
    *(volatile int *)(uintptr_t)16 = 1;
}

/* (for hos_fatal) the current thread's guest frame chain from x29 */
void hos_backtrace(void) {
    Ctx *c = hos_ctx();
    if (!c) return;
    char bt[1024];
    int n = snprintf(bt, sizeof bt, "guest backtrace: lr %#llx", (unsigned long long)c->x[30]);
    uint64_t fp = c->x[29];
    for (int i = 0; i < 40 && fp && !(fp & 15) && n < (int)sizeof bt - 24; i++) {
        const uint64_t lr = peek_guest(fp + 8), next = peek_guest(fp);
        n += snprintf(bt + n, sizeof bt - n, " %#llx", (unsigned long long)lr);
        if (next <= fp) break;
        fp = next;
    }
    fprintf(stderr, "[hos] %s\n", bt);
    fflush(stderr);
}

/* stats_after=<seconds> (with hostcall.stats): the host call counts and the last calls at that time, for
   runs that are stopped rather than exit (what a quiet game is doing) */
static void stats_after(void *p) {
    os_sleep_ns((int64_t)((uint32_t)(uintptr_t)p * 1000) * 1000000);
    hos_log("stats: after %u s", (unsigned)(uintptr_t)p);
    void hos_thread_dump(void);
    hos_thread_dump();
    hos_log_flush();
    hos_hostcall_stats();
}

void hos_commit_init(void) {
    hos_crash_install();
    const int after = (int)setting_int(SET_STATS_AFTER);
    if (after > 0) os_thread_release(os_thread_start(stats_after, (void *)(uintptr_t)after, 0, "stats after"));
}

/* ---- stand-ins --------------------------------------------------------------------------------------------- */
void hos_mem_checkpoint(const char *what) { (void)what; }        /* (a profiler's memory timeline) */
uint64_t hos_frame_step_buttons(uint64_t buttons) { return buttons; }   /* (nn_vi.c) */
/* (runtime) hos_sdl_pads, hos_sdl_rumble: libs/src/host/media/pad_sdl.c (from TOTKPort) */

/* nvdrv.c's GPU: there is none (the NVN calls go to nvn_native.c), so a submission is only counted. */
int hos_gpu_async(void) { return 0; }
void hos_gpu_submit(int channel_fd, const uint64_t *entries, uint32_t n) {
    static volatile int32_t seen;
    if (os_atomic_inc(&seen) <= 4) hos_log("gpu: submit of %u entries on channel %d (no GPU yet)", n, channel_fd);
    (void)entries;
}
void hos_gpu_queue_submit(int channel_fd, const uint64_t *entries, uint32_t n, int incr_id) {
    (void)incr_id;
    hos_gpu_submit(channel_fd, entries, n);
}

/* CNTPCT_EL0 at the Switch 2's 31.25 MHz (a64_rt.c's default counts the Switch 1's 19.2 MHz). The SDK checks
   nn::os::GetSystemTickFrequency against 31250000 at init and aborts otherwise. */
uint64_t a64_cntpct_host(void) {
    static int64_t base;
    static uint64_t mult;
    if (!__atomic_load_n(&mult, __ATOMIC_ACQUIRE)) {
        base = os_now_ns();
        __atomic_store_n(&mult, (HOS_TICK_HZ << 32) / 1000000000ULL, __ATOMIC_RELEASE);
    }
    return (uint64_t)(((unsigned __int128)(uint64_t)(os_now_ns() - base) * mult) >> 32);
}

void hos_host_thread_register_self(const char *name) {   /* (the thread's name) */
    os_thread_set_name(os_thread_current(), name);
}