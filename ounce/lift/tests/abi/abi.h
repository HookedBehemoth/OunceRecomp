#pragma once
// The guest's and the host's common part of tests/abi.rs: the types that calls pass and what a case writes. The same files
// are compiled for AArch64, lifted and run, and compiled for the host as they are: both must write the same numbers
using u8 = unsigned char;
using s8 = signed char;
using u16 = unsigned short;
using s16 = short;
using u32 = unsigned int;
using s32 = int;
using u64 = unsigned long;
using s64 = long;
using f32 = float;
using f64 = double;
using u128 = unsigned __int128;
using v4f = f32 __attribute__((vector_size(16)));
using v2u = u64 __attribute__((vector_size(16)));

struct B1 { u8 a; };
struct B3 { u8 a[3]; };
struct W2 { u32 a, b; };
struct W3 { u32 a, b, c; };
struct X2 { u64 a; u32 b; };
struct alignas(16) Q1 { u64 a, b; };
struct X3 { u64 a, b, c; };                // above 16 bytes: by a copy's address, returned through x8
struct F1 { f32 a; };
struct F2 { f32 a, b; };
struct F3 { f32 a, b, c; };
struct F4 { f32 a[4]; };
struct D2 { f64 a, b; };
struct D3 { f64 a, b, c; };
struct D4 { struct { f64 a; } a[4]; };     // (nested: homogeneous all the same)
struct V2 { v4f a, b; };
struct FU { f32 a; u32 b; };               // (not homogeneous: general registers)
struct DU { f64 a; u64 b; };
struct F5 { f32 a[5]; };                   // (five members: memory)

/// Where the running case writes. The host's functions that lifted code calls, or that call it, write where the lifted code
/// does (abi.rs compiles them with HOST_SIDE): the same functions, of another name
#ifdef HOST_SIDE
extern u64** g_ppGuestOut;
#define g_pOut (*g_ppGuestOut)
inline namespace host_side {
#else
extern u64* g_pOut;
#endif

inline u64 Bits(f32 v) { return __builtin_bit_cast(u32, v); }
inline u64 Bits(f64 v) { return __builtin_bit_cast(u64, v); }
inline void Put(u64 v) { *g_pOut++ = v; }
#define PUT_WHOLE(T) inline void Put(T v) { Put(static_cast<u64>(static_cast<s64>(v))); }
PUT_WHOLE(bool) PUT_WHOLE(u8) PUT_WHOLE(s8) PUT_WHOLE(u16) PUT_WHOLE(s16) PUT_WHOLE(u32) PUT_WHOLE(s32) PUT_WHOLE(s64)
inline void Put(f32 v) { Put(Bits(v)); }
inline void Put(f64 v) { Put(Bits(v)); }
inline void Put(u128 v) { Put(static_cast<u64>(v)), Put(static_cast<u64>(v >> 64)); }
inline void Put(v4f v) { for (int i = 0; i < 4; i++) Put(v[i]); }
inline void Put(v2u v) { Put(v[0]), Put(v[1]); }
inline void Put(const B1& v) { Put(v.a); }
inline void Put(const B3& v) { Put(v.a[0]), Put(v.a[1]), Put(v.a[2]); }
inline void Put(const W2& v) { Put(v.a), Put(v.b); }
inline void Put(const W3& v) { Put(v.a), Put(v.b), Put(v.c); }
inline void Put(const X2& v) { Put(v.a), Put(v.b); }
inline void Put(const Q1& v) { Put(v.a), Put(v.b); }
inline void Put(const X3& v) { Put(v.a), Put(v.b), Put(v.c); }
inline void Put(const F1& v) { Put(v.a); }
inline void Put(const F2& v) { Put(v.a), Put(v.b); }
inline void Put(const F3& v) { Put(v.a), Put(v.b), Put(v.c); }
inline void Put(const F4& v) { for (f32 x : v.a) Put(x); }
inline void Put(const D2& v) { Put(v.a), Put(v.b); }
inline void Put(const D3& v) { Put(v.a), Put(v.b), Put(v.c); }
inline void Put(const D4& v) { for (const auto& x : v.a) Put(x.a); }
inline void Put(const V2& v) { Put(v.a), Put(v.b); }
inline void Put(const FU& v) { Put(v.a), Put(v.b); }
inline void Put(const DU& v) { Put(v.a), Put(v.b); }
inline void Put(const F5& v) { for (f32 x : v.a) Put(x); }
inline void Put(u64* p) { Put(*p); }
#ifdef HOST_SIDE
}
#endif

/// The host's functions that a case calls by their pointers (host.cpp), as the guest's C++ declares them
struct HostFunctions {
    u64 (*pSum)(u64, u32, s8, bool, u64, u64, u64, u64, u32, s16);   // the last two on the stack
    f64 (*pMix)(f32, u32, f64, u64);
    W3 (*pSwap)(W3);                                                  // x0 and x1 both ways
    X3 (*pLarge)(const X3&, X3);                                      // through x8
    f64 (*pFour)(F4, D3);                                             // s0-s3, d4-d6
    u64 (*pBack)(u64 (*)(u64, f64), u64);                             // calls the guest's function that it is given
};

#define NOINLINE [[gnu::noinline]]
