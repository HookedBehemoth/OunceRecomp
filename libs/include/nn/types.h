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

static_assert(sizeof(s8) == 1 && sizeof(u8) == 1);
static_assert(sizeof(s16) == 2 && sizeof(u16) == 2);
static_assert(sizeof(s32) == 4 && sizeof(u32) == 4);
static_assert(sizeof(s64) == 8 && sizeof(u64) == 8);
static_assert(sizeof(f32) == 4 && sizeof(f64) == 8);
