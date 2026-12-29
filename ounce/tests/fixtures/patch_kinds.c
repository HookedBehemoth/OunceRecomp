/* Every declaration of runtime/patch.h in one file, which tests/patch_kinds.rs compiles as C and as C++: both must make the
   same records, and the calls below must do the same. The lift's side is stood in for */
#include "hos.h"
#include <stdio.h>
#include <stdlib.h>

#ifdef __cplusplus
#define LINKAGE extern "C"
#else
#define LINKAGE
#endif
#define CHECK(x) ((x) ? (void)0 : (printf("line %d: %s\n", __LINE__, #x), exit(1)))

static uint64_t s_seen[8];
static float s_f;

PATCH_AT(0x80001000, word(0x94000010), after, x0, at_value, guest(0x80002000), as(x0, first), w1, s2, ld(sp, 0x10), add(x3, 8), k(3)) {
    (void)g;
    s_f = s2;
    return first + w1 + ld_sp_0x10 + add_x3_8 + k_3;
}
PATCH_AT_SITE(0x80001010, word(0x94000010), after, x0, at_value, guest(0x80002000), x4, w5, s6, ld(x7, 0x10), add(x3, 16), k(4));
PATCH_AT(0x80001020, word(0xd503201f), before, none, at_nothing) { s_seen[0]++; }
PATCH_AT(0x80001030, word(0xd503201f), before, none, at_io, as(q0, q), io(x0, w1, q3)) {
    io->x0 = q[1];
    io->w1 += 2;
    io->q3 = q;
}
HLE(_ZN2nn2oe3GetEv) { return 5; }
HLE(_ZN2nn2oe3SetEv, sdk(19, 22)) {
    s_seen[2] = x1 + sp + lr;
    return 0;
}
PATCH_ANSWER(_ZN2nn2oe6IsNoneEv, 0, "a reason", sdk(22));
SVC(0x0E, GetThreadCoreMask, 3, 3) {
    c->x[1] = c->x[2] + 1;
    c->x[2] = c->pc;
    c->x[0] = 9;
}
SVC(0x2A, Flush, 0, 0) { (void)c; s_seen[3]++; }
PATCH_WORD(0x80004000, word(0xd503201f), 0x52800000, "a reason");
PATCH_NOP(0x80004004, word(0x52800000), "a reason");
PATCH_SKIP(0x80004008, word(0x52800000), 0x80004010, "a reason");
PATCH_REDIRECT(0x84000000, 8, fixture_cell, slots(0x84100000), "a reason");
GUEST_FN(0x80005000, x0, guest_whole, as(x0, void *, object), as(w1, int, index), as(s0, float, scale), as(q1, hos_q, v));
GUEST_FN(0x80005100, q0, guest_color, as(x8, uint64_t, out));
GUEST_FN(0x80005200, none, guest_none);
GUEST_FN_PTR(call_double, d0, as(d0, double, a));

/* ---- what the lift and the runtime define */
static Ctx s_ctx;
static uint64_t s_x[9], s_fn, s_sp, s_seenSp;
static hos_v s_v[8];
static int s_calls;
#define SEEN()                                                                                                        \
    const uint64_t xs[9] = {x0, x1, x2, x3, x4, x5, x6, x7, x8};                                                      \
    const hos_v vs[8] = {v0, v1, v2, v3, v4, v5, v6, v7};                                                             \
    memcpy(s_x, xs, sizeof xs), memcpy(s_v, vs, sizeof vs), s_seenSp = sp
/* (the lifted functions, of the names that a GUEST_FN calls) */
LINKAGE HOS_GUEST_CC uint64_t Whole(HOS_GUEST_PARAMS) __asm__("hos_guest_0x80005000");
HOS_GUEST_CC uint64_t Whole(HOS_GUEST_PARAMS) { SEEN(); return 77; }
LINKAGE HOS_GUEST_CC hos_v Color(HOS_GUEST_PARAMS) __asm__("hos_guest_0x80005100");
HOS_GUEST_CC hos_v Color(HOS_GUEST_PARAMS) { SEEN(); const hos_v v = {5, 6}; return v; }
LINKAGE HOS_GUEST_CC void None(HOS_GUEST_PARAMS) __asm__("hos_guest_0x80005200");
HOS_GUEST_CC void None(HOS_GUEST_PARAMS) { SEEN(); }
LINKAGE HOS_GUEST_CC double Double(HOS_GUEST_PARAMS) {
    double d;
    memcpy(&d, &v0, sizeof d);
    return d * 2;
}
LINKAGE uint64_t hos_call_begin(HosCall *call, const char *who, uint64_t code, uint64_t sp, uint32_t stack_size) {
    (void)call, (void)who, (void)stack_size;
    s_calls++, s_fn = code, s_sp = sp;
    return sp ? sp : 0x4000;
}
LINKAGE void hos_call_end(const HosCall *call) { (void)call, s_calls--; }

int main(void) {
    Ctx *c = &s_ctx;
    CHECK(at_value(c, 1, 2, 0.5f, 10, 100, 1000) == 1113 && s_f == 0.5f);
    at_nothing();
    struct { uint64_t x0, w1; hos_q q3; } io = {1, 2, {3, 4}};
    const hos_q q = {6, 7};
    /* (the struct's tag has the declaration's line in it: the same layout here) */
    void (*pIo)(hos_q, void *);
    *(void **)&pIo = (void *)at_io;
    pIo(q, &io);
    CHECK(io.x0 == 7 && io.w1 == 4 && io.q3[0] == 6 && s_seen[0] == 1);

    const hos_v v = {0, 0};
    CHECK(imp__ZN2nn2oe3GetEv(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, v, v, v, v, v, v, v, v) == 5);
    imp__ZN2nn2oe3SetEv(1, 1000, 3, 4, 5, 6, 7, 8, 9, 200, 34, v, v, v, v, v, v, v, v);
    CHECK(s_seen[2] == 1234);

    uint64_t more[6] = {1, 2, 3, 4, 5, 6};
    const unsigned __int128 r = hos_svc_0x0E(0, 0, 10, 0, 0, 0, 0, 0, 0x81234560, more);
    CHECK((uint64_t)r == 9 && (uint64_t)(r >> 64) == 2 && more[0] == 0x81234560 && more[1] == 2);
    hos_svc_0x2A(0, 0, 0, 0, 0, 0, 0, 0, 0, more);
    CHECK(s_seen[3] == 1 && fixture_cell == 0);

    CHECK(guest_whole(c, -1, 2.0f, q) == 77 && s_fn == (uint64_t)(uintptr_t)hos_guest_0x80005000 && s_sp == 0);
    CHECK(s_x[0] == (uint64_t)(uintptr_t)c && s_x[1] == 0xffffffff && s_x[2] == 0 && s_v[1][1] == 7 && s_seenSp == 0x4000);
    memcpy(&s_f, &s_v[0], sizeof s_f);
    CHECK(s_f == 2.0f && s_v[2][0] == 0);
    const hos_q color = guest_color_sp(0x500, 0x9000);
    CHECK(s_sp == 0x500 && s_seenSp == 0x500 && s_x[8] == 0x9000 && color[0] == 5 && color[1] == 6);
    guest_none();
    CHECK(s_x[8] == 0 && s_calls == 0 && call_double((uint64_t)(uintptr_t)&Double, 3.0) == 6.0 && s_fn == (uint64_t)(uintptr_t)&Double);
    printf("ok\n");
    return 0;
}
