#pragma once

#include "nn/types.h"

namespace ounce {

/// Bytes the CPU made in a texture's storage layout, the whole storage at pStorage, made into the host's image of that
/// texture instead of written there: the host's back end never reads a texture's storage. False when the texture store
/// is off (debug.noassets), no texture's whole storage is at pStorage, or its layout is not one to make rows of: nothing
/// was handed over, and the caller writes the storage
bool HandOverStorageTexels(const void* pStorage, const void* pTexels, u64 size);

}  // namespace ounce
