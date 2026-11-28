
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#define A64_NOESC
typedef struct { uint64_t x[32]; uint64_t pc; } Ctx;
typedef void (*A64Fn)(Ctx *);
static int hos_dbg_item(const char *w) { (void)w; return 0; }
static void hos_log(const char *f, ...) { (void)f; }
static void hos_fatal(Ctx *c, const char *f, ...) { (void)c; printf("fatal: %s\n", f); exit(1); }
int recomp_sj_setjmp(void **buf);
