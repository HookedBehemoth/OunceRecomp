#pragma once

using s8 = __INT8_TYPE__;
using s16 = __INT16_TYPE__;
using s32 = __INT32_TYPE__;
using s64 = __INT64_TYPE__;

using u8 = __UINT8_TYPE__;
using u16 = __UINT16_TYPE__;
using u32 = __UINT32_TYPE__;
using u64 = __UINT64_TYPE__;

using f32 = float;
using f64 = double;

using usize = __SIZE_TYPE__;
using isize = __PTRDIFF_TYPE__;
using uptr = __UINTPTR_TYPE__;
using sptr = __INTPTR_TYPE__;

#define NN_OFFSETOF(type, member) __builtin_offsetof(type, member)

// The game's ABI (Itanium's) where MSVC's lays a class out otherwise; nothing on Linux.
// NN_TAIL_OPEN_BEGIN / _END around a class whose derived classes' fields start in its tail padding (a class with member
// initializers): MSVC's ABI starts them after the padding, so there the class is packed to the end of its fields, which
// have no padding between them (the classes' offset asserts hold it). NN_TAIL_OPEN_SIZEOF is such a class's size as the
// game has it, with the padding (the class holds a pointer).
// NN_EMPTY_BASES on a class with more than one empty base: MSVC's ABI gives each but the first a byte.
// NN_MAY_BE_UNDEFINED on the declaration of a name of the game's image that a program without the image (a test) leaves
// null. Windows' linker takes such a declaration in two objects for two definitions, so there every program defines it.
#ifdef _WIN32
#define NN_MAY_BE_UNDEFINED
#define NN_TAIL_OPEN_BEGIN _Pragma("pack(push, 1)")
#define NN_TAIL_OPEN_END _Pragma("pack(pop)")
#define NN_TAIL_OPEN_SIZEOF(type) ((sizeof(type) + 7) & ~usize(7))
#define NN_EMPTY_BASES __declspec(empty_bases)
#else
#define NN_MAY_BE_UNDEFINED __attribute__((weak))
#define NN_TAIL_OPEN_BEGIN
#define NN_TAIL_OPEN_END
#define NN_TAIL_OPEN_SIZEOF(type) sizeof(type)
#define NN_EMPTY_BASES
#endif

static_assert(sizeof(s8) == 1 && sizeof(u8) == 1);
static_assert(sizeof(s16) == 2 && sizeof(u16) == 2);
static_assert(sizeof(s32) == 4 && sizeof(u32) == 4);
static_assert(sizeof(s64) == 8 && sizeof(u64) == 8);
static_assert(sizeof(f32) == 4 && sizeof(f64) == 8);
