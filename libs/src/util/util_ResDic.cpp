#include <cstring>

#include "nn/util/util_ResDic.h"

namespace nn::util {

namespace {

u32 GetKeyBit(const char* pKey, u32 length, s32 refBit) {
    const u32 fromEnd = static_cast<u32>(refBit >> 3);
    if (fromEnd >= length) return 0;
    return (static_cast<u8>(pKey[length - 1 - fromEnd]) >> (refBit & 7)) & 1u;
}

}  // namespace

s32 ResDic::FindIndex(const char* pKey, u32 length) const {
    const Entry* pParent = &entries[0];
    const Entry* pEntry = &entries[pParent->children[0]];
    while (pParent->refBit < pEntry->refBit) {
        pParent = pEntry;
        pEntry = &entries[pEntry->children[GetKeyBit(pKey, length, pEntry->refBit)]];
    }
    if (pEntry == &entries[0]) return Npos;
    if (pEntry->pKey->length != length || std::memcmp(pEntry->pKey->text, pKey, length) != 0) return Npos;
    return static_cast<s32>(pEntry - entries) - 1;
}

}  // namespace nn::util
