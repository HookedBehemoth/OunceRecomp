#pragma once
// An actor's game parameters: each found by the hash of its name

#include "nn/types.h"

namespace engine {

struct GameParameterObject {
    u8 reserved00[0x150] = {};
    const void* pValue = nullptr;   // +0x150: the settings
};
static_assert(NN_OFFSETOF(GameParameterObject, pValue) == 0x150);

struct GameParameterList {
    struct Entry {
        u32 key = 0;
        u32 reserved04 = 0;
        const GameParameterObject* pObject = nullptr;   // +0x08
    };

    u8 reserved00[8] = {};
    const GameParameterObject* pOwner = nullptr;    // +0x08: without it (or its value) nothing is found
    u8 reserved10[0x10] = {};
    s32 count = 0;                                  // +0x20
    u32 reserved24 = 0;
    const Entry* const* ppEntries = nullptr;        // +0x28: sorted by key

    /// The settings of the name, or null
    const void* Find(u32 key) const {
        if (pOwner == nullptr || pOwner->pValue == nullptr || count == 0) return nullptr;
        s32 high = count - 1;
        s32 low = 0;
        while (low < high) {
            const s32 middle = static_cast<s32>(static_cast<u32>(high + low) >> 1);
            const Entry& entry = *ppEntries[middle];
            if (entry.key == key) return GetValue(entry);
            if (entry.key < key) {
                low = middle + 1;
            } else {
                high = middle - 1;
            }
        }
        return ppEntries[low]->key == key ? GetValue(*ppEntries[low]) : nullptr;
    }

private:
    static const void* GetValue(const Entry& entry) { return entry.pObject != nullptr ? entry.pObject->pValue : nullptr; }
};
static_assert(NN_OFFSETOF(GameParameterList, pOwner) == 0x8);
static_assert(NN_OFFSETOF(GameParameterList, count) == 0x20);
static_assert(NN_OFFSETOF(GameParameterList, ppEntries) == 0x28);

}  // namespace engine
