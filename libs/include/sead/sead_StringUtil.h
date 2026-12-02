#pragma once

#include "nn/types.h"

namespace sead {

class StringUtil {
public:
    /// The number a string starts with: a sign, then decimal digits; digits after a leading 0 are octal, after 0x
    /// hexadecimal, after 0b binary. False without a digit or when the number does not fit.
    static bool tryParseS32(s32* pOut, const char* pString);
};

}  // namespace sead
