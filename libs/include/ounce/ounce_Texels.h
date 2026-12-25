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

enum class TileEvent {
    Loaded,   // its file's texels were written into its memory
    Moved,    // its memory was moved, and a new texture made over it
};
/// A terrain tile's texture over its memory, which holds its file's texels: they go into its image; of a moved one only
/// when nothing else is in the image yet (what the GPU drew is not in the memory)
void HandOverTile(const agl::TextureData& tile, TileEvent event);
struct TileCounts {
    s64 loaded, moved, bytes, refused;
    f64 milliseconds;
};
TileCounts GetTileCounts();

}  // namespace ounce
