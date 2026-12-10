/* Game-free check of the direct host command-handle table (libs/src/ounce/ounce_NvnHandles.cpp):
   - publish returns unique generation-tagged handles; lookup returns the exact list and hw_bytes;
   - release_range retires only handles whose control memory falls in [lo, hi) and invokes on_release once per handle;
   - retired handles immediately fail lookup, even after slot reuse (generation bump prevents ABA);
   - finalize retires an individual handle (both with and without control-memory filing) and ignores double-finalize. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include <sched.h>

#include "nvn_handles.h"
#include "os.h"

/* (the table's calls into the platform layer and the runtime: its spin lock's back-off, one thread here, so never reached;
   its fatal errors, none here) */
void os_yield(void) { sched_yield(); }
void hos_fatal(struct GuestContext *c, const char *fmt, ...) {
    (void)c;
    fprintf(stderr, "hos_fatal: %s\n", fmt);
    abort();
}

static int g_released;
static uintptr_t g_released_sum;
static void on_release(void *list) {
    g_released++;
    g_released_sum += (uintptr_t)list;
}

int main(void) {
    uint64_t h1 = nvn_handle_publish((void *)0x1001, 128, 0x20000);
    uint64_t h2 = nvn_handle_publish((void *)0x1002, 256, 0x20040);
    uint64_t h3 = nvn_handle_publish((void *)0x1003, 512, 0x40000);
    uint64_t h4 = nvn_handle_publish((void *)0x1004, 64, ~0ull);
    assert(h1 && h2 && h3 && h4);

    uint64_t hw = 0;
    assert(nvn_handle_lookup(h1, &hw) == (void *)0x1001 && hw == 128);
    assert(nvn_handle_lookup(h2, &hw) == (void *)0x1002 && hw == 256);
    assert(nvn_handle_lookup(h3, &hw) == (void *)0x1003 && hw == 512);
    assert(nvn_handle_lookup(h4, &hw) == (void *)0x1004 && hw == 64);

    /* Recycle control memory [0x20000, 0x30000): h1 and h2 retired, h3 and h4 untouched */
    nvn_handle_release_range(0x20000, 0x30000, on_release);
    assert(g_released == 2);
    assert(g_released_sum == 0x1001 + 0x1002);
    assert(nvn_handle_lookup(h1, NULL) == NULL);
    assert(nvn_handle_lookup(h2, NULL) == NULL);
    assert(nvn_handle_lookup(h3, NULL) == (void *)0x1003);
    assert(nvn_handle_lookup(h4, NULL) == (void *)0x1004);

    /* Re-publish reuses retired slot id with bumped generation: old h1/h2 still invalid */
    uint64_t h5 = nvn_handle_publish((void *)0x1005, 96, 0x20000);
    assert((uint32_t)h5 == (uint32_t)h2 || (uint32_t)h5 == (uint32_t)h1);
    assert(h5 != h1 && h5 != h2);
    assert(nvn_handle_lookup(h1, NULL) == NULL);
    assert(nvn_handle_lookup(h2, NULL) == NULL);
    assert(nvn_handle_lookup(h5, &hw) == (void *)0x1005 && hw == 96);

    /* Finalize individual handles (with ctl and without ctl) + double-finalize safety */
    nvn_handle_finalize(h3, on_release);
    nvn_handle_finalize(h3, on_release);
    nvn_handle_finalize(h4, on_release);
    nvn_handle_finalize(h4, on_release);
    assert(g_released == 4);
    assert(nvn_handle_lookup(h3, NULL) == NULL);
    assert(nvn_handle_lookup(h4, NULL) == NULL);

    nvn_handle_stats st;
    nvn_handle_get_stats(&st);
    assert(st.made == 5 && st.released == 4 && st.live == 1);

    nvn_handle_release_range(0x20000, 0x20100, on_release);
    nvn_handle_get_stats(&st);
    assert(st.live == 0 && st.released == 5);

    puts("PASS: nvn_handles direct lifetime, range release, generation safety, finalize");
    return 0;
}
