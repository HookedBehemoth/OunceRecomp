#include <cstring>

#include "nn/util/util_ResDic.h"

namespace nn::util {

namespace {

u32 GetKeyBit(const char* pKey, u32 length, s32 refBit) {
    const u32 fromEnd = static_cast<u32>(refBit >> 3);
    if (fromEnd >= length) return 0;
    return (static_cast<u8>(pKey[length - 1 - fromEnd]) >> (refBit & 7)) & 1u;
}

constexpr ResString EmptyKey{0, {'\0'}};

/// The lowest bit that differs between two keys (counted as GetKeyBit counts them)
s32 FirstDifferentBit(const ResString& a, const ResString& b) {
    const u32 longest = a.length > b.length ? a.length : b.length;
    for (s32 bit = 0; bit < static_cast<s32>(longest * 8); ++bit) {
        if (GetKeyBit(a.text, a.length, bit) != GetKeyBit(b.text, b.length, bit)) return bit;
    }
    return -1;
}

}  // namespace

void ResDic::Build() {
    Entry& root = entries[0];
    root.refBit = Npos;
    root.children[0] = 0;
    root.children[1] = 0;
    for (s32 index = 1; index <= count; ++index) {
        Entry& entry = entries[index];
        const ResString& key = *entry.pKey;
        // the entry the key leads to now
        const Entry* pParent = &root;
        const Entry* pFound = &entries[root.children[0]];
        while (pParent->refBit < pFound->refBit) {
            pParent = pFound;
            pFound = &entries[pFound->children[GetKeyBit(key.text, key.length, pFound->refBit)]];
        }
        const s32 bit = FirstDifferentBit(key, pFound->pKey != nullptr ? *pFound->pKey : EmptyKey);
        // its place: below the last entry that tests a lower bit
        Entry* pAbove = &root;
        u16 below = root.children[0];
        while (pAbove->refBit < entries[below].refBit && entries[below].refBit < bit) {
            pAbove = &entries[below];
            below = pAbove->children[GetKeyBit(key.text, key.length, pAbove->refBit)];
        }
        entry.refBit = bit;
        const u32 side = GetKeyBit(key.text, key.length, bit);
        entry.children[side] = static_cast<u16>(index);
        entry.children[side ^ 1] = below;
        pAbove->children[pAbove == &root ? 0 : GetKeyBit(key.text, key.length, pAbove->refBit)] = static_cast<u16>(index);
    }
}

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
