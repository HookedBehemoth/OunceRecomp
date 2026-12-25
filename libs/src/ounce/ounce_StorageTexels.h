// Texels in the layout of a texture's storage, all of it, made into rows for the texture's image.
#pragma once

#include <atomic>

#include "nn/types.h"

namespace vk {
class Texture;
}  // namespace vk

namespace ounce {

struct StorageTexelCounts {
    std::atomic<s64> uploads, bytes;
    std::atomic<s64> ns;   // (of making the rows)
};

/// Level 0 into the image (a GPU_TEXELS_* source: vk_list_api.h). False: size is not the storage's, or its layout is not one
/// to make rows of, and nothing is uploaded
bool UploadStorage(u32 source, const vk::Texture& texture, const u8* pStorage, u64 size, StorageTexelCounts& counts);
/// A texture that the game's code made (agl's TextureInfo path), its whole storage's bytes at the guest address (0: none):
/// into its image after its load has made it. One that cannot be uploaded is a logged error and a strict event
void UploadGameMade(const vk::Texture& texture, u64 storage);
/// Texels that the CPU wrote and that could not be uploaded (the texture there, or null): a logged error and a strict event
void ReportNotUploaded(const char* pWhat, u64 address, u64 size, const vk::Texture* pTexture);

}  // namespace ounce
