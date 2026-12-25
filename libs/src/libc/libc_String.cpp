#include "nn/libc/libc_String.h"

#include <cstring>

namespace nn::libc {

u8* CopyMemory(u8* pOut, const u8* pIn, u64 size) { return MoveMemory(pOut, pIn, size); }
// (a size of 0 with a null pointer is the game's right)
u8* MoveMemory(u8* pOut, const u8* pIn, u64 size) {
    if (size != 0) std::memmove(pOut, pIn, size);
    return pOut;
}
u8* FillMemory(u8* pOut, s32 value, u64 size) {
    if (size != 0) std::memset(pOut, value, size);
    return pOut;
}
s32 CompareMemory(const u8* pLeft, const u8* pRight, u64 size) {
    if (size == 0 || std::memcmp(pLeft, pRight, size) == 0) return 0;
    while (*pLeft == *pRight) ++pLeft, ++pRight;
    return s32{*pLeft} - s32{*pRight};
}
u64 GetLength(const char* pText) { return std::strlen(pText); }
s32 CompareText(const char* pLeft, const char* pRight) {
    if (std::strcmp(pLeft, pRight) == 0) return 0;
    while (*pLeft == *pRight) ++pLeft, ++pRight;
    return s32{static_cast<u8>(*pLeft)} - s32{static_cast<u8>(*pRight)};
}

}  // namespace nn::libc
