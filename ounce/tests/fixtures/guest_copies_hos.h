
#pragma once
#include <stdint.h>
#include <stddef.h>
typedef struct GuestContext { uint64_t x[32]; uint64_t vreg[32][2]; } Ctx;
#define A64_NOESC
#define ARG(n) (c->x[n])
#define RET(v) (c->x[0] = (uint64_t)(v))
#define GP(a) ((void *)(uintptr_t)(a))
#define HOS_WRITTEN(p, n) ((void)0)
typedef struct GuestCall GuestCall;
typedef uint64_t hos_q __attribute__((vector_size(16)));
#include "patch.h"
void hos_fatal(Ctx *c, const char *fmt, ...);
