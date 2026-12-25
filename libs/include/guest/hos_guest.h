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

/* ---- calls of the game's functions. The typed stubs of runtime/patch.h (GUEST_FN, GUEST_FN_PTR) and the bodies of the
   GUEST_CALL declarations (guest_BoundaryCode.h, docs/boundary.md) make them */

/* (the context's registers as a patch's entry reads and writes them (guest_BoundaryCode.h PatchEntry): x0-x31 from
   HOS_CTX_X, eight bytes each; v0-v31 from HOS_CTX_V, sixteen each. guest_Call.cpp asserts them against a64.h) */
#define HOS_CTX_X 0
#define HOS_CTX_V 0x110
/* (the whole context's size: a twin run puts it back as it was between the game's body and libs' port, docs/twin.md) */
#define HOS_CTX_SIZE 0x358
/* (the registers the caller sets (xs, vs: x0-x8, v0-v7 by bit), and the callee's x0, v0-v3 and x1) */
typedef struct HosGuestArgs { uint64_t x[9]; uint64_t v[8][2]; uint32_t xs, vs; } HosGuestArgs;
typedef struct HosGuestRet { uint64_t x0; uint64_t v[4][2]; uint64_t x1; } HosGuestRet;

/* runs the function fn (a host function pointer; anything else stops the game) on the thread's context with the
   registers of a, SP a stack of the call's own (own_sp: sp), LR 0; every register as it was afterwards; r the callee's
   results. From anywhere on a guest thread; who names the stub in its stop */
void hos_guest_fn(const char *who, int own_sp, uint64_t sp, uint64_t fn, const HosGuestArgs *a, HosGuestRet *r);
/* the same on a stack of the call's own, with stack_size bytes of stack arguments (a multiple of 16) at its SP */
void hos_guest_call(const char *who, uint64_t fn, const HosGuestArgs *a, const void *stack, uint32_t stack_size, HosGuestRet *r);
/* the call stacks the thread keeps for its next calls ({base, bytes below the first frame} each, up to cap): a twin run
   leaves out what a guest call writes there */
int hos_call_stacks(uint64_t (*out)[2], int cap);

/* The issuers of a display-list capture (debug.dlist, docs/dlist.md): while one records (hos_issuer_armed), each patch's
   entry (GUEST_REPLACE, GUEST_HOOK, GUEST_WRAP: guest_BoundaryCode.h Issued) pushes its label on the thread's stack
   and pops it as it returns. Off, an entry reads one global and pushes nothing. hos_issuer_pop takes the depth its push
   returned (a longjmp past a pop is mended by the next one out) */
extern volatile int32_t hos_issuer_armed;
int hos_issuer_push(const char *label);
void hos_issuer_pop(int depth);
/* the thread's issuer now: the labels innermost first (up to cap), the guest's
   frame chain (x30, then up the x29 chain, up to nframes); returns the stack's depth */
int hos_issuer_get(const char **labels, int cap, uint64_t *frames, int *nframes);

/* ---- memory (guest_Memory.h) */
uint64_t hos_sys_alloc(uint64_t size, uint64_t align);     /* zeroed, from the system region, never freed */
uint64_t hos_region_alloc(uint64_t size, uint64_t align);  /* a mapping of its own */
void hos_mem_init(uint64_t image_end);
void hos_mem_discard(uint64_t addr, uint64_t size);        /* its whole pages read as zero again */
int hos_mapped_range(const void *p, size_t n);             /* [p, p + n) is the guest's */
uint64_t hos_mem_resident(void);
int hos_mem_ranges(uint64_t (*out)[3], int cap);           /* {base, size, guest::MemoryKind} each: how many there are */
uint64_t hos_mem_total(void);                              /* what the game is told it has */
void hos_mem_add_total(uint64_t size);
uint64_t hos_program_size(void);
void hos_heap_range(uint64_t *base, uint64_t *size);       /* nn::os::SetMemoryHeapSize's */

/* ---- threads (guest_Thread.h) */
HosThread *hos_self(void);                                 /* NULL on a host thread */
struct GuestContext *hos_ctx(void);                        /* the registers of the running thread or fiber; NULL there too */
uint64_t hos_thread_id(const HosThread *t);
const char *hos_thread_name(const HosThread *t);
uint32_t hos_thread_handle(const HosThread *t);
struct GuestContext *hos_boot_main_thread(uint64_t stack_size);   /* the calling host thread becomes the guest's main thread */
void hos_thread_adopt_guest(HosThread *t);                 /* after nnosInitialize: the SDK's own ThreadType is its object */
int hos_current_core(uint64_t lr);                         /* GetCurrentCoreNumber for the running thread, asked at lr */
void hos_thread_fp_log(long long present);                 /* log.fp: FPCR and MXCSR of the calling thread */
void hos_backtrace(void);                                  /* the calling thread's guest frame chain, on stderr */

/* ---- time (guest_Clock.h) */
#define HOS_TICK_HZ 31250000ULL
uint64_t hos_ticks(void);
uint64_t hos_tick_read(uint64_t lr);              /* the same, read by the game at lr (log.tick) */
void hos_sleep_logged(int64_t ns, uint64_t lr);   /* a sleep of the game's (log.sleep) */
void hos_sleep_ns(int64_t ns);
int64_t hos_now_ns(void);

/* ---- boot (runtime/hos_main.c) */
void hos_relocate_image(void);   /* guest_CodePointers.h */

#ifdef __cplusplus
}
#endif
