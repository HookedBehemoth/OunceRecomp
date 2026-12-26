#pragma once

#include "nn/types.h"

namespace agl {
struct TextureDataUnit;
}

/// The host's textures: made of the prepared store (ounce tool textures) when the game loads one, and followed through
/// agl's cache, moves and end. What agl and nn::gfx tell the host is declared there (agl_TextureData.h, "the host's
/// texture events"; nn::gfx::OnFileTextureInitialize)
namespace ounce {

/// agl's texture manager's textures, in the log's words
struct TextureEventCounts {
    s64 created, aliases, moved, cached, takenBack, destroyed, inCache, unknown;
};
TextureEventCounts GetTextureEventCounts();
/// A texture of the manager's made (with texels, or as an alias of another)
void NoteTextureMade(agl::TextureDataUnit& data, bool isAlias);

/// The terrain's stream heaps' compaction, by page
struct HeapCopyCounts {
    s64 blocks, bytes, copiedPages, leftPages, releasedPages, zeroedPages;
};
HeapCopyCounts GetHeapCopyCounts();

}  // namespace ounce
