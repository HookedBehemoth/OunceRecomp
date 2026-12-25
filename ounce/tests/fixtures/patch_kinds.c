/* Every declaration of runtime/patch.h in one file, which tests/patch_kinds.rs compiles as C and as C++: both must make the
   same records, and the calls below must do the same. The lift's side is stood in for: a context, the lifted bodies */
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
PATCH_FUNC(0x80003000, word(0xd503233f), body(0x0123456789abcdef), aapcs, x0, func_whole, orig, as(x0, a), w1, sp) {
    return guest_orig(orig, a + 1, w1) + (sp ? guest_orig(orig) : 0);
}
PATCH_FUNC(0x80003100, word(0xd503233f), body(0x0123456789abcdee), aapcs, s0, func_float, s0, as(q1, v)) { return s0 + (float)v[0]; }
PATCH_FUNC(0x80003200, word(0xd503233f), body(0x0123456789abcded), aapcs, none, func_none) { s_seen[1]++; }
PATCH_FUNC(0x80003300, word(0xd503233f), body(0x0123456789abcdec), aapcs, q0, func_vector, q0) { return q0 + q0; }
PATCH_FUNC_SYM(strcmp, aapcs, w0, func_symbol, as(x0, a), as(x1, b)) { return a == b ? 0 : 1; }
HLE(_ZN2nn2oe3GetEv) { RET(5); }
HLE(_ZN2nn2oe3SetEv, reads(x9, "a reason"), clobbers("another"), sdk(19, 22)) { s_seen[2] = c->x[9]; }
NV(nvnFixture, reads(x29, "a reason")) { RET(ARG(1) * 2); }
HLE_EFFECTS(_ZN2nn2oe4FillEv, clobbers("a reason"));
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
GUEST_FN(0x80005100, s0_s3, guest_color, as(x8, uint64_t, out));
GUEST_FN(0x80005200, none, guest_none);
GUEST_FN_PTR(call_double, d0, as(d0, double, a));

/* ---- what the lift and the runtime define */
static Ctx s_ctx;
static HosGuestArgs s_args;
static uint64_t s_fn, s_sp;
LINKAGE void hos_orig_0x80003000(Ctx *A64_NOESC c) { c->x[0] = c->x[0] * 100 + c->x[1]; }
LINKAGE void hos_guest_0x80005000(Ctx *c) { (void)c; }
LINKAGE void hos_guest_0x80005100(Ctx *c) { (void)c; }
LINKAGE void hos_guest_0x80005200(Ctx *c) { (void)c; }
LINKAGE void hos_guest_fn(const char *who, int own_sp, uint64_t sp, uint64_t fn, const HosGuestArgs *a, HosGuestRet *r) {
    (void)who;
    s_args = *a, s_fn = fn, s_sp = own_sp ? sp : 0;
    memset(r, 0, sizeof *r);
    r->x0 = 77;
    double d = 2.5;
    float f = 1.5f;
    if (a->vs == 1 && !a->xs) memcpy(r->v[0], &d, sizeof d);
    else for (int i = 0; i < 4; i++) memcpy(r->v[i], &f, sizeof f), f += 1;
}
LINKAGE int hos_proc_counted(HosProc *p, struct GuestContext *c) { (void)c; p->calls = p->calls + 1; return p->calls > 1; }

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

    c->x[0] = 4, c->x[1] = 0xffffffff00000003, c->x[31] = 0;
    hos_func_0x80003000(c);
    CHECK(c->x[0] == 503);
    c->x[0] = 4, c->x[1] = 3, c->x[31] = 1;
    hos_func_0x80003000(c);
    CHECK(c->x[0] == 503 + 503 * 100 + 3);
    const float f = 1.25f;
    c->vreg[0][1] = 99, c->vreg[1][0] = 2;
    memcpy(c->vreg[0], &f, sizeof f);
    hos_func_0x80003100(c);
    float g;
    memcpy(&g, c->vreg[0], sizeof g);
    CHECK(g == 3.25f && c->vreg[0][1] == 0);
    hos_func_0x80003200(c);
    c->vreg[0][0] = 20, c->vreg[0][1] = 30;
    hos_func_0x80003300(c);
    CHECK(c->vreg[0][0] == 40 && c->vreg[0][1] == 60 && s_seen[1] == 1);
    c->x[0] = c->x[1] = 8;
    hos_func_sym_strcmp(c);
    CHECK(c->x[0] == 0);

    imp__ZN2nn2oe3GetEv(c);
    c->x[9] = 1234;
    imp__ZN2nn2oe3SetEv(c);
    CHECK(c->x[0] == 5 && s_seen[2] == 1234);
    c->x[1] = 21;
    nc_nvnFixture(c);
    CHECK(c->x[0] == 42);
    c->x[1] = 1;
    nc_nvnFixture(c);
    CHECK(c->x[0] == 42);

    uint64_t more[6] = {1, 2, 3, 4, 5, 6};
    const unsigned __int128 r = hos_svc_0x0E(0, 0, 10, 0, 0, 0, 0, 0, 0x81234560, more);
    CHECK((uint64_t)r == 9 && (uint64_t)(r >> 64) == 2 && more[0] == 0x81234560 && more[1] == 2);
    hos_svc_0x2A(0, 0, 0, 0, 0, 0, 0, 0, 0, more);
    CHECK(s_seen[3] == 1 && fixture_cell == 0);

    CHECK(guest_whole(c, -1, 2.0f, q) == 77 && s_fn == (uint64_t)(uintptr_t)hos_guest_0x80005000 && s_sp == 0);
    CHECK(s_args.xs == 3 && s_args.vs == 3 && s_args.x[0] == (uint64_t)(uintptr_t)c && s_args.x[1] == 0xffffffff && s_args.v[1][1] == 7);
    const hos_f4 color = guest_color_sp(0x500, 0x9000);
    CHECK(s_sp == 0x500 && s_args.x[8] == 0x9000 && color.s[0] == 1.5f && color.s[3] == 4.5f);
    guest_none();
    CHECK(s_args.xs == 0 && call_double(0x7000, 3.0) == 2.5 && s_fn == 0x7000);
    printf("ok\n");
    return 0;
}
