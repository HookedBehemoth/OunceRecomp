// What every translated stage reads besides its push data (docs/direct/shader-contract.md, "What a draw provides"):
// - the pools' set: one descriptor set of sampled images per Vulkan view type (kPoolSlots each), storage images the same,
//   and the sampler pool twice (plain, depth compare). A texture handle the shader reads is image id | sampler id << 20;
//   entries no texture holds are null descriptors;
// - the window table (Eden's bda_emit.h): storage buffers are read by a guest address the shader loads from its driver
//   bank, translated through a table of 64 KB granules to a device address. The library gives each storage buffer a
//   guest range of its own; every other granule reads a zeroed null window.
// Made once per device; textures and storage buffers come and go with the models.
#pragma once

#include <cstdint>
#include <vector>

#include "gpu.h"

namespace hr {

class Pool {
public:
    bool create(Device& dev, std::string& error);
    void destroy();

    /// The set and the push range every shader object and draw shares
    void bind(VkCommandBuffer cb, VkPipelineBindPoint point = VK_PIPELINE_BIND_POINT_GRAPHICS) const;
    void shader_layout(VkShaderCreateInfoEXT& ci) const;
    void push(VkCommandBuffer cb, const void* data, uint32_t bytes) const;
    uint32_t push_size() const { return push_range_.size; }

    /// An image's id in the pools (its views written for every view type it can be read as: 2D, 2D array, and cube and
    /// cube array when cube; a depth format through its depth aspect); image3d, when given, is what the same id reads as
    /// a 3D texture. -1: the pool is full
    int add_image(VkImage image, VkFormat format, uint32_t layers, uint32_t mips, VkComponentMapping swizzle, bool cube,
                  VkImage image3d = VK_NULL_HANDLE, VkFormat format3d = VK_FORMAT_UNDEFINED);
    /// A 3D image's id: its 3D view as a sampled image and, when storage, as a storage image (bindings kPoolSampledBinding
    /// + 2 and kPoolStorageBinding + 2: a texture handle and an image handle of the same id); -1: the pool is full
    int add_volume(VkImage image, VkFormat format, bool storage);
    /// A 2D storage image's id (binding kPoolStorageBinding + 1); -1: the pool is full
    int add_storage_image(VkImage image, VkFormat format);
    /// A sampler's id (its plain entry and its depth-compare twin, compare less-or-equal); equal ones share an id; 0 the
    /// default (linear, repeat; its twin compares ALWAYS). -1: the pool is full
    int add_sampler(const VkSamplerCreateInfo& ci);
    uint32_t samplers_in_use() const { return (uint32_t)sampler_keys_.size(); }
    /// The id's entries null again, its views destroyed (after the GPU is done with them)
    void remove_image(int id);
    /// A handle a shader reads: image id and the default sampler (id 0)
    static uint32_t handle(int image_id, uint32_t sampler_id = 0) { return (uint32_t)image_id | sampler_id << 20; }

    /// The window table's device address (pushed to every draw)
    VkDeviceAddress window_table() const { return table_.address; }
    /// A guest range for buf (its granules pointed at it); returns the guest address its first byte has
    uint64_t map_storage(const Buffer& buf);
    void unmap_storage(uint64_t guest, VkDeviceSize size);
    /// An image id's name, for reports (the verify trace's bindings: an asset texture's stored name, a target's role)
    void set_name(int id, std::string name) {
        if (id >= 0 && (size_t)id < slots_.size()) slots_[id].name = std::move(name);
    }
    const std::string& name(int id) const {
        static const std::string none;
        return id >= 0 && (size_t)id < slots_.size() ? slots_[id].name : none;
    }
    /// Image ids and guest ranges in use (leak checks)
    uint32_t images_in_use() const;
    uint32_t storage_in_use() const { return storage_live_; }

private:
    Device* dev_ = nullptr;
    VkDescriptorSetLayout set_layout_ = VK_NULL_HANDLE;
    VkPipelineLayout pipe_layout_ = VK_NULL_HANDLE;
    VkDescriptorPool desc_pool_ = VK_NULL_HANDLE;
    VkDescriptorSet set_ = VK_NULL_HANDLE;
    VkPushConstantRange push_range_{VK_SHADER_STAGE_ALL, 0, 0};
    VkSampler samplers_[2] = {};   // (the default: plain, depth compare)
    std::vector<VkSamplerCreateInfo> sampler_keys_;   // (id - 1)
    std::vector<VkSampler> sampler_objects_;
    struct Slot {
        bool used = false;
        std::vector<VkImageView> views;
        std::string name;
    };
    std::vector<Slot> slots_;
    Buffer table_, null_;
    uint64_t next_guest_ = 1ull << 30;   // (guest ranges handed out from 1 GB, never reused)
    uint32_t storage_live_ = 0;
    void write_null(int id);
};

}  // namespace hr
