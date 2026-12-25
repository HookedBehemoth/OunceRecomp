#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t *buf;
#define GP(a) ((void *)(uintptr_t)(a))
@PIECES@
static void require(int ok, const char *m) { if (!ok) { fprintf(stderr, "FAIL: %s\n", m); exit(1); } }
int main(void) {
    buf = calloc(1, 1u << 20);
    require(buf != NULL, "test buffer");
    const uint64_t base = (uint64_t)(uintptr_t)buf;
    /* null-page and wraparound guards (no fixed guest window validation) */
    require(hos_guest_range(base + 0x1000, 16) == buf + 0x1000, "a valid native pointer range");
    require(hos_guest_range(0x80, 16) == NULL, "a range in the null page");
    require(hos_guest_range(~0ull - 8, 16) == NULL, "a range that wraps around");
    require(hos_guest_range(base, ~0ull) == NULL, "a size that wraps around");
    puts("PASS: native pointer guards");
    return 0;
}
