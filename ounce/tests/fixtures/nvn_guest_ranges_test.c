#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <setjmp.h>

static uint8_t *buf;
#define GP(a) ((void *)(uintptr_t)(a))
static void hos_log(const char *f, ...) { (void)f; }
static jmp_buf died;
static int dying;
static void die(const char *fmt, ...) { (void)fmt; if (dying) longjmp(died, 1); fprintf(stderr, "unexpected die\n"); exit(3); }
static uint64_t h2g(const void *p) { return (uint64_t)(uintptr_t)p; }
@PIECES@
static void require(int ok, const char *m) { if (!ok) { fprintf(stderr, "FAIL: %s\n", m); exit(1); } }
static int dies(void *(*f)(uint64_t, uint64_t), uint64_t a, uint64_t n) {
    dying = 1;
    if (setjmp(died)) { dying = 0; return 1; }
    f(a, n);
    dying = 0;
    return 0;
}
int main(void) {
    buf = calloc(1, 1u << 20);
    require(buf != NULL, "test buffer");
    const uint64_t base = (uint64_t)(uintptr_t)buf;
    /* null-page and wraparound guards (no fixed guest window validation) */
    require(hos_guest_range(base + 0x1000, 16) == buf + 0x1000, "a valid native pointer range");
    require(hos_guest_range(0x80, 16) == NULL, "a range in the null page");
    require(hos_guest_range(~0ull - 8, 16) == NULL, "a range that wraps around");
    require(hos_guest_range(base, ~0ull) == NULL, "a size that wraps around");
    require(dies(gw, 0x80, 8), "gw accepted a null-page address");
    require(dies(gw, ~0ull - 8, 16), "gw accepted a wrapping range");
    require(!dies(gw, base + 0x2000, 8), "gw refused a valid pointer");
    require(in_window(buf + 0x100, 8) == buf + 0x100, "in_window refused a valid pointer");
    dying = 1;
    if (!setjmp(died)) { in_window((void *)(uintptr_t)0x80, 8); require(0, "in_window accepted a null-page pointer"); }
    dying = 0;

    /* ReadTexels / WriteTexels: the buffer span the strides reach */
    require(texels_extent(64, 4, 1, 64, 256) == 256, "a packed 64x4 region");
    require(texels_extent(64, 4, 2, 128, 1024) == 1024 + 3 * 128 + 64, "strided rows and images");
    require(texels_extent(0, 4, 1, 0, 0) == 1 && texels_extent(64, 0, 1, 64, 0) == 1, "an empty region");
    require(texels_extent(64, 4, 1, 1ull << 63, 0) == 0, "a row stride that wraps around");
    require(texels_extent(64, 1, 3, 64, 1ull << 63) == 0, "an image stride that wraps around");
    puts("PASS: native pointer guards, texel buffer extents");
    return 0;
}
