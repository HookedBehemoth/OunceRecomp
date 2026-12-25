// One image per NVN texture: made when the texture is initialized (or registered, if it was not seen first), never at a
// draw; kept by its storage and shape, so a texture the game initializes again every frame over the same storage (the
// transient targets) keeps its image. An image lives while a texture is initialized over it, and 8 presents more. The
// transient targets' images are bound in one device allocation at their storage offsets (the transient pool) and are
// kept as objects up to a bound. Every image lives in VK_IMAGE_LAYOUT_GENERAL. An ASTC texture's image is in the
// texture store's format for it (BC7), loaded or made by the game. A texture with no image this GPU can hold (a format
// with no Vulkan twin, a size the driver refuses) gets the placeholder, counted and named; a buffer texture gets
// nothing. An image's texels come only from the texture store, a game patch's upload, or the GPU's own writes
// (rendering, copies, clears): a texture the store has no record of and one with packaged data that is not the store's
// are errors (named by the guest's call of nvnTextureInitialize, and strict events), with no image. The back end never
// reads texture storage; the CPU's writes into it, which no image gets, are found with debug.texwatch.
#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>
#include <unordered_map>
#include <vector>

#include "vk_internal.h"

namespace hsd {

// ---- formats (vk_formats.cpp) ----
struct FormatInfo {
    VkFormat format;
    int block_w, block_h;
};
FormatInfo vk_format(int nvn_format);
bool nvn_astc(int nvn_format);   // (its image is BC7, the game's bytes ASTC: they never go into it)
bool is_depth_format(VkFormat f);
bool has_stencil(VkFormat f);
const char* format_name(VkFormat f);   // (without VK_FORMAT_: R16G16B16A16_SFLOAT)
int nvn_block_size(int format, int* bw, int* bh);

struct Image {
    VkImage image = VK_NULL_HANDLE;
    Mem* mem = nullptr;
    VkFormat format = VK_FORMAT_UNDEFINED;
    VkImageType type = VK_IMAGE_TYPE_2D;
    VkImageAspectFlags aspect = VK_IMAGE_ASPECT_COLOR_BIT;
    VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT;
    uint32_t width = 1, height = 1, depth = 1, levels = 1, layers = 1;
    int nvn_format = 0, bpb = 0, bw = 1, bh = 1;
    uint64_t gpu = 0;
    vk::TextureShape desc{};   // (an image of its own memory: the texture it was made for)
    uint64_t span = 0;   // (an image of its own memory: its texture's storage bytes from gpu)
    bool held = false;   // (dead, kept for its storage's content: vk_image.cpp kHeldBytes)
    uint32_t id = 0;
    bool placeholder = false;
    bool compressed = false;
    bool storage = false;   // (made with STORAGE usage: the pools' storage bindings hold views of it)
    bool block_views = false;   // (a compressed image the GPU writes: uncompressed views of its blocks are attachments)
    std::atomic<uint8_t> written{0};   // (W_* bits: what has written it)
    // an image of a prepared texture (vk_assets): made in the store's format, shared by every texture of the
    // same content, filled once by the thread that made it (fill: 0 not an asset, 1 being filled, 2 filled, 3 failed)
    uint32_t asset = 0;                // (its texture record + 1)
    std::atomic<uint8_t> fill{0};
    VkImageViewType asset_view = VK_IMAGE_VIEW_TYPE_2D;
    uint8_t chan_map[4] = {VK_COMPONENT_SWIZZLE_R, VK_COMPONENT_SWIZZLE_G, VK_COMPONENT_SWIZZLE_B, VK_COMPONENT_SWIZZLE_A};
    bool no_content = false;
    bool no_data = false;              // (a texture loaded with no data and in no BNTX: what writes it is counted)           // (a texture whose texels were not given: terrain not converted; drawn as the placeholder)
    // (lifetime: the live NVN textures over it; images_mu held)
    int refs = 0;
    int cached_refs = 0;
    // (the transient pool, docs/direct/transient-pool.md) an image bound in the pool's one allocation at its texture's
    // storage offset: it shares memory with every other image whose range overlaps its own, and only the range's owner
    // (the last one claimed: its texture initialized, or given out by the game's allocator) has defined content. A claim
    // by an image that is not the owner discards and clears it (init_image) and ends the others' ownership.
    bool pooled = false;
    uint64_t pool_off = 0, pool_size = 0;
    std::atomic<bool> owner{false};
    std::atomic<uint64_t> claimed{0};   // (the present of its last claim)
    bool prune = false;                 // (image_sweep: over the cache's bound, destroyed when the GPU is done with it)
    uint64_t dead_present = 0, dead_value = 0;
    bool in_dying = false;   // (an entry of vk_image.cpp's `dying`: at most one, also when it is revived and dies again)
    std::mutex views_mu;
    std::unordered_map<uint64_t, VkImageView> views;   // (attachment views)
    /// (the pools' set) the sampled and storage views its texture ids' entries hold: made once each, destroyed with it
    struct PoolView {
        VkImageViewType type;
        VkFormat format;
        VkComponentMapping components;
        VkImageSubresourceRange range;
        VkImageUsageFlags usage;
        VkImageView view;
    };
    std::vector<PoolView> pool_views;
};
enum : uint8_t { W_ATTACHMENT = 1, W_COPY = 2, W_TEXELS = 4, W_CLEAR = 8, W_STORE = 16, W_TERRAIN = 32, W_GLYPH = 64 };

/// The image of a texture that is made, with a count for it (null: none, and the placeholder); the count goes with the
/// texture's end
Image* image_texture_created(const vk::Texture* t, const char* maker);
void image_texture_released(const vk::Texture* t);
/// (the transient pool) The host names the pool's range of storage addresses, once (gpu_transient_pool): the device memory
/// is allocated here. false: not made (logged)
bool image_pool_range(uint64_t lo, uint64_t hi);
/// The bytes of the slot at storage address gpu, for the texture initialized there next (gpu_transient_slot)
void image_pool_slot(uint64_t gpu, uint64_t cap);
/// What an image of a texture of this description needs in the pool: bytes and alignment (0: no image of it)
uint64_t image_need(const vk::TextureShape& d, uint64_t* align);
/// The game's allocator gave the target t out (vk::TargetGiven): its image claims its range if it is not the owner
void image_target_given(const vk::Texture* t);
/// (diagnosis: 1 an image in the pool that is not its range's owner: its content is another target's)
bool image_stale(const Image* im);
void image_stale_bound();   // (a draw bound one: counted for the pool's line)
void image_texture_cached(const vk::Texture* t, bool cached);   // agl's LRU cache: counted on the image
int64_t image_dying_bytes();   // (the bytes of images waiting to be destroyed)
void image_texture_registered(const vk::Texture* t);
/// The image of an NVN texture (the placeholder when it has none this GPU can hold; null: a buffer texture or none made)
Image* image_find(const vk::Texture* t);
/// (logs) what t's image is keyed by: its kind and its asset link
void image_key_describe(const vk::Texture* t, char* out, size_t cap);
/// A view of one level and layer (a 3D image's slice) as an attachment, in the view's format; null when none can be
/// made (a compressed format, a level or layer outside the image)
VkImageView image_attachment_view(Image* im, int nvn_format, uint32_t level, uint32_t layer, VkFormat* format_out);
/// (the pools' set) A view of im as vi describes it (its image, type, format, swizzle and range), for `usage`: the image's
/// own, made the first time; null when none can be made. It lives as long as the image
VkImageView image_pool_view(Image* im, const VkImageViewCreateInfo& vi, VkImageUsageFlags usage);
/// The format of a view of t (its view's, or its own)
int image_view_format(const vk::Texture* t, const vk::TextureView* v);
/// A sampled view's format for an ASTC NVN format: the image's own (the store's BC7, BC5 for a normal map, or an older
/// store's choice), in its sRGB or UNORM twin as the NVN format says
VkFormat image_astc_view_format(const Image* im, int nvn_format);
/// WriteTexels: the linear texels copied into the image at the call (the calling thread's upload, sent at once)
void image_write_texels(const vk::Texture* t, unsigned level, unsigned layer0, const NVNcopyRegion* r, const uint8_t* src,
                        uint64_t row, uint64_t img);
/// The same for texels a game patch gives (W_TERRAIN, W_GLYPH: vk::UploadTexels); false: skipped (no image, outside it)
bool image_upload_region(const vk::Texture* t, unsigned level, unsigned layer0, const NVNcopyRegion* r, const uint8_t* src,
                         uint64_t row, uint64_t img, uint8_t source);
/// A view's swizzle on an image: the guest's (R..A, ZERO, ONE as VkComponentSwizzle) composed with an asset
/// image's channel map (final[c] = map[guest[c] - R]); identity map for every other image
VkComponentMapping image_swizzle(const Image* im, VkComponentMapping guest);
/// An extra reference on an image (a check reading it back), dropped by image_unhold
void image_hold(Image* im);
void image_unhold(Image* im);
/// Images whose textures are all gone for a while, and done on the GPU, destroyed (the Presentation Thread, at a present)
void image_sweep(uint64_t present);
void image_stats(char* out, size_t cap);
void image_pool_stats(char* out, size_t cap);   // (the transient pool's line of the 600-present block)

// ---- one side of a copy (vk_image.cpp): a level, its layers or slices, and a region in texels ----
struct Sub {
    Image* im = nullptr;
    VkImageAspectFlags aspect = 0;
    uint32_t level = 0, layer = 0, layers = 1;
    int32_t x = 0, y = 0, z = 0;
    uint32_t w = 0, h = 0, d = 1;
    uint32_t bpb = 0;
    int bw = 1, bh = 1;
};
/// false (counted by the caller): no image, the placeholder, or a region outside it
bool image_sub(const vk::Texture* t, const vk::TextureView* v, const NVNcopyRegion& r, Sub& s);

}  // namespace hsd
