#pragma once

#include "nn/types.h"

namespace agl {
struct TextureData;
}
namespace tera {
struct ResourceData;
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
    Loaded,   // its file's texels were written into its memory since the last texture over it
    Kept,     // a new texture over memory that was there before: the tile was moved, or taken back after its release
};
/// A file's texels were written into a tile's memory (pTile: its data, by address alone): until the tile's next texture is
/// made, which takes the mark. A mark left by a tile that went before it had a texture is harmless to another tile whose data
/// comes to the same address: a tile's first texture takes any mark, and one without a file's texels hands nothing over
/// then (its load flags say so until the polish draws into it, which needs that first texture)
void MarkTileWritten(const tera::ResourceData* pTile);
/// Whether they were since the tile's last texture; the mark goes
bool TakeTileWritten(const tera::ResourceData* pTile);
/// A terrain tile's texture over its memory. Of a loaded one the memory's bytes go into its image, whatever that held; of a
/// kept one only when nothing is in the image yet: what the GPU drew into a tile is in its image and never in its memory
void HandOverTile(const agl::TextureData& tile, TileEvent event);
struct TileCounts {
    s64 loaded, kept, bytes, refused;
    f64 milliseconds;
};
TileCounts GetTileCounts();

}  // namespace ounce
