// Prepared assets: the texture store of
// ounce tool textures (index.bin and pack_NNN.bin, mapped; ounce/tex/src/store.rs describes the format) and the content of
// the host's loads (vk::FindContent), which the texture's making passes to vk_image. An asset
// texture's image is made in the record's format when the texture is initialized, keyed by the record's content, and
// filled from the packs on the initializing thread (its uploads, sent at once with their own timeline values): so before
// the texture is registered, and so before any list can draw it. A texture whose load found no record ends
// the run. No conversion, no ASTC, no block-linear code: the store holds the Vulkan layout.
#pragma once

#include <cstdint>

#include "vk/vk_Assets.h"
#include "vk_internal.h"

namespace vk {

struct Image;

/// What an image of a record needs
struct AssetDesc {
    uint64_t key = 0;   // (the content: the record's content hash and descriptor)
    VkFormat format = VK_FORMAT_UNDEFINED;
    VkImageViewType view = VK_IMAGE_VIEW_TYPE_2D;
    uint32_t width = 1, height = 1, layers = 1, mips = 1, bpb = 0, bw = 1, bh = 1;
    uint8_t map[4] = {};
};

/// A texture is made of the content: fatal for one that the store should have and has not, or has in another shape
void assets_check(const vk::Texture& t, const vk::TextureContent& content, const char* maker);
/// The image description of a record (its number + 1)
bool assets_desc(uint32_t rec, AssetDesc& d);
/// The record's texels into im (made by the caller in its format, layout undefined): moved to GENERAL and filled by this
/// thread's uploads
void assets_fill(Image& im, uint32_t rec);
/// The record's name (logs)
const char* assets_name(uint32_t rec, uint32_t* len);

/// An upload was sent (vk_image: the region uploads; source W_* bit), for the counters a frame and by thread
void assets_note_upload(uint8_t source, uint64_t bytes, int64_t ns);
/// A present (the Presentation Thread): the load's end found, the debug checks run
void assets_present(uint64_t present);

}  // namespace vk
