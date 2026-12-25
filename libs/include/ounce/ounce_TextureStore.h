#pragma once

#include "nn/types.h"

/// The host's textures: made of the prepared store (ounce tool textures) when the game loads one, and followed through
/// agl's cache, moves and end. What agl and nn::gfx tell the host is declared there (agl_TextureData.h, "the host's
/// texture events"; nn::gfx::OnFileTextureInitialize)
namespace ounce {

/// Whether textures come from the store (debug.noassets: no). The first call opens it
bool IsTextureStoreOn();

/// agl's texture manager's textures, in the log's words
struct TextureEventCounts {
    s64 created, aliases, moved, cached, takenBack, destroyed, inCache, unknown;
};
TextureEventCounts GetTextureEventCounts();
/// A texture of the manager's made (with texels, or as an alias of another)
void NoteTextureMade(const void* pData, bool isAlias);

/// The texture heap's compaction, by page
struct HeapCopyCounts {
    s64 blocks, bytes, copiedPages, leftPages, releasedPages, zeroedPages, checkedBlocks, badBlocks;
};
HeapCopyCounts GetHeapCopyCounts();

}  // namespace ounce
