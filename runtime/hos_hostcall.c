/* The NVN procs' counting and tracing (hostcall.stats, tracing, hostcall.slow), and the lifted code's indirect calls of
   the null pointer.

   Every proc the game gets (nvnDeviceGetProcAddress, nvnBootstrapLoader, the SDK's exports through nvn2_dispatch) is a
   plain host function, called through its pointer as any code pointer (runtime/nvn_native.c). With counting on, the
   proc table hands out each proc's counted entry instead (NV, runtime/patch.h), which comes here first. */
#include "hos.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "os.h"

/* the procs counted so far (each once, in their first call's order) */
#define HOS_PROCS_MAX 4096
static HosProc *procs[HOS_PROCS_MAX];
static volatile int32_t nprocs;

/* The last procs called, for hostcall.stats: what a stalled thread was doing. */
#define RING 256
typedef struct { HosProc *proc; uint32_t thread; uint64_t x[4], lr; } Recent;
static Recent ring[RING];
static volatile int32_t ring_pos;

void hos_proc_counted(HosProc *p, Ctx *c) {
    if (!__atomic_load_n(&p->listed, __ATOMIC_ACQUIRE)) {
        int32_t was = 0;
        if (__atomic_compare_exchange_n(&p->listed, &was, 1, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            const int32_t i = os_atomic_inc(&nprocs) - 1;
            if (i < HOS_PROCS_MAX) procs[i] = p;
        }
    }
    Recent *r = &ring[(os_atomic_inc(&ring_pos) - 1) & (RING - 1)];
    r->proc = p;
    r->thread = os_tid();
    memcpy(r->x, c->x, sizeof r->x);
    r->lr = c->x[30];
    const int32_t n = os_atomic_inc(&p->calls);
    if (hos_trace && n <= 3) hos_log("hostcall %s(%#llx, %#llx, %#llx, %#llx)", p->name, (unsigned long long)c->x[0],
                                     (unsigned long long)c->x[1], (unsigned long long)c->x[2], (unsigned long long)c->x[3]);
}

/* (runtime) a BLR or BR of the null pointer (the lifted code's only test before an indirect call): a callback table entry
   zeroed at run time: OoT's UpdateTextBoxTextureThread reaches its text release trampoline with a null function pointer
   at the same cutscene point every session. 0 is never a real function; the call is skipped, and the tail call is a
   plain return. chrispository, PR 55. Any other code pointer is called as it is: one that is no host function faults
   there (runtime/hos_process.c names it) */
static void null_call(Ctx *c, uint64_t site, const char *what) {
    static volatile int32_t logged;
    if (os_atomic_inc(&logged) <= 8)
        hos_log("skipped an indirect %s to 0 at %#llx (lr %#llx, thread %s)", what, (unsigned long long)site,
                (unsigned long long)c->x[30], hos_thread_name(hos_self()));
}
void hos_null_call(Ctx *c, uint64_t site) { null_call(c, site, "call"); }
void hos_null_jump(Ctx *c, uint64_t site) { null_call(c, site, "jump"); }

/* An OS-facing import the host neither replaces (HLE) nor answers (PATCH_ANSWER, runtime/nn_answers.c): the generated stub
   (gen/a64_stubs.c, ounce/lift/src/gen.rs gen_stubs) stops the game here, naming the function; the caller is the lr. A
   direct call of the stub is lifted as a noreturn call (ounce/lift "stop") */
__attribute__((noreturn)) void hos_import_stop(Ctx *c, const char *sym, const char *name);
void hos_import_stop(Ctx *c, const char *sym, const char *name) {
    hos_fatal(c, "the game called %s (%s), which the host neither implements nor answers", name, sym);
    __builtin_unreachable();   /* (hos_fatal ends the process) */
}

/* Guest code from an At row or a replaced function (guest_call), transparent to the lifted caller: every register (x0-x30,
   SP, NZCV, V0-V31) as it was afterwards, so the lifted code keeps its values as SSA values across it (runtime/hos.h). */
static uint64_t call_restoring(Ctx *c, uint64_t sp, uint64_t fn, const uint64_t *a, int n) {
    uint64_t x[32], v[32][2];
    uint8_t f[4] = {c->n, c->z, c->c, c->v};
    memcpy(x, c->x, sizeof x);
    memcpy(v, c->vreg, sizeof v);
    memcpy(c->x, a, n * sizeof *a);
    c->x[31] = sp, c->x[30] = 0;
    a64_icall(c, fn);
    const uint64_t r = c->x[0];
    memcpy(c->x, x, sizeof x);
    memcpy(c->vreg, v, sizeof v);
    c->n = f[0], c->z = f[1], c->c = f[2], c->v = f[3];
    return r;
}
/* (the same for a guest function that returns floats: s0..s3, the low 32 bits of V0..V3 as the call left them, read before
   the restore, into s (n of them)) */
static void call_restoring_s(Ctx *c, uint64_t sp, uint64_t fn, const uint64_t *a, int n, float *s, int ns) {
    uint64_t x[32], v[32][2];
    uint8_t f[4] = {c->n, c->z, c->c, c->v};
    memcpy(x, c->x, sizeof x);
    memcpy(v, c->vreg, sizeof v);
    memcpy(c->x, a, n * sizeof *a);
    c->x[31] = sp, c->x[30] = 0;
    a64_icall(c, fn);
    for (int i = 0; i < ns; i++) memcpy(&s[i], &c->vreg[i], sizeof *s);
    memcpy(c->x, x, sizeof x);
    memcpy(c->vreg, v, sizeof v);
    c->n = f[0], c->z = f[1], c->c = f[2], c->v = f[3];
}
float guest_call_f(GuestCall *g, uint64_t sp, uint64_t fn, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4) {
    const uint64_t a[5] = {a0, a1, a2, a3, a4};
    float s = 0;
    call_restoring_s((Ctx *)g, sp, fn, a, 5, &s, 1);
    return s;
}
void guest_call_f4(GuestCall *g, uint64_t sp, uint64_t fn, uint64_t a0, uint64_t a1, uint64_t a2, float s[4]) {
    const uint64_t a[3] = {a0, a1, a2};
    call_restoring_s((Ctx *)g, sp, fn, a, 3, s, 4);
}
uint64_t guest_call(GuestCall *g, uint64_t sp, uint64_t fn, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4) {
    const uint64_t a[5] = {a0, a1, a2, a3, a4};
    return call_restoring((Ctx *)g, sp, fn, a, 5);
}

/* The patch that runs (runtime/patch.h: HosGuestScope), per thread. Not inline: a guest call in the body may switch
   fibers and resume on another thread, so each access computes the thread's own slot (hos_thread.c fiber_switch keeps
   each fiber's) */
static _Thread_local HosGuestScope scope;
__attribute__((noinline)) HosGuestSave hos_guest_enter(GuestCall *g, uint64_t sp) {
    const HosGuestSave s = {scope, 1};
    scope.g = g, scope.sp = sp;
    return s;
}
__attribute__((noinline)) void hos_guest_restore(HosGuestScope prev) { scope = prev; }
__attribute__((noinline)) HosGuestScope hos_guest_current(void) { return scope; }

/* A typed guest call (GUEST_FN, GUEST_FN_PTR, GUEST_VTABLE; runtime/patch.h): on the current patch's context, as
   call_restoring, with the registers the stub set and the others as they were */
void hos_guest_fn(const char *who, int own_sp, uint64_t sp, uint64_t fn, const HosGuestArgs *a, HosGuestRet *r) {
    const HosGuestScope s = hos_guest_current();
    if (!s.g)
        hos_fatal(NULL, "%s: a guest call with no current patch (only the body of a PATCH_AT or PATCH_FUNC that declares "
                        "guest(...) has one)", who);
    Ctx *c = (Ctx *)s.g;
    uint64_t x[32], v[32][2];
    uint8_t f[4] = {c->n, c->z, c->c, c->v};
    memcpy(x, c->x, sizeof x);
    memcpy(v, c->vreg, sizeof v);
    for (int i = 0; i < 9; i++)
        if (a->xs >> i & 1) c->x[i] = a->x[i];
    for (int i = 0; i < 8; i++)
        if (a->vs >> i & 1) memcpy(c->vreg[i], a->v[i], 16);
    c->x[31] = own_sp ? sp : s.sp, c->x[30] = 0;
    /* (every code pointer is a host function: one below 4 GB is a guest address, never handed to the game) */
    if (!(fn >> 32)) hos_fatal(c, "%s: %#llx is no host function", who, (unsigned long long)fn);
    ((A64Fn)(uintptr_t)fn)(c);
    r->x0 = c->x[0];
    memcpy(r->v, c->vreg, sizeof r->v);
    memcpy(c->x, x, sizeof x);
    memcpy(c->vreg, v, sizeof v);
    c->n = f[0], c->z = f[1], c->c = f[2], c->v = f[3];
}

/* hostcall.stats: at exit, how often each NVN proc ran (the NVN surface a game really uses), and the last ones */
void hos_hostcall_stats(void) {
    if (!setting_bool(SET_HOSTCALL_STATS)) return;
    const int32_t n = nprocs < HOS_PROCS_MAX ? nprocs : HOS_PROCS_MAX;
    fprintf(stderr, "[hos] NVN procs called:\n");
    for (int32_t i = 0; i < n; i++) fprintf(stderr, "  %10ld  %s\n", (long)procs[i]->calls, procs[i]->name);
    int32_t end = ring_pos, start = end > RING ? end - RING : 0;
    fprintf(stderr, "[hos] last %ld NVN calls (oldest first): thread, call(x0, x1, x2, x3) lr\n", (long)(end - start));
    for (int32_t k = start; k < end; k++) {
        Recent *r = &ring[k & (RING - 1)];
        fprintf(stderr, "  %6u %s(%#llx, %#llx, %#llx, %#llx) lr %#llx\n", r->thread, r->proc->name,
                (unsigned long long)r->x[0], (unsigned long long)r->x[1], (unsigned long long)r->x[2],
                (unsigned long long)r->x[3], (unsigned long long)r->lr);
    }
    fflush(stderr);
}
