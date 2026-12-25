#pragma once

#include "nn/types.h"

namespace agl {
struct TextureData;
}

namespace ounce {

/// Bytes in the layout of a texture's storage, all of it, made into the host's image of the texture: the host's back end
/// never reads a texture's storage. False when the texture store is off (debug.noassets), the texture is not registered,
/// or its layout is not one to make rows of: nothing was handed over
bool HandOverStorageTexels(const agl::TextureData& texture, const void* pTexels, u64 size);
/// The same of the storage itself, which the CPU has written; one that cannot be handed over is a logged error and a
/// strict event
void HandOverWrittenStorage(const agl::TextureData& texture);

}  // namespace ounce
