#pragma once
/* A call of a lifted game function from host code (runtime/hos_hostcall.c): the registers the caller sets and the
   callee's results. The typed stubs of runtime/patch.h (GUEST_FN, GUEST_FN_PTR, GUEST_VTABLE) and the bodies of the
   GUEST_CALL declarations (hrhost/guest_call.h, docs/boundary.md) make them. C and C++ */
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct GuestContext;
/* (the context's registers as a patch's entry reads and writes them (hrhost/guest_call.h PatchEntry): x0-x31 from
   HOS_CTX_X, eight bytes each; v0-v31 from HOS_CTX_V, sixteen each. hos_hostcall.c asserts them against a64.h) */
#define HOS_CTX_X 0
#define HOS_CTX_V 0x110
/* (the whole context's size: a twin run puts it back as it was between the game's body and libs' port, hrhost/twin.cpp) */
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
   leaves out what a guest call writes there (hrhost/twin.cpp) */
int hos_call_stacks(uint64_t (*out)[2], int cap);

/* The issuers of a display-list capture (debug.dlist, docs/dlist.md): while one records (hos_issuer_armed), each patch's
   entry (GUEST_REPLACE, GUEST_HOOK, GUEST_WRAP: hrhost/guest_call.h Issued) pushes its label on the thread's stack
   and pops it as it returns, and libs' NVN calls (games/oot/patches/frame_spine.c) say they are libs'. Off, an entry reads
   one global and pushes nothing. hos_issuer_pop takes the depth its push returned (a longjmp past a pop is mended by the
   next one out) */
extern volatile int32_t hos_issuer_armed;
int hos_issuer_push(const char *label);
void hos_issuer_pop(int depth);
/* (the NVN call being made on this thread is libs': delta 1 before it, -1 after) */
void hos_issuer_libs(int delta);
/* the thread's issuer now: whether the NVN call being made is libs', the labels innermost first (up to cap), the guest's
   frame chain (x30, then up the x29 chain, up to nframes); returns the stack's depth */
int hos_issuer_get(int *libs, const char **labels, int cap, uint64_t *frames, int *nframes);

#ifdef __cplusplus
}
#endif
