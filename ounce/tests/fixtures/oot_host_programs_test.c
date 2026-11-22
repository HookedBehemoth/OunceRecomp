#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "graphics_host_api.h"

static uint8_t guest[0x1000];
#define GP(a) ((guest) + (uint64_t)(a))
#define G64(a) (*(const uint64_t *)GP(a))
static int hos_guest_range(uint64_t a, uint64_t n) { return a <= sizeof guest && n <= sizeof guest - a; }
static void hos_fatal(void *ctx, const char *fmt, ...) { (void)ctx; (void)fmt; abort(); }
typedef int os_mutex;
#define OS_MUTEX_INIT 0
static void os_mutex_lock(os_mutex *m) { assert(!*m); *m = 1; }
static void os_mutex_unlock(os_mutex *m) { assert(*m); *m = 0; }

static uint64_t made, released, live;
static HostGfxProgramDesc last;
static HostGfxHandle host_gfx_program_create(const HostGfxProgramDesc *d) {
    last = *d;
    live++;
    return (HostGfxHandle){++made};
}
static void host_gfx_program_release(HostGfxHandle h) {
    assert(h.value && h.value <= made && live);
    live--;
    released++;
}

@PROGRAMS@

static void put64(uint64_t a, uint64_t v) { memcpy(guest + a, &v, 8); }

int main(void) {
    /* two stages, {code, control} each */
    const uint64_t data = 0x100;
    put64(data, 0xc0de0);
    put64(data + 8, 0x200);
    put64(data + 16, 0xc0de1);
    put64(data + 24, 0x300);
    oot_program_set(0x5000, 2, data, 16);
    assert(made == 1 && last.stage_count == 2 && last.stages[1].code_source == 0xc0de1 && last.stages[1].control_source == 0x300);
    assert(oot_program_handle(0x5000) == 1 && !oot_program_handle(0x6000));
    /* set up again: the old host program goes */
    oot_program_set(0x5000, 1, data, 16);
    assert(made == 2 && released == 1 && oot_program_handle(0x5000) == 2);
    oot_program_forget(0x5000);
    assert(released == 2 && !oot_program_handle(0x5000) && live == 0 && oot_program_count == 0);
    /* NVNshaderDataExt entries are 0x18 bytes */
    put64(data + 0x18, 0xc0de2);
    put64(data + 0x20, 0x400);
    oot_program_set(0x5000, 2, data, 0x18);
    assert(last.stage_count == 2 && last.stages[1].code_source == 0xc0de2 && last.stages[1].control_source == 0x400);
    oot_program_forget(0x5000);
    /* a stage without code makes nothing */
    put64(data, 0);
    oot_program_set(0x5000, 1, data, 16);
    assert(made == 3 && !oot_program_handle(0x5000));
    put64(data, 0xc0de0);

    /* many objects colliding on the probe: erasing from the middle keeps the rest reachable */
    enum { N = 3000 };
    uint64_t handles[N];
    for (uint64_t i = 0; i < N; i++) {
        oot_program_set(0x10000 + i * 0x100000, 1, data, 16);
        handles[i] = made;
    }
    for (uint64_t i = 0; i < N; i += 3) oot_program_forget(0x10000 + i * 0x100000);
    for (uint64_t i = 0; i < N; i++)
        assert(oot_program_handle(0x10000 + i * 0x100000) == (i % 3 ? handles[i] : 0));
    for (uint64_t i = 0; i < N; i++) oot_program_forget(0x10000 + i * 0x100000);
    assert(live == 0 && oot_program_count == 0);
    for (uint32_t k = 0; k < OOT_PROGRAMS; k++) assert(!oot_programs[k].object);
    (void)n_programs_made;
    return 0;
}
