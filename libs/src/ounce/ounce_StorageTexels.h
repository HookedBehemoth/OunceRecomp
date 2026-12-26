// Texels in the layout of a texture's storage, all of it, made into rows for the texture's image.
#pragma once

#include <atomic>

#include "nn/types.h"

namespace vk {
class Texture;
enum class TexelSource : u32;
}  // namespace vk

namespace ounce {

struct StorageTexelCounts {
    std::atomic<s64> uploads, bytes;
    std::atomic<s64> ns;   // (of making the rows)
};

/// Level 0 into the image (vk_Assets.h). False: size is not the storage's, or its layout is not one
/// to make rows of, and nothing is uploaded
bool UploadStorage(vk::TexelSource source, const vk::Texture& texture, const u8* pStorage, u64 size, StorageTexelCounts& counts);
/// A texture that the game's code made (agl's TextureInfo path), its whole storage's bytes at the guest address (0: none):
/// into its image after its load has made it. Fatal when it cannot be
void UploadGameMade(const vk::Texture& texture, u64 storage);

}  // namespace ounce
