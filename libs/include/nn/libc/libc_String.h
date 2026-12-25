#pragma once

#include "engine/engine_Boundary.h"
#include "nn/types.h"

/// The C library's functions that the game calls most, done by the PC's
namespace nn::libc {

/// The two may overlap in both
GUEST_REPLACE_SDK(memcpy) u8* CopyMemory(u8* pOut, const u8* pIn, u64 size);
GUEST_REPLACE_SDK(memmove) u8* MoveMemory(u8* pOut, const u8* pIn, u64 size);
GUEST_REPLACE_SDK(memset) u8* FillMemory(u8* pOut, s32 value, u64 size);
/// The difference of the first two bytes that differ, as the SDK's
GUEST_REPLACE_SDK(memcmp) s32 CompareMemory(const u8* pLeft, const u8* pRight, u64 size);
GUEST_REPLACE_SDK(strlen) u64 GetLength(const char* pText);
GUEST_REPLACE_SDK(strcmp) s32 CompareText(const char* pLeft, const char* pRight);

}  // namespace nn::libc
