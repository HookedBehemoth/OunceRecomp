// Shared deterministic case generator (arm freestanding and host). Compile with -ffp-contract=off.
typedef unsigned int u32; typedef unsigned long long u64; typedef unsigned char u8; typedef unsigned short u16;
#define MAXD 2000
#define MAXP 1200
struct Case {
    u8 O[0x700];                  // the engine occluder without its pointers (q668, q6b8, q6c8)
    u8 depth[MAXD * 8];
    u8 pyr[MAXP * 12];
    u8 lev[8 * 6];
    float box[8];
};
static u32 g_s;
static inline u32 rnd(void) { g_s = g_s * 1664525u + 1013904223u; return g_s ^ (g_s >> 15); }
static inline float f01(void) { return (float)(rnd() >> 8) * (1.0f / 16777216.0f); }
static inline float frange(float lo, float hi) { return lo + (hi - lo) * f01(); }
static inline float fbits(u32 b) { float f; __builtin_memcpy(&f, &b, 4); return f; }
static inline float special(float v) {
    u32 r = rnd() % 64;
    if (r == 0) return fbits(0x7fc00000u | (rnd() & 0xffff));
    if (r == 1) return fbits(0xffc00000u | (rnd() & 0xffff));
    if (r == 2) return 0.0f;
    if (r == 3) return -0.0f;
    if (r == 4) return fbits(0x7f800000u);
    if (r == 5) return fbits(0xff800000u);
    if (r == 6) return fbits(rnd() & 0x807fffffu);   // denormal
    return v;
}
static inline void put32(u8* p, u32 off, u32 v) { __builtin_memcpy(p + off, &v, 4); }
static inline void putf(u8* p, u32 off, float v) { __builtin_memcpy(p + off, &v, 4); }
static inline void put16(u8* p, u32 off, u16 v) { __builtin_memcpy(p + off, &v, 2); }
static void gen_case(struct Case* c, u32 idx) {
    g_s = idx * 2654435761u + 12345u;
    for (u32 i = 0; i < sizeof c->O; i++) c->O[i] = (u8)rnd();
    int spec = (idx % 8) == 7;
    // the view rows
    for (int r = 0; r < 3; r++)
        for (int k = 0; k < 4; k++) {
            float v = k < 3 ? frange(-1.0f, 1.0f) : (r == 2 ? frange(-60.0f, 5.0f) : frange(-8.0f, 8.0f));
            if (spec) v = special(v);
            putf(c->O, 0x328 + 0x10 * r + 4 * k, v);
        }
    u32 W = 4 + rnd() % 36, H = 4 + rnd() % 36;
    put32(c->O, 0, rnd());
    put16(c->O, 0x5d0, (u16)W); put16(c->O, 0x5d2, (u16)H);
    float fl = frange(0.01f, 2.0f); if (spec) fl = special(fl);
    putf(c->O, 0x5c8, fl);
    putf(c->O, 0x5d4, frange(0.3f, 1.0f) * (float)W); putf(c->O, 0x5d8, frange(0.3f, 1.0f) * (float)H);
    putf(c->O, 0x5dc, (float)W * frange(0.3f, 0.7f)); putf(c->O, 0x5e0, (float)H * frange(0.3f, 0.7f));
    put32(c->O, 0x5c0, W + 1);
    float f6a0 = frange(-5.0f, 10.0f); if ((rnd() % 50) == 0) f6a0 = fbits(0x7fc00000u);
    putf(c->O, 0x6a0, f6a0);
    c->O[0x6df] = (rnd() & 1) ? 1 : (u8)(rnd() % 4);
    // the depth cells
    float base = frange(0.0f, 50.0f);
    for (u32 i = 0; i < (W + 1) * (H + 1); i++) {
        float d = base + frange(-15.0f, 15.0f); if ((rnd() % 200) == 0) d = fbits(0x7fc00000u);
        putf(c->depth, 8 * i, d); c->depth[8 * i + 7] = (u8)rnd();
        c->depth[8 * i + 4] = (u8)rnd();
    }
    // the pyramid
    int top = (int)(rnd() % 5) - 1;   // -1..3
    c->O[0x6da] = (u8)(signed char)top;
    u32 nlev = 4 - (rnd() % 2 == 0 ? (rnd() % 2) : 0);
    put32(c->O, 0x6c0, nlev);
    u32 first = 0;
    for (u32 l = 0; l < 4; l++) {
        u32 sw = (W >> (l + 1)) + 1, sh = (H >> (l + 1)) + 1;
        put16(c->lev, 6 * l, (u16)sw); put16(c->lev, 6 * l + 2, (u16)rnd()); put16(c->lev, 6 * l + 4, (u16)first);
        for (u32 i = 0; i < sw * sh; i++) {
            float fa = base + frange(-20.0f, 10.0f), fb = base + frange(-10.0f, 20.0f);
            if ((rnd() % 200) == 0) fb = fbits(0x7fc00000u);
            putf(c->pyr, 12 * (first + i), fa); putf(c->pyr, 12 * (first + i) + 4, fb);
            c->pyr[12 * (first + i) + 8] = (rnd() % 4) == 0 ? (u8)(rnd() | 1) : (u8)(rnd() & 0xfc);
        }
        first += sw * sh;
    }
    u32 np = first - (rnd() % 3 == 0 ? rnd() % 8 : 0);
    put32(c->O, 0x6b0, np);
    // the box
    for (int k = 0; k < 3; k++) {
        float m = frange(-10.0f, 10.0f), e = frange(0.0f, 4.0f);
        float lo = m - e, hi = m + e;
        if (spec) { lo = special(lo); hi = special(hi); }
        c->box[k] = lo; c->box[4 + k] = hi;
    }
    c->box[3] = frange(-1.0f, 1.0f); c->box[7] = frange(-1.0f, 1.0f);
}
