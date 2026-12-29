#include "cases.h"

inline void* operator new(unsigned long, void* p) noexcept { return p; }

u64* g_pOut;

Shape::Shape(u32 i) : id(i) {}
Shape::~Shape() { Put(id); }
Box::Box(u32 i, f64 width, f64 height) : Shape(i), w(width), h(height) {}
u64 Box::Area(u32 scale) const { return static_cast<u64>(w * h) * scale + id; }
D3 Box::Extent(f32 grow) { w += grow; return {w, h, w * h}; }
X3 Box::Second(u64 a) { return {a + id, tag, static_cast<u64>(w)}; }
Box::~Box() { Put(0xb0cu); }
void* MakeBox(void* pMemory) { return new (pMemory) Box(6, 2.5, 4.0); }
void* SecondOf(void* pBox) { return static_cast<Base2*>(static_cast<Box*>(pBox)); }

Counted::Counted(u32 v) : value(v) { Put(v); }
Counted::Counted(const Counted& other) : value(other.value + 100) { Put(value); }
Counted::~Counted() { Put(value + 1000); }
Counted MakeCounted(Counted a, u32 b) { return Counted(a.value + b); }

u64 VarSum(u32 count, ...) {
    va_list list;
    va_start(list, count);
    u64 sum = 0;
    for (u32 i = 0; i < count; i++) sum = sum * 3 + va_arg(list, u64);
    va_end(list);
    return sum;
}
u64 VarList(const char* pKinds, va_list list) {
    u64 sum = 0;
    for (; *pKinds; pKinds++) {
        switch (*pKinds) {
        case 'i': Put(va_arg(list, s32)); break;
        case 'l': Put(va_arg(list, u64)); break;
        case 'd': Put(va_arg(list, f64)); break;
        case 'q': Put(va_arg(list, u128)); break;
        case 'w': Put(va_arg(list, X2)); break;
        case 'x': Put(va_arg(list, X3)); break;
        case 'h': Put(va_arg(list, D3)); break;
        default: Put(0xbadu);
        }
        sum++;
    }
    return sum;
}
u64 VarForward(const char* pKinds, ...) {
    va_list list, again;
    va_start(list, pKinds);
    va_copy(again, list);
    const u64 a = VarList(pKinds, list), b = VarList(pKinds, again);
    va_end(again);
    va_end(list);
    return a * 100 + b;
}
u64 VarLate(u64 a, u64 b, u64 c, u64 d, u64 e, u64 f, u64 g, f64 h, u32 count, ...) {
    va_list list;
    va_start(list, count);
    u64 sum = a + b * 2 + c * 3 + d * 4 + e * 5 + f * 6 + g * 7 + static_cast<u64>(h);
    for (u32 i = 0; i < count; i++) sum = sum * 5 + (i & 1 ? static_cast<u64>(va_arg(list, f64)) : va_arg(list, u64));
    va_end(list);
    return sum;
}

NOINLINE u64 Fibonacci(u32 n) { return n < 2 ? n : Fibonacci(n - 1) + Fibonacci(n - 2); }
NOINLINE bool IsEven(u32 n) { return n == 0 ? true : IsOdd(n - 1); }
NOINLINE bool IsOdd(u32 n) { return n == 0 ? false : IsEven(n - 1); }
NOINLINE F4 Pass(F4 v) { return {{v.a[3], v.a[2], v.a[1], v.a[0]}}; }
NOINLINE F4 TailHfa(F4 v, u32 depth) { return depth == 0 ? Pass(v) : TailHfa({{v.a[1], v.a[2], v.a[3], v.a[0] + 1}}, depth - 1); }
NOINLINE V2 Pass(V2 v, f32 k) { return {v.b * k, v.a + k}; }
NOINLINE static X3 Large(u64 a, u64 b) { return {a, b, a * b}; }
NOINLINE X3 TailLarge(u64 a) { return Large(a, a + 1); }
NOINLINE D4 Scale(D4 v, f64 k) { for (auto& x : v.a) x.a *= k; return v; }
NOINLINE u64 Identity(u64 x) { return x; }
NOINLINE X2 Untouched(X2 v) { return v; }
NOINLINE f64 Keeps(f64 a, f64 b, u64 c, u64 (*pStep)(u64)) {   // (values that live over calls: x19 to x28, d8 to d15)
    f64 t[6] = {a + b, a - b, a * b, a + 1, b + 1, a * 2};
    u64 w[6] = {c, c + 1, c * 2, c ^ 5, c << 3, c - 7};
    for (int i = 0; i < 6; i++) w[i] += pStep(w[(i + 1) % 6]), t[i] += static_cast<f64>(pStep(static_cast<u64>(i)));
    f64 sum = 0;
    for (int i = 0; i < 6; i++) sum = sum * 2 + t[i] + static_cast<f64>(w[i]);
    return sum;
}
NOINLINE u64 Step(u64 x) { return x * 7 + 3; }
NOINLINE u64 Dispatch(u32 op, u64 a, u64 b) {   // (a jump table)
    switch (op) {
    case 0: return a + b;
    case 1: return Step(a) - b;
    case 2: return a * b + Identity(b);
    case 3: Put(a); return b;
    case 4: return Fibonacci(static_cast<u32>(a & 7));
    case 5: return a << (b & 31);
    case 6: Put(b); return a ^ b;
    case 7: return Step(Step(a));
    case 8: return ~a;
    case 9: return a > b ? a : b;
    default: return 0xdead;
    }
}
NOINLINE static void Fill(u8* p, u32 n, const u8* pIn) { for (u32 i = 0; i < n; i++) p[i] = static_cast<u8>(pIn[i % 7] + i); }
NOINLINE u64 BigFrame(u32 n, const u8* pIn) {   // (a frame above 4 KiB: SP moved in two steps)
    u8 buffer[9000];
    Fill(buffer, sizeof buffer, pIn);
    u64 sum = 0;
    for (u32 i = 0; i < sizeof buffer; i += n) sum = sum * 31 + buffer[i];
    return sum;
}
NOINLINE u64 Dynamic(u32 n) {   // (SP moved by a value, arguments on the stack below it)
    u8* p = static_cast<u8*>(__builtin_alloca(n));
    const u8 in[7] = {1, 2, 3, 4, 5, 6, 7};
    Fill(p, n, in);
    return SumAll(p[0], p[1], p[2], p[3], p[4], p[5], p[6], p[7], p[8], p[9], -1, p[n - 1], {p[n - 2], p[n - 3]}, p[10]);
}
NOINLINE u64 Narrow(s8 a, u8 b, s16 c, u16 d, bool e) { Put(a), Put(b), Put(c), Put(d), Put(e); return static_cast<u64>(a + b + c + d + e); }
NOINLINE s8 NarrowS8(s32 v) { return static_cast<s8>(v); }
NOINLINE u16 NarrowU16(u32 v) { return static_cast<u16>(v); }
NOINLINE bool NarrowBool(u64 v) { return (v & 0x100) != 0; }
NOINLINE u64 SumAll(u64 a0, u64 a1, u64 a2, u64 a3, u64 a4, u64 a5, u64 a6, u64 a7, u8 s0, u16 s1, s32 s2, u64 s3, Q1 s4, u8 s5) {
    u64 h = 0;
    const u64 all[] = {a0, a1, a2, a3, a4, a5, a6, a7, u64(s0), u64(s1), u64(s64(s2)), s3, s4.a, s4.b, u64(s5)};
    for (u64 v : all) h = h * 31 + v;
    return h;
}
NOINLINE f64 SumFractions(f32 a0, f64 a1, f32 a2, f64 a3, f32 a4, f64 a5, f32 a6, f64 a7, f32 s0, f64 s1, f32 s2) {
    return a0 + 2 * a1 + 3 * a2 + 4 * a3 + 5 * a4 + 6 * a5 + 7 * a6 + 8 * a7 + 9 * s0 + 10 * s1 + 11 * s2;
}
NOINLINE u64 Even(u32 a, u128 b, u32 c, Q1 d, u64 e) { Put(b), Put(d); return a + c * 2ul + e * 3; }
NOINLINE u64 Late(u64 a, u64 b, u64 c, u64 d, u64 e, u64 f, u64 g, X2 split, u64 after) { Put(split), Put(after); return a + b + c + d + e + f + g; }
NOINLINE f64 LateHfa(D4 a, D3 b, D2 split, f64 after) { Put(split), Put(after); return a.a[0].a + a.a[3].a * 2 + b.a * 3 + b.c * 4; }
NOINLINE static u64 Triple(u64 x) { return x * 3; }
NOINLINE Unary Choose(u32 which) { return which == 0 ? Step : which == 1 ? Triple : Identity; }

static u64 AddSelf(void* pSelf, u64 a, f64 b) { return *static_cast<u64*>(pSelf) += a + static_cast<u64>(b); }
static u64 ScaleSelf(void* pSelf, u64 a, f64 b) { return static_cast<u64>(static_cast<f64>(*static_cast<u64*>(pSelf)) * b) + a; }
static u64 s_State[2] = {10, 20};
const Handler g_Handlers[] = {{AddSelf, &s_State[0]}, {ScaleSelf, &s_State[1]}, {AddSelf, &s_State[1]}};
const u32 g_HandlerCount = 3;
NOINLINE u64 RunHandlers(const Handler* pHandlers, u32 count, u64 a, f64 b) {
    u64 h = 0;
    for (u32 i = 0; i < count; i++) h = h * 13 + pHandlers[i].pRun(pHandlers[i].pSelf, a + i, b);
    return h;
}

static u64 FromHost(u64 a, f64 b) { Put(a), Put(b); return a * 2 + static_cast<u64>(b); }
NOINLINE u64 CallHost(const HostFunctions& host, u64 seed) {
    Put(host.pSum(seed, 0xfffffff0u, -5, true, 5, 6, 7, 8, 0x80000001u, -300));
    Put(host.pMix(1.5f, 7, 2.25, seed));
    Put(host.pSwap({1, 2, 3}));
    const X3 a{seed, 2, 3};
    Put(host.pLarge(a, {4, 5, 6}));
    Put(host.pFour({{1, 2, 3, 4}}, {5, 6, 7}));
    return host.pBack(FromHost, seed);
}
