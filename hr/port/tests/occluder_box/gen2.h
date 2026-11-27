// Leaf-function cases (shared): raw engine memory images; pointers are patched by each side.
#include "gen.h"
typedef int int32_t;
struct Leaf {
    u8 V[0xe8];                 // cull volume
    float boxes[64 * 8];        // world boxes (0x20 each)
    u8 S[0x60];                 // FSHP: +0x18 meshes ptr, b+0x5b LOD count
    u8 meshes[6 * 0x38];        // h+0x34 n
    int32_t cur[5];
    int32_t lod;
    // cascade
    u8 A[0x2a8 + 8 * 16];
    u8 F[2][0x400];             // +0x1c0 fn, +0x1c8 adj, +0x250 w, +0x388 w, +0x390 ptr (patched)
    u8 R[4][0x628];
    u64 vt[4];
    float cbox[6];
    float t; u32 view, mask, a3;
};
static void gen_leaf(struct Leaf* L, u32 idx) {
    g_s = idx * 2246822519u + 777u;
    int spec = (idx % 8) == 5;
    for (u32 i = 0; i < sizeof L->V; i++) L->V[i] = (u8)rnd();
    for (int k = 0; k < 4; k++) {
        float a = frange(-10, 0), b = frange(0, 10);
        if (spec) { a = special(a); b = special(b); }
        putf(L->V, 4 * k, a); putf(L->V, 0x10 + 4 * k, b);
    }
    for (int p = 0; p < 6; p++) {
        for (int k = 0; k < 4; k++) { float v = frange(-1, 1); if (spec) v = special(v); putf(L->V, 0x20 + 0x20 * p + 4 * k, v); }
        float d = frange(-12, 4); if (spec) d = special(d); putf(L->V, 0x30 + 0x20 * p, d);
    }
    put32(L->V, 0xe0, (u32)((int)(rnd() % 9) - 2));
    put32(L->V, 0xe4, (rnd() & 1) ? 0 : rnd());
    for (int i = 0; i < 64; i++)
        for (int k = 0; k < 4; k++) {
            float m = frange(-12, 12), e = frange(0, 3);
            float lo = m - e, hi = m + e; if (spec) { lo = special(lo); hi = special(hi); }
            L->boxes[8 * i + k] = lo; L->boxes[8 * i + 4 + k] = hi;
        }
    for (u32 i = 0; i < sizeof L->S; i++) L->S[i] = (u8)rnd();
    L->S[0x5b] = (u8)(rnd() % 6);
    for (u32 i = 0; i < sizeof L->meshes; i++) L->meshes[i] = (u8)rnd();
    for (int l = 0; l < 6; l++) put16(L->meshes, 0x38 * l + 0x34, (u16)(rnd() % 11));
    u32 r = rnd() % 16;
    L->cur[0] = r < 10 ? (int32_t)(rnd() % 12) : r < 12 ? -(int32_t)(rnd() % 4) - 1 : r < 13 ? 0x7ffffff0 : (int32_t)(rnd() | 0x40000000u) & 0x7fffffff;
    if (r >= 13 && r < 15) L->cur[0] = (int32_t)(rnd() % 30);
    L->cur[1] = -1; L->cur[2] = (int32_t)rnd(); L->cur[3] = (int32_t)rnd(); L->cur[4] = (int32_t)rnd();
    L->lod = (int32_t)(rnd() % 7);
    // cascade
    for (u32 i = 0; i < sizeof L->A; i++) L->A[i] = (u8)rnd();
    put32(L->A, 0x278, rnd() % 3);
    for (int k = 0; k < 16; k++) { float v = frange(0.5f, 1.5f); if (spec) v = special(v); putf(L->A, 0x2a8 + 8 * k, v); }
    for (int f = 0; f < 2; f++) {
        for (u32 i = 0; i < sizeof L->F[f]; i++) L->F[f][i] = (u8)rnd();
        put32(L->F[f], 0x250, (u32)((int)(rnd() % 10) - 1));
        put32(L->F[f], 0x388, rnd() % 5);
        u32 virt = rnd() & 1;
        u64 fn = virt ? 8 * (rnd() % 4) : 0x83565d60ull, adj = virt;
        __builtin_memcpy(L->F[f] + 0x1c0, &fn, 8); __builtin_memcpy(L->F[f] + 0x1c8, &adj, 8);
    }
    for (int k = 0; k < 4; k++) L->vt[k] = 0x83565d60ull;
    for (int q = 0; q < 4; q++) {
        for (u32 i = 0; i < sizeof L->R[q]; i++) L->R[q][i] = (u8)rnd();
        put32(L->R[q], 0x490, (u32)((int)(rnd() % 30) - 2));
        for (int j = 0; j < 24; j++) for (int k = 0; k < 4; k++) {
            float v = k < 3 ? frange(-1, 1) : frange(-6, 6); if (spec) v = special(v);
            putf(L->R[q], 0x494 + 0x10 * j + 4 * k, v);
        }
    }
    for (int k = 0; k < 3; k++) {
        float m = frange(-8, 8), e = frange(0, 3); float lo = m - e, hi = m + e;
        if (spec) { lo = special(lo); hi = special(hi); }
        L->cbox[k] = lo; L->cbox[3 + k] = hi;
    }
    L->t = (rnd() & 3) ? 1.0f : frange(0, 2); if (spec) L->t = special(L->t);
    L->view = rnd() % 4; L->mask = rnd(); L->a3 = rnd();
}
