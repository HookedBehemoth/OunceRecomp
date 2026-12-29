#include "cases.h"

#define CASE(name) extern "C" void case_##name([[maybe_unused]] const HostFunctions& host)

CASE(whole_numbers) {
    Put(SumAll(1, 2, 3, 4, 5, 6, 7, 8, 250, 65000, -9, 0x1122334455667788, {11, 12}, 13));
    Put(Identity(0x8877665544332211));
    Put(Untouched({5, 6}));
}
CASE(narrow) {
    Put(Narrow(-100, 200, -30000, 60000, true));
    volatile s32 wide = 0x12345680;   // (the registers' bits above the type's are no part of it)
    Put(Narrow(static_cast<s8>(wide), static_cast<u8>(wide), static_cast<s16>(wide), static_cast<u16>(wide), (wide & 0x80) != 0));
    Put(NarrowS8(wide)), Put(NarrowU16(static_cast<u32>(wide))), Put(NarrowBool(static_cast<u64>(wide)));
    Put(static_cast<s32>(NarrowS8(200)) + 1);
}
CASE(fractions) {
    Put(SumFractions(1, 2, 3, 4, 5, 6, 7, 8, 9.5f, 10.25, 11.125f));
    Put(Scale({{{1}, {2}, {3}, {4}}}, 1.5));
}
CASE(aggregates) {
    Put(Even(1, (static_cast<u128>(2) << 64) | 3, 4, {5, 6}, 7));
    Put(Late(1, 2, 3, 4, 5, 6, 7, {8, 9}, 10));
    Put(LateHfa({{{1}, {2}, {3}, {4}}}, {5, 6, 7}, {8, 9}, 10));
    Put(Pass(F4{{1, 2, 3, 4}}));
    Put(TailHfa({{1, 2, 3, 4}}, 5));
    Put(Pass(V2{{1, 2, 3, 4}, {5, 6, 7, 8}}, 0.5f));
    Put(TailLarge(9));
}
CASE(variadic) {
    Put(VarSum(3, 1ul, 2ul, 3ul));
    Put(VarSum(12, 1ul, 2ul, 3ul, 4ul, 5ul, 6ul, 7ul, 8ul, 9ul, 10ul, 11ul, 12ul));
    Put(VarForward("ildlidqwxh", -3, 4ul, 5.5, 6ul, 7, 8.5, (static_cast<u128>(9) << 64) | 10, X2{11, 12}, X3{13, 14, 15}, D3{16, 17, 18}));
    Put(VarForward("dddddddddhw", 1., 2., 3., 4., 5., 6., 7., 8., 9., D3{10, 11, 12}, X2{13, 14}));
    Put(VarForward("iiiiiiqwl", 1, 2, 3, 4, 5, 6, static_cast<u128>(7), X2{8, 9}, 10ul));
    Put(VarLate(1, 2, 3, 4, 5, 6, 7, 8.0, 4, 9ul, 10.0, 11ul, 12.0));
}
CASE(objects) {
    Box box(3, 4.5, 5.5);
    Shape* volatile pShape = &box;
    Base2* volatile pSecond = &box;
    Put(pShape->Area(2)), Put(pShape->Extent(1.5f)), Put(pSecond->Second(40));
    Base2 plain;
    pSecond = &plain;
    Put(pSecond->Second(41));
    u64 (Shape::*volatile pMember)(u32) const = &Shape::Area;   // (a pointer to a virtual member)
    Put((box.*pMember)(3));
    const Counted made = MakeCounted(Counted(7), 8);
    Put(made.value);
}
CASE(recursion) {
    Put(Fibonacci(12)), Put(IsEven(1001)), Put(IsOdd(1001));
}
CASE(saved) {
    Put(Keeps(1.25, 2.5, 11, Step)), Put(Keeps(3, 4, 5, Choose(1))), Put(Keeps(3, 4, 5, Choose(2)));
}
CASE(pointers) {
    for (u32 i = 0; i < 3; i++) Put(Choose(i)(i + 5));
    Put(RunHandlers(g_Handlers, g_HandlerCount, 3, 1.5));
    Put(RunHandlers(g_Handlers, g_HandlerCount, 4, 2.5));
}
CASE(tables) {
    for (u32 op = 0; op < 12; op++) Put(Dispatch(op, op * 1000 + 7, op + 3));
}
CASE(frames) {
    const u8 in[7] = {9, 8, 7, 6, 5, 4, 3};
    Put(BigFrame(13, in)), Put(Dynamic(40)), Put(Dynamic(1000));
}
CASE(host) { Put(CallHost(host, 21)); }
