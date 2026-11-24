
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define GP(a) ((void *)(uintptr_t)(a))
#define G64(a) (*(uint64_t *)GP(a))
#define G32(a) (*(uint32_t *)GP(a))
static int hos_guest_range(uint64_t a, uint64_t n) { (void)n; return a != 0; }
static void hos_log(const char *f, ...) { (void)f; }
static int native;
static int native_on(void) { return native; }
static int log_slots(void) { return 0; }
#define GPU_TRANSIENT_BLOCK (128ull << 20)
#include "cut.inc"
static int fails;
#define CHECK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); fails++; } } while (0)
static void reset(void) { nslots = 0, nparked = 0, nsteal_q = 0, used = peak = 0, backed = 0; frame = 100; memset(&n, 0, sizeof n); }
static Slot *alloc(uint64_t lr, uint32_t w, uint64_t need, uint64_t block) {
    memset(&cur, 0, sizeof cur);
    cur.lr = lr, cur.w = w, cur.h = w, cur.valid = 1;
    return take(fam_of(&cur), need, 0x200, block);
}
int main(void) {
    lo = 0xc000000, hi = 0xc000000 + (8ull << 20);   /* an 8 MB slot range */
    reset();
    Slot *a = alloc(1, 64, 3 << 20, 0x1000), *b = alloc(2, 64, 3 << 20, 0x2000);
    CHECK(a && b);
    if (a && b) {
        CHECK(!(a->off & 0xffff) && !(b->off & 0xffff));
        CHECK(a->off >= lo && a->off + a->cap <= hi && b->off >= lo && b->off + b->cap <= hi);
        CHECK(a->off + a->cap <= b->off || b->off + b->cap <= a->off);
        const uint64_t at = a->off;
        a->block = 0;                                   /* (the free hook) */
        Slot *again = alloc(1, 64, 3 << 20, 0x3000);
        CHECK(again && again->off == at);
    }
    CHECK(alloc(3, 64, 3 << 20, 0x4000) == NULL);      /* full, nothing parked: none */
    parked[nparked++] = (Parked){.entry = 0x900, .block = 0x3000, .frame = frame};   /* slot 1's block is parked, this present */
    CHECK(alloc(3, 64, 3 << 20, 0x4000) == NULL && nparked == 1);   /* in use too recently: not taken */
    parked[0].frame = frame - REUSE_AFTER;
    Slot *s = alloc(3, 64, 3 << 20, 0x4000);
    CHECK(s && s->block == 0x4000 && nparked == 0 && nsteal_q == 1 && steal_q[0] == 0x900 && n.stolen == 1);
    CHECK(alloc(4, 64, 3 << 20, 0x5000) == NULL);      /* nothing parked left */
    /* (the transient pool) a slot's memory goes to another image only REUSE_AFTER presents after its last use: a free
       slot is not taken by another shape of its family before, and is by the same shape at once; a full range evicts
       a slot idle that long (counted) when none is idle 8 presents, and none idle less */
    native = 0;
    reset();
    a = alloc(1, 64, 3 << 20, 0x1000);
    CHECK(a != NULL);
    if (a) {
        const uint64_t at = a->off;
        a->block = 0;
        Slot *other = alloc(1, 32, 1 << 20, 0x2000);    /* another shape, the same present: not a's memory */
        CHECK(other && other->off != at);
        if (other) other->block = 0;
        frame += REUSE_AFTER;
        other = alloc(1, 48, 1 << 20, 0x3000);          /* REUSE_AFTER presents later: a free slot of the family that holds it */
        CHECK(other && (other->off == at || other->w == 48) && nslots == 2);
    }
    /* a large slot is placed from the top of the range, a small one from the bottom */
    hi = lo + (64ull << 20);
    reset();
    a = alloc(1, 64, 1 << 20, 0x1000), b = alloc(2, 2048, BIG_SLOT, 0x2000);
    CHECK(a && b && a->off == lo && b->off + b->cap == hi);
    Slot *b2 = alloc(3, 2048, BIG_SLOT, 0x3000);
    CHECK(b2 && b && b2->off + b2->cap == b->off);
    /* (the pool's blocks) a large slot at the top of the last block; a small one then in that block, backed, not at the
       bottom of the range; slots never cross a block's edge; a slot larger than a block gets none */
    hi = lo + 2 * GPU_TRANSIENT_BLOCK;
    reset();
    b = alloc(2, 2048, BIG_SLOT, 0x2000);
    CHECK(b && b->off + b->cap == hi && n.blocks == 1);
    a = alloc(1, 64, 1 << 20, 0x1000);
    CHECK(a && a->off == lo + GPU_TRANSIENT_BLOCK && n.blocks == 1);
    for (int i = 0; i < 30; i++) {   /* (17 fit beside the large one: the rest take the first block) */
        Slot *f = alloc(10 + (uint64_t)i, 64, 7 << 20, 0x10000 + (uint64_t)i * 0x1000);
        CHECK(f && (f->off - lo) / GPU_TRANSIENT_BLOCK == (f->off + f->cap - 1 - lo) / GPU_TRANSIENT_BLOCK);
    }
    CHECK(n.blocks == 2);
    CHECK(alloc(99, 64, GPU_TRANSIENT_BLOCK + (1 << 20), 0x90000) == NULL);
    hi = lo + (8ull << 20);
    reset();
    a = alloc(1, 64, 3 << 20, 0x1000), b = alloc(2, 64, 3 << 20, 0x2000);
    CHECK(a && b);
    if (a && b) {
        a->block = 0;                                   /* freed this present */
        CHECK(alloc(3, 64, 3 << 20, 0x4000) == NULL && n.evicted == 0);
        frame += REUSE_AFTER;
        Slot *t = alloc(3, 64, 3 << 20, 0x4000);        /* idle REUSE_AFTER presents, not 8: evicted, the range being full */
        CHECK(t && n.evicted == 1 && n.evicted_young == 1);
    }
    /* list_bad over a circular list: sentinel and 3 nodes (+0 previous, +8 next, count at sentinel +0x10) */
    uint64_t m[4][3] = {{0}};
    #define L(i) ((uint64_t)(uintptr_t)m[i])
    for (int i = 0; i < 4; i++) m[i][0] = L((i + 3) % 4), m[i][1] = L((i + 1) % 4);
    m[0][2] = 3;
    CHECK(list_bad(L(0)) == 0);
    m[0][2] = 2;
    CHECK(list_bad(L(0)) >= 2000 && list_bad(L(0)) < 3000);
    m[0][2] = 3;
    m[2][0] = L(3);
    CHECK(list_bad(L(0)) == 2);
    m[2][0] = L(1);
    m[3][1] = L(1);                                     /* the last node leads back into the list: a cycle */
    CHECK(list_bad(L(0)) != 0);
    printf("%s\n", fails ? "FAILED" : "ok");
    return fails != 0;
}
