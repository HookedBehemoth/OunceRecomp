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

int (*hos_proc_hook)(HosProc *p, Ctx *c);
int hos_proc_counted(HosProc *p, Ctx *c) {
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
    return hos_proc_hook && hos_proc_hook(p, c);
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

/* The stacks the typed guest calls run on. The lifted code keeps its SP as an SSA value, so a host function cannot know
   where the running guest frames end: each call gets a stack of its own, and a call nested below it another. A call may
   come back on another host thread (a fiber switch): the stack goes to that thread's free ones */
#define CALL_STACK_SIZE 0x100000
#define CALL_STACK_ROOM 0x400   /* (above the first frame: hr.spine_check copies 0x300 bytes from an object in it) */
#define CALL_STACKS_KEPT 64
static _Thread_local struct { uint64_t top[CALL_STACKS_KEPT]; int n; } call_stacks;
__attribute__((noinline)) static uint64_t call_stack_take(void) {
    if (call_stacks.n) return call_stacks.top[--call_stacks.n];
    return hos_region_alloc(CALL_STACK_SIZE, 0x1000) + CALL_STACK_SIZE - CALL_STACK_ROOM;
}
/* (the call stacks this thread keeps for its next calls, each as {base, bytes below its first frame}: a twin run
   (hrhost/twin.cpp) leaves out what a guest call writes there) */
int hos_call_stacks(uint64_t (*out)[2], int cap) {
    int n = 0;
    for (int i = 0; i < call_stacks.n && n < cap; i++, n++)
        out[n][0] = call_stacks.top[i] + CALL_STACK_ROOM - CALL_STACK_SIZE, out[n][1] = CALL_STACK_SIZE - CALL_STACK_ROOM;
    return n;
}
__attribute__((noinline)) static void call_stack_give(uint64_t top) {
    if (call_stacks.n < CALL_STACKS_KEPT) call_stacks.top[call_stacks.n++] = top;
    else hos_region_free(top + CALL_STACK_ROOM - CALL_STACK_SIZE);
}

/* A typed guest call (GUEST_FN, GUEST_FN_PTR, GUEST_VTABLE; runtime/patch.h), from anywhere on a guest thread: on the
   thread's context, transparent to the lifted caller: the registers the stub set and the others as they were, SP a stack
   of the call's own (or the stub's) and LR 0; afterwards every register (x0-x30, SP, NZCV, V0-V31) as it was, so the
   lifted code keeps its values as SSA values across it */
static void guest_run(const char *who, int own_sp, uint64_t sp, uint64_t fn, const HosGuestArgs *a, const void *args,
                      uint32_t args_size, HosGuestRet *r) {
    Ctx *c = hos_ctx();
    if (!c) hos_fatal(NULL, "%s: a guest call on a host thread (it has no guest context)", who);
    uint64_t x[32], v[32][2];
    uint8_t f[4] = {c->n, c->z, c->c, c->v};
    memcpy(x, c->x, sizeof x);
    memcpy(v, c->vreg, sizeof v);
    for (int i = 0; i < 9; i++)
        if (a->xs >> i & 1) c->x[i] = a->x[i];
    for (int i = 0; i < 8; i++)
        if (a->vs >> i & 1) memcpy(c->vreg[i], a->v[i], 16);
    const uint64_t stack = own_sp ? 0 : call_stack_take();
    c->x[31] = own_sp ? sp : stack, c->x[30] = 0;
    /* (the stack arguments at the callee's SP, below the stack's room: AAPCS64's NSAA counts up from SP) */
    if (args_size) {
        c->x[31] -= args_size;
        memcpy((void *)(uintptr_t)c->x[31], args, args_size);
    }
    /* (every code pointer is a host function: one below 4 GB is a guest address, never handed to the game) */
    if (!(fn >> 32)) hos_fatal(c, "%s: %#llx is no host function", who, (unsigned long long)fn);
    ((A64Fn)(uintptr_t)fn)(c);
    if (stack) call_stack_give(stack);
    r->x0 = c->x[0];
    r->x1 = c->x[1];
    memcpy(r->v, c->vreg, sizeof r->v);
    memcpy(c->x, x, sizeof x);
    memcpy(c->vreg, v, sizeof v);
    c->n = f[0], c->z = f[1], c->c = f[2], c->v = f[3];
}

void hos_guest_fn(const char *who, int own_sp, uint64_t sp, uint64_t fn, const HosGuestArgs *a, HosGuestRet *r) {
    guest_run(who, own_sp, sp, fn, a, NULL, 0, r);
}

/* A call of a GUEST_CALL declaration (hrhost/guest_call.h): stack_size bytes of stack arguments, a multiple of 16 */
/* (the registers a patch's entry in hrhost reads and writes, hos_guest.h) */
_Static_assert(offsetof(Ctx, x) == HOS_CTX_X && offsetof(Ctx, vreg) == HOS_CTX_V, "hos_guest.h: HOS_CTX_X / HOS_CTX_V");
_Static_assert(sizeof(Ctx) == HOS_CTX_SIZE, "hos_guest.h: HOS_CTX_SIZE");
void hos_guest_call(const char *who, uint64_t fn, const HosGuestArgs *a, const void *stack, uint32_t stack_size, HosGuestRet *r) {
    if (stack_size & 15 || stack_size > CALL_STACK_SIZE / 2) hos_fatal(hos_ctx(), "%s: %u bytes of stack arguments", who, stack_size);
    guest_run(who, 0, 0, fn, a, stack, stack_size, r);
}

/* debug.dlist's issuers (hos_guest.h): the patches' labels on this thread, innermost last */
volatile int32_t hos_issuer_armed;
#define ISSUERS_MAX 32
static _Thread_local struct { const char *label[ISSUERS_MAX]; int n, libs; } issuers;
int hos_issuer_push(const char *label) {
    const int d = issuers.n;
    if (d < ISSUERS_MAX) issuers.label[d] = label;
    issuers.n = d + 1;
    return d;
}
void hos_issuer_pop(int depth) { issuers.n = depth; }
void hos_issuer_libs(int delta) { issuers.libs += delta; }
int nvn_guest_frames(uint64_t *out, int n);   /* nvn_native.c */
int hos_issuer_get(int *libs, const char **labels, int cap, uint64_t *frames, int *nframes) {
    *libs = issuers.libs > 0;
    const int n = issuers.n < ISSUERS_MAX ? issuers.n : ISSUERS_MAX;
    for (int i = 0; i < cap; i++) labels[i] = i < n ? issuers.label[n - 1 - i] : NULL;
    *nframes = *nframes > 0 ? nvn_guest_frames(frames, *nframes) : 0;
    return issuers.n;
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
