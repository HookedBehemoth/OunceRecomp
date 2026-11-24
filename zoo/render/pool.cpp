// The pools' set and the window table (pool.h), after renderer/vk_pool.cpp make_set and the window table Eden's
// bda_emit.h reads.
#include "pool.h"

#include <algorithm>
#include <cstring>

#include "shader_recompiler/backend/spirv/bda_emit.h"
#include "shader_recompiler/backend/spirv/emit_spirv.h"

namespace hr {

namespace sp = Shader::Backend::SPIRV;
namespace bda = Shader::Backend::SPIRV::Bda;

namespace {
constexpr VkDeviceSize kNullWindow = 4u << 20;   // (what a granule no buffer holds reads: zeros)
// (the view types an image is written as: sampled-image bindings kPoolSampledBinding + the VkImageViewType)
constexpr VkImageViewType kViews[] = {VK_IMAGE_VIEW_TYPE_2D, VK_IMAGE_VIEW_TYPE_2D_ARRAY, VK_IMAGE_VIEW_TYPE_CUBE,
                                      VK_IMAGE_VIEW_TYPE_CUBE_ARRAY};
}  // namespace

bool Pool::create(Device& dev, std::string& error) {
    dev_ = &dev;
    VkDescriptorSetLayoutBinding b[sp::kPoolBindings];
    VkDescriptorBindingFlags fl[sp::kPoolBindings];
    for (uint32_t i = 0; i < sp::kPoolBindings; i++) {
        const VkDescriptorType type = i < sp::kPoolStorageBinding ? VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE
                                    : i < sp::kPoolSamplerBinding ? VK_DESCRIPTOR_TYPE_STORAGE_IMAGE : VK_DESCRIPTOR_TYPE_SAMPLER;
        b[i] = {i, type, type == VK_DESCRIPTOR_TYPE_SAMPLER ? sp::kPoolSamplers : sp::kPoolSlots, VK_SHADER_STAGE_ALL, nullptr};
        fl[i] = VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT | VK_DESCRIPTOR_BINDING_UPDATE_UNUSED_WHILE_PENDING_BIT;
    }
    VkDescriptorSetLayoutBindingFlagsCreateInfo bfi{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO};
    bfi.bindingCount = sp::kPoolBindings, bfi.pBindingFlags = fl;
    VkDescriptorSetLayoutCreateInfo li{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    li.pNext = &bfi, li.flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT;
    li.bindingCount = sp::kPoolBindings, li.pBindings = b;
    if (vkCreateDescriptorSetLayout(dev.device, &li, nullptr, &set_layout_) != VK_SUCCESS) return error = "the pools' set layout", false;
    push_range_.size = dev.caps.max_push;
    if (push_range_.size < sp::UNIFORM_TABLE_PUSH_OFFSET + 8 * sp::UNIFORM_TABLE_SLOTS) return error = "push constants below 144 bytes", false;
    VkPipelineLayoutCreateInfo pli{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pli.setLayoutCount = 1, pli.pSetLayouts = &set_layout_, pli.pushConstantRangeCount = 1, pli.pPushConstantRanges = &push_range_;
    if (vkCreatePipelineLayout(dev.device, &pli, nullptr, &pipe_layout_) != VK_SUCCESS) return error = "the pipeline layout", false;
    const VkDescriptorPoolSize ps[3] = {{VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, sp::kPoolViewTypes * sp::kPoolSlots},
                                        {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, sp::kPoolViewTypes * sp::kPoolSlots},
                                        {VK_DESCRIPTOR_TYPE_SAMPLER, 2 * sp::kPoolSamplers}};
    VkDescriptorPoolCreateInfo pi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    pi.flags = VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT, pi.maxSets = 1, pi.poolSizeCount = 3, pi.pPoolSizes = ps;
    if (vkCreateDescriptorPool(dev.device, &pi, nullptr, &desc_pool_) != VK_SUCCESS) return error = "the descriptor pool", false;
    VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, desc_pool_, 1, &set_layout_};
    if (vkAllocateDescriptorSets(dev.device, &ai, &set_) != VK_SUCCESS) return error = "the pools' set", false;

    // (the samplers: every entry the default, linear and repeating, as the game's provisional fallback; its compare twin)
    for (int cmp = 0; cmp < 2; cmp++) {
        VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        si.magFilter = si.minFilter = VK_FILTER_LINEAR;
        si.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
        si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
        si.maxLod = VK_LOD_CLAMP_NONE;
        si.compareEnable = cmp, si.compareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
        if (vkCreateSampler(dev.device, &si, nullptr, &samplers_[cmp]) != VK_SUCCESS) return error = "the default sampler", false;
    }
    std::vector<VkDescriptorImageInfo> infos(sp::kPoolSlots, VkDescriptorImageInfo{VK_NULL_HANDLE, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_GENERAL});
    std::vector<VkDescriptorImageInfo> sinfos(2 * sp::kPoolSamplers);
    for (uint32_t i = 0; i < 2 * sp::kPoolSamplers; i++) sinfos[i].sampler = samplers_[i >= sp::kPoolSamplers];
    std::vector<VkWriteDescriptorSet> w(sp::kPoolBindings);
    for (uint32_t i = 0; i < sp::kPoolBindings; i++) {
        w[i] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set_, i, 0, b[i].descriptorCount, b[i].descriptorType, infos.data(), nullptr, nullptr};
        if (b[i].descriptorType == VK_DESCRIPTOR_TYPE_SAMPLER) w[i].pImageInfo = sinfos.data() + (i - sp::kPoolSamplerBinding) * sp::kPoolSamplers;
    }
    vkUpdateDescriptorSets(dev.device, sp::kPoolBindings, w.data(), 0, nullptr);
    slots_.resize(sp::kPoolNullSlot);   // (the last slot stays null: the shader clamps ids to it)

    // (the window table: every granule, and the entry for addresses past the window, read the null window)
    if (!dev.make_buffer(bda::kTableBytes, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, true, table_) ||
        !dev.make_buffer(kNullWindow, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, false, null_))
        return error = "the window table", false;
    uint64_t* t = (uint64_t*)table_.map;
    for (uint64_t k = 0; k < bda::kEntries; k++) t[k] = null_.address - (k << bda::kTableShift);
    t[bda::kNullEntry] = null_.address;
    std::memset(t + bda::kNullEntry + 1, 0, bda::kTableBytes - 8 * (bda::kNullEntry + 1));
    if (!dev.run([&](VkCommandBuffer cb) { vkCmdFillBuffer(cb, null_.buffer, 0, VK_WHOLE_SIZE, 0); })) return error = "the null window", false;
    return true;
}

void Pool::destroy() {
    if (!dev_) return;
    for (size_t i = 0; i < slots_.size(); i++)
        for (VkImageView v : slots_[i].views) vkDestroyImageView(dev_->device, v, nullptr);
    slots_.clear();
    dev_->free_buffer(table_), dev_->free_buffer(null_);
    for (VkSampler& s : samplers_)
        if (s) vkDestroySampler(dev_->device, s, nullptr), s = VK_NULL_HANDLE;
    if (desc_pool_) vkDestroyDescriptorPool(dev_->device, desc_pool_, nullptr);
    if (pipe_layout_) vkDestroyPipelineLayout(dev_->device, pipe_layout_, nullptr);
    if (set_layout_) vkDestroyDescriptorSetLayout(dev_->device, set_layout_, nullptr);
    desc_pool_ = VK_NULL_HANDLE, pipe_layout_ = VK_NULL_HANDLE, set_layout_ = VK_NULL_HANDLE;
    dev_ = nullptr;
}

void Pool::bind(VkCommandBuffer cb) const {
    vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe_layout_, 0, 1, &set_, 0, nullptr);
}
void Pool::shader_layout(VkShaderCreateInfoEXT& ci) const {
    ci.setLayoutCount = 1, ci.pSetLayouts = &set_layout_;
    ci.pushConstantRangeCount = 1, ci.pPushConstantRanges = &push_range_;
}
void Pool::push(VkCommandBuffer cb, const void* data, uint32_t bytes) const {
    vkCmdPushConstants(cb, pipe_layout_, VK_SHADER_STAGE_ALL, 0, bytes, data);
}

int Pool::add_image(VkImage image, VkFormat format, uint32_t layers, uint32_t mips, VkComponentMapping swizzle, bool cube) {
    int id = -1;
    for (size_t i = 0; i < slots_.size() && id < 0; i++)
        if (!slots_[i].used) id = (int)i;
    if (id < 0) return -1;
    Slot& s = slots_[id];
    s.used = true;
    std::vector<VkWriteDescriptorSet> w;
    std::vector<VkDescriptorImageInfo> infos;
    infos.reserve(4);
    for (VkImageViewType vt : kViews) {
        const bool is_cube = vt == VK_IMAGE_VIEW_TYPE_CUBE || vt == VK_IMAGE_VIEW_TYPE_CUBE_ARRAY;
        if (is_cube && (!cube || layers % 6)) continue;
        VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        vi.image = image, vi.viewType = vt, vi.format = format, vi.components = swizzle;
        vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, mips, 0, vt == VK_IMAGE_VIEW_TYPE_2D ? 1 : vt == VK_IMAGE_VIEW_TYPE_CUBE ? 6 : layers};
        VkImageView v;
        if (vkCreateImageView(dev_->device, &vi, nullptr, &v) != VK_SUCCESS) continue;
        s.views.push_back(v);
        infos.push_back({VK_NULL_HANDLE, v, VK_IMAGE_LAYOUT_GENERAL});
        w.push_back({VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set_, sp::kPoolSampledBinding + (uint32_t)vt, (uint32_t)id, 1,
                     VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &infos.back(), nullptr, nullptr});
    }
    vkUpdateDescriptorSets(dev_->device, (uint32_t)w.size(), w.data(), 0, nullptr);
    return id;
}

void Pool::write_null(int id) {
    VkDescriptorImageInfo info{VK_NULL_HANDLE, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_GENERAL};
    std::vector<VkWriteDescriptorSet> w;
    for (VkImageViewType vt : kViews)
        w.push_back({VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set_, sp::kPoolSampledBinding + (uint32_t)vt, (uint32_t)id, 1,
                     VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &info, nullptr, nullptr});
    vkUpdateDescriptorSets(dev_->device, (uint32_t)w.size(), w.data(), 0, nullptr);
}

void Pool::remove_image(int id) {
    if (id < 0 || (size_t)id >= slots_.size() || !slots_[id].used) return;
    write_null(id);
    for (VkImageView v : slots_[id].views) vkDestroyImageView(dev_->device, v, nullptr);
    slots_[id] = Slot{};
}

uint32_t Pool::images_in_use() const {
    uint32_t n = 0;
    for (const Slot& s : slots_) n += s.used;
    return n;
}

uint64_t Pool::map_storage(const Buffer& buf) {
    const uint64_t granule = 1ull << bda::kTableShift;
    const uint64_t guest = next_guest_;
    const uint64_t n = (buf.size + granule - 1) / granule;
    next_guest_ += (n + 1) * granule;   // (a null granule after each range)
    uint64_t* t = (uint64_t*)table_.map;
    for (uint64_t k = 0; k < n; k++) t[(guest >> bda::kTableShift) + k] = buf.address - guest;
    storage_live_++;
    return guest;
}

void Pool::unmap_storage(uint64_t guest, VkDeviceSize size) {
    const uint64_t granule = 1ull << bda::kTableShift;
    uint64_t* t = (uint64_t*)table_.map;
    for (uint64_t k = guest >> bda::kTableShift; k < (guest + size + granule - 1) >> bda::kTableShift; k++)
        t[k] = null_.address - (k << bda::kTableShift);
    storage_live_--;
}

}  // namespace hr
