#pragma once

#include "nn/types.h"

namespace nn::util {

/// A string of a resource file: its length, then its text
struct ResString {
    u16 length;
    char text[1];
};

/// A resource file's dictionary: a Patricia tree over the keys' bits, counted from the key's last byte
struct ResDic {
    struct Entry {
        s32 refBit = 0;                   // +0x00
        u16 children[2] = {};             // +0x04: the next entry for a 0 / 1 bit
        const ResString* pKey = nullptr;  // +0x08
    };
    static constexpr s32 Npos = -1;

    u32 signature = 0;                    // +0x00
    s32 count = 0;                        // +0x04
    Entry entries[1];                     // +0x08: the root, then one per key

    /// The key's index, or Npos
    s32 FindIndex(const char* pKey, u32 length) const;
    /// The tree over the entries' keys (the root's key, the empty one, and the others set): nn::util::ResDic::Build
    void Build();
};
static_assert(sizeof(ResDic::Entry) == 0x10);
static_assert(NN_OFFSETOF(ResDic, entries) == 0x08);

}  // namespace nn::util
