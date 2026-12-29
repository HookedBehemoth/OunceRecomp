/* a64-kit guest model: what lifted AArch64 code and the host runtime see of a guest thread: its state
   (`GuestContext`; its registers are the lifted functions' values, arguments and results: ounce/lift/src/emit.rs), guest
   memory (`A64_PTR`, `recomp_load*` / `recomp_store*`) and the runtime's entry points (a64_rt.c). The lifter's copy is
   generated from this (ounce/lift/src/gen.rs) (the 64-bit guest window). */
#ifndef A64_H
#define A64_H
#include <stdint.h>
#include <stddef.h>
#include <string.h>

/* (the lifted code reads it at these offsets: ounce/lift/src/sem/int.rs CTX_*, checked in guest_Call.cpp) */
typedef struct GuestContext {
    uint64_t tpidr_el0;         /* the guest's own thread pointer (C++ TLS) */
    uint64_t tpidrro_el0;       /* Horizon's thread-local region, set by the OS layer */
    uint64_t fpcr, fpsr;
    /* Exclusive monitor (LDXR/STXR): the address, size and value LDXR saw. STXR compare-and-swaps against
       that value, so it works with real host threads (dynarmic's model). */
    uint64_t excl_addr, excl_lo, excl_hi;
    uint32_t excl_size;
    int excl_valid;
    void *thread;               /* the OS layer's thread object */
} GuestContext;
typedef GuestContext Ctx;

/* A64_NOESC on a context parameter: the function does not keep the pointer past the call */
#ifndef A64_NOESC
#if defined(__clang__)
#define A64_NOESC __attribute__((noescape))
#else
#define A64_NOESC
#endif
#endif

#if defined(_MSC_VER) && !defined(__clang__)
#define A64_INLINE static __forceinline
#else
#define A64_INLINE static inline __attribute__((always_inline))
#endif

/* Guest memory: the 4 GB guest window starts at a constant host address, so the base folds into every access
   instead of being reloaded from a global (with -fno-strict-aliasing any guest byte store could have changed
   that global). Natively the window is reserved at A64_HOST_BASE (hos_main.c); with A64_MEM_ZERO (web builds)
   guest address = wasm address, which needs -fno-delete-null-pointer-checks because guest address 0 is real. */
#ifdef A64_MEM_ZERO
#define A64_MEM ((uint8_t *)0)
#else
#ifndef A64_HOST_BASE
#define A64_HOST_BASE 0x100000000000ULL   /* 16 TB: far from anything Windows or glibc map by default */
#endif
#define A64_MEM ((uint8_t *)A64_HOST_BASE)
#endif
#define A64_PTR(a) (A64_MEM + (uint32_t)(a))

A64_INLINE uint64_t recomp_load8(GuestContext *c, uint64_t a) { (void)c; return *(const uint8_t *)A64_PTR(a); }
A64_INLINE uint64_t recomp_load16(GuestContext *c, uint64_t a) { uint16_t v; (void)c; memcpy(&v, A64_PTR(a), 2); return v; }
A64_INLINE uint64_t recomp_load32(GuestContext *c, uint64_t a) { uint32_t v; (void)c; memcpy(&v, A64_PTR(a), 4); return v; }
A64_INLINE uint64_t recomp_load64(GuestContext *c, uint64_t a) { uint64_t v; (void)c; memcpy(&v, A64_PTR(a), 8); return v; }
A64_INLINE void recomp_store8(GuestContext *c, uint64_t a, uint64_t v) { (void)c; *(uint8_t *)A64_PTR(a) = (uint8_t)v; }
A64_INLINE void recomp_store16(GuestContext *c, uint64_t a, uint64_t v) { uint16_t t = (uint16_t)v; (void)c; memcpy(A64_PTR(a), &t, 2); }
A64_INLINE void recomp_store32(GuestContext *c, uint64_t a, uint64_t v) { uint32_t t = (uint32_t)v; (void)c; memcpy(A64_PTR(a), &t, 4); }
A64_INLINE void recomp_store64(GuestContext *c, uint64_t a, uint64_t v) { (void)c; memcpy(A64_PTR(a), &v, 8); }
A64_INLINE void recomp_ldp32(GuestContext *c, uint64_t a, uint64_t *lo, uint64_t *hi) { *lo = recomp_load32(c, a); *hi = recomp_load32(c, a + 4); }
A64_INLINE void recomp_ldp64(GuestContext *c, uint64_t a, uint64_t *lo, uint64_t *hi) { *lo = recomp_load64(c, a); *hi = recomp_load64(c, a + 8); }
A64_INLINE void recomp_stp32(GuestContext *c, uint64_t a, uint64_t v0, uint64_t v1) { recomp_store32(c, a, v0); recomp_store32(c, a + 4, v1); }
A64_INLINE void recomp_stp64(GuestContext *c, uint64_t a, uint64_t v0, uint64_t v1) { recomp_store64(c, a, v0); recomp_store64(c, a + 8, v1); }

/* Everything is lifted at its final guest address, so the translator's module base is a constant 0. */
#define g_module_base ((uint64_t)0)

/* ---- the lifter's runtime (rt/a64_rt.c) ------------------------------------------------------------- */
Ctx *hos_ctx(void);                                          /* the running thread's or fiber's */
uint64_t a64_guest_of(uint64_t v);                            /* a code pointer's guest address, for logs */
void a64_trap(uint64_t pc, uint32_t insn);                    /* BRK, HLT, UDF and words that are not code */
/* (fork) the guest's FP mode on the host (host/hos_fp.c): MXCSR follows FPCR; lift 2's MRS/MSR FPCR/FPSR */
unsigned hos_fp_mxcsr(uint64_t fpcr);
void a64_fpcr_sync(Ctx *A64_NOESC c);                          /* MXCSR = c->fpcr */
/* (fork) the counter (a64_rt.c), also for host/hos_thread.c */
uint64_t recomp_cntpct(GuestContext *c);
uint64_t a64_fpcr_read(Ctx *A64_NOESC c);
void a64_fpcr_write(Ctx *A64_NOESC c, uint64_t v);
uint64_t a64_fpsr_read(Ctx *A64_NOESC c);
void a64_fpsr_write(Ctx *A64_NOESC c, uint64_t v);

#endif
