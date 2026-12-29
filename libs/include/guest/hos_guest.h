#pragma once
/* C's way to the guest (libs/src/guest): its memory, its threads and the host's calls of its functions. C++ takes the
   guest_*.h headers beside this one, but for the calls' registers, which are declared here for both. */
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
namespace guest { class Thread; }
typedef guest::Thread HosThread;
extern "C" {
#else
typedef struct HosThread HosThread;
#endif

struct GuestContext;

/* ---- a guest function, as the lifter makes every one (ounce/lift/src/emit.rs) and as the host defines the ones it
   replaces: AAPCS64's argument registers by value, in host registers: SP, x30 (the address the call returns to), x0-x8,
   v0-v7. A caller may leave out the last of the x and of the v that the callee does not have (guest::Enter). Its result is x0, x1 and v0-v3; one defined here returns the first of them that it has: a uint64_t (x0), a
   guest::WordPair (x0, x1) or a hos_v (v0). Every other register is undefined for it (x9-x18, the flags), or the
   caller's and never seen (x19-x29, v8-v15) */
typedef uint64_t hos_v __attribute__((vector_size(16)));
#define HOS_GUEST_CC __attribute__((preserve_none))
#define HOS_UNUSED_ __attribute__((unused))
#define HOS_GUEST_PARAMS                                                                                              \
    HOS_UNUSED_ uint64_t sp, HOS_UNUSED_ uint64_t lr, HOS_UNUSED_ uint64_t x0, HOS_UNUSED_ uint64_t x1, HOS_UNUSED_ uint64_t x2,                         \
        HOS_UNUSED_ uint64_t x3, HOS_UNUSED_ uint64_t x4, HOS_UNUSED_ uint64_t x5,                     \
        HOS_UNUSED_ uint64_t x6, HOS_UNUSED_ uint64_t x7, HOS_UNUSED_ uint64_t x8,                     \
        HOS_UNUSED_ hos_v v0,                                                                         \
        HOS_UNUSED_ hos_v v1, HOS_UNUSED_ hos_v v2, HOS_UNUSED_ hos_v v3, HOS_UNUSED_ hos_v v4,   \
        HOS_UNUSED_ hos_v v5, HOS_UNUSED_ hos_v v6, HOS_UNUSED_ hos_v v7
#define HOS_GUEST_ARGS sp, lr, x0, x1, x2, x3, x4, x5, x6, x7, x8, v0, v1, v2, v3, v4, v5, v6, v7

/* Where the guest's code last called the host on this thread: SP and x30 there (0: it has not), the top of the stack's part
   that SP is on, and the call of the host's that this part runs below. The host's next call of the guest runs below SP, so every
   way from lifted code into host code that may make one writes it: guest::NoteCall, hos_call_note */
typedef struct HosCallSite { uint64_t sp, lr, top; const struct HosCallSite *outer; } HosCallSite;
#ifdef __cplusplus
extern constinit thread_local HosCallSite hos_call_site __attribute__((tls_model("initial-exec")));
#else
extern _Thread_local HosCallSite hos_call_site __attribute__((tls_model("initial-exec")));
#endif

/* ---- calls of the game's functions: a call of a HOS_GUEST_CC pointer, whose type has the one result that the caller reads
   (as above), with hos_call_begin's SP and LR 0. The bodies of the GUEST_CALL declarations
   (guest_BoundaryCode.h, docs/boundary.md) make them */
typedef struct HosCall { HosCallSite outer; } HosCall;
/* from anywhere on a guest thread, before the call of code (a host function pointer; anything else stops the game, who
   naming the call): the SP for it, below the guest's frames, with stack_size bytes (a multiple of 16) for its stack arguments
   there. hos_call_end after it */
uint64_t hos_call_begin(HosCall *call, const char *who, uint64_t code, uint32_t stack_size);
void hos_call_end(const HosCall *call);
/* the lifted code before a PATCH_AT's function: its SP, and the address after the instruction */
void hos_call_note(uint64_t sp, uint64_t lr);

/* The issuers of a display-list capture (debug.dlist, docs/dlist.md): while one records (hos_issuer_armed), each patch's
   entry (GUEST_REPLACE, GUEST_HOOK, GUEST_WRAP: guest_BoundaryCode.h Issued) pushes its label on the thread's stack
   and pops it as it returns. Off, an entry reads one global and pushes nothing. hos_issuer_pop takes the depth its push
   returned (a longjmp past a pop is mended by the next one out) */
extern volatile int32_t hos_issuer_armed;
int hos_issuer_push(const char *label);
void hos_issuer_pop(int depth);

/* ---- memory (guest_Memory.h) */
uint64_t hos_sys_alloc(uint64_t size, uint64_t align);     /* zeroed, from the system region, never freed */
void hos_mem_discard(uint64_t addr, uint64_t size);        /* its whole pages read as zero again */
int hos_mapped_range(const void *p, size_t n);             /* [p, p + n) is the guest's */
uint64_t hos_mem_resident(void);
int hos_mem_ranges(uint64_t (*out)[3], int cap);           /* {base, size, guest::MemoryKind} each: how many there are */

/* ---- threads (guest_Thread.h) */
HosThread *hos_self(void);                                 /* NULL on a host thread */
struct GuestContext *hos_ctx(void);                        /* the state of the running thread or fiber; NULL there too */
const char *hos_thread_name(const HosThread *t);

/* ---- time (guest_Clock.h) */
#define HOS_TICK_HZ 31250000ULL
uint64_t hos_ticks(void);
void hos_sleep_logged(int64_t ns, uint64_t lr);   /* a sleep of the game's */
int64_t hos_now_ns(void);

#ifdef __cplusplus
}
#endif
