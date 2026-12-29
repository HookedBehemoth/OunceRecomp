#pragma once
#include <stdarg.h>

#include "abi.h"

// What callers.cpp calls and callees.cpp defines, two files that two compilers may make
struct Shape {
    explicit Shape(u32 id);
    virtual u64 Area(u32 scale) const = 0;
    virtual D3 Extent(f32 grow) = 0;
    virtual ~Shape();
    u32 id;
};
struct Base2 {
    virtual X3 Second(u64 a) { return {a, tag, 1}; }
    u64 tag = 77;
};
struct Box : Shape, Base2 {
    Box(u32 id, f64 w, f64 h);
    u64 Area(u32 scale) const override;
    D3 Extent(f32 grow) override;
    X3 Second(u64 a) override;   // (called through Base2: a thunk moves the object)
    ~Box() override;
    f64 w, h;
};
/// Not trivially copyable: passed by address, returned through x8 whatever its size
struct Counted {
    explicit Counted(u32 v);
    Counted(const Counted& other);
    ~Counted();
    u32 value;
};

/// (for the host's calls of virtual functions: a Box in the memory, and its second base)
void* MakeBox(void* pMemory);
void* SecondOf(void* pBox);

u64 VarSum(u32 count, ...);
u64 VarList(const char* pKinds, va_list list);
u64 VarForward(const char* pKinds, ...);
u64 VarLate(u64, u64, u64, u64, u64, u64, u64, f64, u32 count, ...);
Counted MakeCounted(Counted a, u32 b);
u64 Fibonacci(u32 n);
bool IsEven(u32 n);
bool IsOdd(u32 n);
F4 Pass(F4 v);
F4 TailHfa(F4 v, u32 depth);
V2 Pass(V2 v, f32 k);
X3 TailLarge(u64 a);
D4 Scale(D4 v, f64 k);
u64 Identity(u64 x);
X2 Untouched(X2 v);
f64 Keeps(f64 a, f64 b, u64 c, u64 (*pStep)(u64));
u64 Step(u64 x);
u64 Dispatch(u32 op, u64 a, u64 b);
u64 BigFrame(u32 n, const u8* pIn);
u64 Dynamic(u32 n);
u64 Narrow(s8 a, u8 b, s16 c, u16 d, bool e);
s8 NarrowS8(s32 v);
u16 NarrowU16(u32 v);
bool NarrowBool(u64 v);
u64 SumAll(u64 a0, u64 a1, u64 a2, u64 a3, u64 a4, u64 a5, u64 a6, u64 a7, u8 s0, u16 s1, s32 s2, u64 s3, Q1 s4, u8 s5);
f64 SumFractions(f32 a0, f64 a1, f32 a2, f64 a3, f32 a4, f64 a5, f32 a6, f64 a7, f32 s0, f64 s1, f32 s2);
u64 Even(u32 a, u128 b, u32 c, Q1 d, u64 e);
u64 Late(u64, u64, u64, u64, u64, u64, u64, X2 split, u64 after);
f64 LateHfa(D4 a, D3 b, D2 split, f64 after);
using Unary = u64 (*)(u64);
Unary Choose(u32 which);
struct Handler { u64 (*pRun)(void* pSelf, u64 a, f64 b); void* pSelf; };
u64 RunHandlers(const Handler* pHandlers, u32 count, u64 a, f64 b);
extern const Handler g_Handlers[];
extern const u32 g_HandlerCount;
u64 CallHost(const HostFunctions& host, u64 seed);
