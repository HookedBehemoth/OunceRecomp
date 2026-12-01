#pragma once

#include "nn/types.h"
#include "nn/util/util_Hash.h"

namespace sead {

/// sead's CRC-32 hashes (zlib's CRC-32). A context carries a running hash across several calls.
class HashCRC32 {
public:
    struct Context {
        u32 hash = nn::util::Crc32InitialValue;
    };

    static u32 calcHash(const void* pData, u32 size) {
        Context context;
        return calcHashWithContext(&context, pData, size);
    }

    static u32 calcHashWithContext(Context* pContext, const void* pData, u32 size) {
        pContext->hash = nn::util::UpdateCrc32(pContext->hash, pData, size);
        return ~pContext->hash;
    }

    /// The hash of a NUL-terminated string's characters (0 for an empty string).
    static u32 calcStringHash(const char* pString) {
        Context context;
        return calcStringHashWithContext(&context, pString);
    }

    static u32 calcStringHashWithContext(Context* pContext, const char* pString) {
        while (*pString != '\0') {
            pContext->hash = nn::util::UpdateCrc32(pContext->hash, static_cast<u8>(*pString));
            ++pString;
        }
        return ~pContext->hash;
    }
};

}  // namespace sead
