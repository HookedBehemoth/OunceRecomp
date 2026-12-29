/* Every declaration of runtime/patch.h in one file, which tests/patch_kinds.rs compiles as C and as C++: both must make the
   same records, and the calls below must do the same */
#include "hos.h"
#include <stdio.h>
#include <stdlib.h>

#ifdef __cplusplus
#define LINKAGE extern "C"
#else
#define LINKAGE
#endif
#define CHECK(x) ((x) ? (void)0 : (printf("line %d: %s\n", __LINE__, #x), exit(1)))

static uint64_t s_seen[1];
static float s_f;

PATCH_AT(0x80001000, word(0x94000010), after, x0, at_value, guest(0x80002000), as(x0, first), w1, s2, ld(sp, 0x10), add(x3, 8), k(3)) {
    (void)g;
    s_f = s2;
    return first + w1 + ld_sp_0x10 + add_x3_8 + k_3;
}
PATCH_AT(0x80001020, word(0xd503201f), before, none, at_nothing) { s_seen[0]++; }
PATCH_AT(0x80001030, word(0xd503201f), before, none, at_io, as(q0, q), io(x0, w1, q3)) {
    io->x0 = q[1];
    io->w1 += 2;
    io->q3 = q;
}
PATCH_REDIRECT(0x84000000, 8, fixture_cell, slots(0x84100000), "a reason");

/* ---- what the lift does */
int main(void) {
    CHECK(at_value(NULL, 1, 2, 0.5f, 10, 100, 1000) == 1113 && s_f == 0.5f);
    at_nothing();
    struct { uint64_t x0, w1; hos_q q3; } io = {1, 2, {3, 4}};
    const hos_q q = {6, 7};
    /* (the struct's tag has the declaration's line in it: the same layout here) */
    void (*pIo)(hos_q, void *);
    *(void **)&pIo = (void *)at_io;
    pIo(q, &io);
    CHECK(io.x0 == 7 && io.w1 == 4 && io.q3[0] == 6 && s_seen[0] == 1 && fixture_cell == 0);

    printf("ok\n");
    return 0;
}
