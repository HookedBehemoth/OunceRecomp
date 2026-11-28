#pragma once

#include "nn/types.h"

namespace nn::util {

inline void CopyMemory(void* pDst, const void* pSrc, usize size) {
    auto* d = static_cast<u8*>(pDst);
    const auto* s = static_cast<const u8*>(pSrc);
    for (usize i = 0; i < size; ++i) {
        d[i] = s[i];
    }
}

inline void FillMemory(void* pDst, u8 value, usize size) {
    auto* d = static_cast<u8*>(pDst);
    for (usize i = 0; i < size; ++i) {
        d[i] = value;
    }
}

}  // namespace nn::util
