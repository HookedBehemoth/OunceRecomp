
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "hos.h"
void hos_fatal(Ctx *c, const char *fmt, ...) {
    (void)c;
    va_list ap;
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    printf("\n");
    fflush(stdout);
    _exit(7);
}
#include "nn_libc.c"
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL:%d %s\n", __LINE__, #x); return 1; } } while (0)
int main(void) {
    uint8_t *buf = calloc(1, 0x1000);
    CHECK(buf != NULL);
    Ctx c = {{0}};
    c.x[30] = 0x80001234;
    const uint64_t base = (uint64_t)(uintptr_t)buf;
    memcpy(buf + 0x100, "guest", 6);
    c.x[0] = base + 0x200, c.x[1] = base + 0x100, c.x[2] = 6;
    hos_func_sym_memcpy(&c);
    CHECK(c.x[0] == base + 0x200 && !memcmp(buf + 0x200, "guest", 6));
    c.x[0] = base + 0x202, c.x[1] = base + 0x200, c.x[2] = 6;
    hos_func_sym_memmove(&c);
    CHECK(c.x[0] == base + 0x202 && !memcmp(buf + 0x202, "guest", 6));
    c.x[0] = base + 0x300, c.x[1] = 0x41, c.x[2] = 16;
    hos_func_sym_memset(&c);
    CHECK(c.x[0] == base + 0x300 && buf[0x30f] == 0x41);
    c.x[0] = ~0ull - 4, c.x[1] = 0, c.x[2] = 0;   /* (nothing to copy) */
    hos_func_sym_memcpy(&c);
    CHECK(c.x[0] == ~0ull - 4);
    free(buf);
    printf("PASS: the libc replacements copy native host pointers directly\n");
    return 0;
}
