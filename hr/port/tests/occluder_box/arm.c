#include "gen.h"
static long sys(long n,long a,long b,long c){register long x8 asm("x8")=n,x0 asm("x0")=a,x1 asm("x1")=b,x2 asm("x2")=c;asm volatile("svc 0":"+r"(x0):"r"(x8),"r"(x1),"r"(x2):"memory");return x0;}
unsigned run_engine(void* O, const float* box, void* frame, unsigned long which);
static struct Case C;
static u8 frame[0x1000] __attribute__((aligned(16)));
static char buf[1 << 16]; static int bn;
static void flush(void) { sys(64, 1, (long)buf, bn); bn = 0; }
static void hex(u32 v) { for (int i = 7; i >= 0; i--) { int d = (v >> (4 * i)) & 15; buf[bn++] = d < 10 ? '0' + d : 'a' + d - 10; } }
void _start(void) {
    u32 n = 400000;
    for (u32 i = 0; i < n; i++) {
        gen_case(&C, i);
        u64 p;
        p = (u64)C.depth; __builtin_memcpy(C.O + 0x668, &p, 8);
        p = (u64)C.pyr; __builtin_memcpy(C.O + 0x6b8, &p, 8);
        p = (u64)C.lev; __builtin_memcpy(C.O + 0x6c8, &p, 8);
        for (u32 w = 0; w < 2; w++) {
            for (u32 j = 0; j < sizeof frame; j++) frame[j] = (u8)(0xa5 ^ j ^ (i * 7));
            p = (u64)(C.O + 0x5d4); __builtin_memcpy(frame + 0x78, &p, 8);
            u32 r = run_engine(C.O, C.box, frame, w);
            hex(r); buf[bn++] = w ? '\n' : ' ';
        }
        if (bn > (1 << 16) - 64) flush();
    }
    flush();
    sys(93, 0, 0, 0);
}
