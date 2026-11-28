/* a64-kit runtime for lifted code: traps, the code pointers the host receives, the exclusive monitor, the counter.
   The OS layer (hos/) overrides the weak hooks: a64_svc, a64_on_trap, a64_cntpct_host. */
#define A64_RT_IMPL   /* (the out-of-line exclusive monitor and barrier: rt/a64.h inlines them in lifted code) */
#include "a64.h"
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#if defined(_MSC_VER) && !defined(__clang__)
#define A64_WEAK
#else
#define A64_WEAK __attribute__((weak))
#endif

/* (fork) Code pointers are host function pointers: translated where they originate (docs/lifter-output.md,
   "Indirect calls and jumps": the relocated slots, written at load from gen/a64_code_slots.ll; the lifted code's ADR /
   ADRP+ADD of a function entry; what the host hands out). The lifted BLR and BR call the pointer as it is; nothing looks
   a guest address up. Guest code addresses are below 4 GB, host code far above. */
#define A64_HOST_FN(t) ((t) >> 32 != 0)

/* Called when a thread cannot continue (trap, a code pointer that is no function). The OS layer decides what that
   means. */
A64_WEAK void a64_on_trap(Ctx *c, uint64_t pc, uint32_t insn, const char *why) {
    fprintf(stderr, "[a64] %s at %#llx (insn %08x), lr %#llx sp %#llx\n", why, (unsigned long long)pc, insn,
            (unsigned long long)c->x[30], (unsigned long long)c->x[31]);
    fflush(stderr);
    abort();
}

void a64_trap(Ctx *c, uint64_t pc, uint32_t insn) {
    c->pc = pc;
    c->halted = 1;
    a64_on_trap(c, pc, insn, insn ? "trap" : "branch to a non-function");
}

/* A code pointer the host calls (a guest_call target): a host function, else the thread stops */
void a64_icall(Ctx *c, uint64_t target) {
    if (!A64_HOST_FN(target)) {
        c->pc = target;
        c->halted = 1;
        a64_on_trap(c, target, 0, "a call of a code pointer that is no host function");
        return;
    }
    ((A64Fn)(uintptr_t)target)(c);
}

/* The host's receiving paths (thread entries, fiber functions, the TLS hooks): the function a code pointer the game
   handed over names (NULL: none, the caller stops), and a call of it */
A64Fn a64_fn_of(uint64_t v) { return A64_HOST_FN(v) ? (A64Fn)(uintptr_t)v : NULL; }
void a64_call_received(Ctx *c, uint64_t v) { a64_icall(c, v); }

/* The guest address of a code pointer, for logs and the crash report: a host function pointer of the code-pointer
   table (gen/a64_table.ll: every function a code pointer can name, by guest address) maps back to its guest address
   (a sorted copy of the table, made on first use); others are returned as they are */
extern const uint32_t a64_code_fn_count;
extern const uint32_t a64_code_fn_addr[];
extern const A64Fn a64_code_fn_ptr[];
typedef struct { uint64_t ptr, addr; } ByPtr;
static ByPtr *by_ptr;   /* (the table sorted by host pointer) */
static int by_ptr_cmp(const void *a, const void *b) {
    const uint64_t x = ((const ByPtr *)a)->ptr, y = ((const ByPtr *)b)->ptr;
    return x < y ? -1 : x > y;
}
uint64_t a64_guest_of(uint64_t v) {
    if (!A64_HOST_FN(v)) return v;
    ByPtr *t = __atomic_load_n(&by_ptr, __ATOMIC_ACQUIRE);
    const uint32_t n = a64_code_fn_count;
    if (!t) {
        ByPtr *m = (ByPtr *)malloc(sizeof *m * (n ? n : 1));
        if (!m) return v;
        for (uint32_t i = 0; i < n; i++) m[i].ptr = (uint64_t)(uintptr_t)a64_code_fn_ptr[i], m[i].addr = a64_code_fn_addr[i];
        qsort(m, n, sizeof *m, by_ptr_cmp);
        ByPtr *was = NULL;
        if (__atomic_compare_exchange_n(&by_ptr, &was, m, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) t = m;
        else free(m), t = was;
    }
    uint32_t lo = 0, hi = n;
    while (lo < hi) {
        const uint32_t mid = (lo + hi) >> 1;
        if (t[mid].ptr < v) lo = mid + 1;
        else hi = mid;
    }
    return lo < n && t[lo].ptr == v ? t[lo].addr : v;
}

A64_WEAK void a64_svc(Ctx *c, uint32_t imm) {
    char why[32];
    snprintf(why, sizeof why, "svc #%#x", imm);
    a64_on_trap(c, c->pc, 0xD4000001u | (imm << 5), why);
}

void a64_ret_mismatch(Ctx *c, uint64_t pc) { a64_on_trap(c, pc, 0, "return to an address that is not the caller"); }

void recomp_unhandled(GuestContext *c, uint32_t insn, uint64_t pc) { a64_trap(c, pc, insn); }
void recomp_ic_ivau(GuestContext *c, uint64_t address, int v) { (void)c; (void)address; (void)v; }
void recomp_barrier(void) { __atomic_thread_fence(__ATOMIC_SEQ_CST); }

/* ---- exclusive monitor --------------------------------------------------------------------------------
   LDXR remembers (address, size, value). STXR succeeds only if the address and size match and memory still
   holds that value, by compare-and-swap, so a lock taken by one host thread is respected by every other. */
static uint64_t load_n(uint64_t a, uint32_t size) {
    switch (size) {
    case 1: return __atomic_load_n((uint8_t *)A64_PTR(a), __ATOMIC_SEQ_CST);
    case 2: return __atomic_load_n((uint16_t *)A64_PTR(a), __ATOMIC_SEQ_CST);
    case 4: return __atomic_load_n((uint32_t *)A64_PTR(a), __ATOMIC_SEQ_CST);
    default: return __atomic_load_n((uint64_t *)A64_PTR(a), __ATOMIC_SEQ_CST);
    }
}


static int cas_n(uint64_t a, uint32_t size, uint64_t expect, uint64_t value) {
    switch (size) {
    case 1: { uint8_t e = (uint8_t)expect; return __atomic_compare_exchange_n((uint8_t *)A64_PTR(a), &e, (uint8_t)value, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); }
    case 2: { uint16_t e = (uint16_t)expect; return __atomic_compare_exchange_n((uint16_t *)A64_PTR(a), &e, (uint16_t)value, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); }
    case 4: { uint32_t e = (uint32_t)expect; return __atomic_compare_exchange_n((uint32_t *)A64_PTR(a), &e, (uint32_t)value, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); }
    default: { uint64_t e = expect; return __atomic_compare_exchange_n((uint64_t *)A64_PTR(a), &e, value, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); }
    }
}

uint64_t recomp_ldxr(GuestContext *c, uint64_t addr, uint32_t size) {
    uint64_t v = load_n(addr, size);
    c->excl_addr = addr; c->excl_size = size; c->excl_lo = v; c->excl_valid = 1;
    return v;
}

uint32_t recomp_stxr(GuestContext *c, uint64_t addr, uint32_t size, uint64_t value) {
    int ok = c->excl_valid && c->excl_addr == addr && c->excl_size == size && cas_n(addr, size, c->excl_lo, value);
    c->excl_valid = 0;
    return ok ? 0 : 1;
}

void recomp_ldxp(GuestContext *c, uint64_t addr, uint32_t size, uint64_t *lo, uint64_t *hi) {
    if (size == 4) {
        uint64_t v = load_n(addr, 8);
        *lo = (uint32_t)v; *hi = v >> 32;
    } else {
        /* 128-bit: two loads. Single-copy atomicity of the pair is not guaranteed here; the STXP below is. */
        *lo = load_n(addr, 8); *hi = load_n(addr + 8, 8);
    }
    c->excl_addr = addr; c->excl_size = 2 * size; c->excl_lo = *lo; c->excl_hi = *hi; c->excl_valid = 1;
}

uint32_t recomp_stxp(GuestContext *c, uint64_t addr, uint32_t size, uint64_t lo, uint64_t hi) {
    int ok = c->excl_valid && c->excl_addr == addr && c->excl_size == 2 * size;
    if (ok && size == 4) {
        ok = cas_n(addr, 8, (c->excl_lo & 0xFFFFFFFFu) | (c->excl_hi << 32), (lo & 0xFFFFFFFFu) | (hi << 32));
    } else if (ok) {
#if defined(__SIZEOF_INT128__) && !defined(__wasm__)
        unsigned __int128 e = ((unsigned __int128)c->excl_hi << 64) | c->excl_lo;
        unsigned __int128 v = ((unsigned __int128)hi << 64) | lo;
        ok = __atomic_compare_exchange_n((unsigned __int128 *)A64_PTR(addr), &e, v, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
#else
        ok = load_n(addr, 8) == c->excl_lo && load_n(addr + 8, 8) == c->excl_hi;
        if (ok) { recomp_store64(c, addr, lo); recomp_store64(c, addr + 8, hi); }
#endif
    }
    c->excl_valid = 0;
    return ok ? 0 : 1;
}

void recomp_clrex(GuestContext *c) { c->excl_valid = 0; }

/* ---- CNTPCT_EL0: the 19.2 MHz counter ---------------------------------------------------------------- */
A64_WEAK uint64_t a64_cntpct_host(void) {
    static uint64_t base;
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    uint64_t ns = (uint64_t)ts.tv_sec * 1000000000ULL + ts.tv_nsec;
    if (!base) base = ns;
    return (ns - base) * 192ULL / 10000ULL;
}

uint64_t recomp_cntpct(GuestContext *c) { (void)c; return a64_cntpct_host(); }
