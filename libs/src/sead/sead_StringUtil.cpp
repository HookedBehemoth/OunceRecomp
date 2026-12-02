#include "sead/sead_StringUtil.h"

namespace sead {

namespace {

constexpr u32 NoDigit = 0xffffffffu;

u32 GetDigit(char c) {
    if (c >= '0' && c <= '9') return static_cast<u32>(c - '0');
    if (c >= 'a' && c <= 'f') return static_cast<u32>(c - 'a') + 10;
    if (c >= 'A' && c <= 'F') return static_cast<u32>(c - 'A') + 10;
    return NoDigit;
}

}  // namespace

bool StringUtil::tryParseS32(s32* pOut, const char* pString) {
    const bool negative = *pString == '-';
    if (negative || *pString == '+') ++pString;
    if (GetDigit(*pString) > 9) return false;

    u32 base = 10;
    if (*pString == '0') {
        base = pString[1] == 'x' ? 16 : pString[1] == 'b' ? 2 : 8;
        if (base != 8) pString += 2;
        if (GetDigit(*pString) >= base) return false;
    }

    // a decimal number has the range of s32, the others of u32
    const u64 limit = base == 10 ? 0x7fffffffu + (negative ? 1u : 0u) : 0xffffffffu;
    u64 value = 0;
    for (u32 digit; (digit = GetDigit(*pString)) < base; ++pString) {
        value = value * base + digit;
        if (value > limit) return false;
    }
    *pOut = static_cast<s32>(negative ? 0u - static_cast<u32>(value) : static_cast<u32>(value));
    return true;
}

}  // namespace sead
