#pragma once

#include "nn/types.h"

namespace nvn {

/// NVNbuffer (0x30 bytes): a GPU buffer object
struct Buffer {
    u8 storage[0x30] = {};

    // nvnBufferGetAddress
    u64 GetAddress() const;
};
static_assert(sizeof(Buffer) == 0x30);

}  // namespace nvn
