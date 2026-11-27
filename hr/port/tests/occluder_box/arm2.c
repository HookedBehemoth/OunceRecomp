#include "gen2.h"
static long sys(long n,long a,long b,long c){register long x8 asm("x8")=n,x0 asm("x0")=a,x1 asm("x1")=b,x2 asm("x2")=c;asm volatile("svc 0":"+r"(x0):"r"(x8),"r"(x1),"r"(x2):"memory");return x0;}
unsigned e_frustum(const void* V, const void* box);
unsigned e_next(const void* entry, int32_t* c, const void* V, int32_t lod);
unsigned e_cascade(const void* A, float t, u32 view, const float* box, u32 a3, u32 mask);
static struct Leaf L; static u8 entry[0x70]; static u8 Fs[2 * 0x15d0];
static char buf[1 << 16]; static int bn;
static void flush(void) { sys(64, 1, (long)buf, bn); bn = 0; }
static void hex(u32 v) { for (int i = 7; i >= 0; i--) { int d = (v >> (4 * i)) & 15; buf[bn++] = d < 10 ? '0' + d : 'a' + d - 10; } buf[bn++] = ' '; }
void _start(void) {
    for (u32 i = 0; i < 300000; i++) {
        gen_leaf(&L, i);
        u32 h = 0;
        for (int b = 0; b < 64; b++) h = h * 2 + (e_frustum(L.V, L.boxes + 8 * b) & 1);
        hex(h);
        u64 p = (u64)L.S; __builtin_memcpy(entry, &p, 8);
        p = (u64)L.boxes; __builtin_memcpy(entry + 0x40, &p, 8);
        p = (u64)L.meshes; __builtin_memcpy(L.S + 0x18, &p, 8);
        u32 r = e_next(entry, L.cur, L.V, L.lod);
        hex(r & 1); for (int k = 0; k < 5; k++) hex((u32)L.cur[k]);
        for (int f = 0; f < 2; f++) {
            __builtin_memcpy(Fs + 0x15d0 * f, L.F[f], 0x400);
            p = (u64)L.R; __builtin_memcpy(Fs + 0x15d0 * f + 0x390, &p, 8);
            p = (u64)L.vt; __builtin_memcpy(Fs + 0x15d0 * f, &p, 8);   // the vtable pointer at F+0
        }
        p = (u64)Fs; __builtin_memcpy(L.A + 0x280, &p, 8);
        hex(e_cascade(L.A, L.t, L.view, L.cbox, L.a3, L.mask));
        buf[bn - 1] = '\n';
        if (bn > (1 << 16) - 200) flush();
    }
    flush(); sys(93, 0, 0, 0);
}
