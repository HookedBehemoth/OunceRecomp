// The prepared texture store (ounce tool textures; ounce/tex/src/store.rs has the format; renderer/vk_assets.cpp maps
// the same files for the game): every romfs BNTX texture's texels already in a Vulkan format and layout (deswizzled,
// ASTC transcoded), as zstd frames in pack_NNN.bin, found by the texture's name in index.bin. The zoo takes a BNTX
// texture's image from here, as the game does, so both draw the same texels.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include <vulkan/vulkan.h>

namespace hr {

struct TexDesc {
    VkFormat format = VK_FORMAT_UNDEFINED;
    VkImageViewType view = VK_IMAGE_VIEW_TYPE_2D;
    uint32_t width = 1, height = 1, layers = 1, mips = 1;
    VkComponentMapping swizzle{};   // (the store's channel map composed with the BNTX's channel sources)
    struct Mip {
        uint64_t offset = 0;      // (in the raw data)
        uint32_t layer_bytes = 0;
    };
    std::vector<Mip> mips_at;
    uint64_t raw_size = 0;
};

class TexStore {
public:
    /// dir: the store's folder (holds index.bin)
    bool open(const std::string& dir, std::string& error);
    ~TexStore();
    /// The texture's record by name; false: not in the store (or not usable)
    bool find(const std::string& name, uint32_t& rec) const;
    bool desc(uint32_t rec, TexDesc& d) const;
    /// The record's raw data (all mips and layers, in the mips' order)
    bool read(uint32_t rec, std::vector<uint8_t>& out) const;
    uint32_t count() const { return ntex_; }

private:
    std::vector<uint8_t> idx_;
    std::string dir_;
    uint32_t nfiles_ = 0, ntex_ = 0, nmips_ = 0, nframes_ = 0, npacks_ = 0, nstr_ = 0;
    uint64_t off_[5] = {};
    std::vector<void*> packs_;   // (FILE*, read at an offset)
    std::vector<uint32_t> bucket_, next_;
    uint32_t nbucket_ = 1;
};

}  // namespace hr
