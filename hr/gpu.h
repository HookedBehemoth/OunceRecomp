// The Vulkan 1.4 device the renderer library draws with: a headless instance and device with what the translated programs
// need (shader objects, the pools' set with update-after-bind and null descriptors, buffer device addresses, extended
// dynamic state 3; docs/direct/shader-contract.md), VMA, one queue, and helpers for buffers, images and one-shot
// submissions. Created by the zoo; a host that has its own device would make one from its handles instead.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include <vulkan/vulkan.h>

#include "vk_mem_alloc.h"

namespace hr {

// (device functions of extensions, loaded from the device)
#define HR_VK_DEVICE_EXT(X) \
    X(vkCreateShadersEXT) X(vkDestroyShaderEXT) X(vkCmdBindShadersEXT) X(vkCmdSetVertexInputEXT) \
    X(vkCmdSetPolygonModeEXT) X(vkCmdSetRasterizationSamplesEXT) X(vkCmdSetSampleMaskEXT) \
    X(vkCmdSetAlphaToCoverageEnableEXT) X(vkCmdSetColorBlendEnableEXT) X(vkCmdSetColorBlendEquationEXT) \
    X(vkCmdSetColorWriteMaskEXT) X(vkCmdSetDepthClampEnableEXT) X(vkCmdSetLogicOpEnableEXT) X(vkCmdSetAlphaToOneEnableEXT) \
    X(vkGetShaderBinaryDataEXT) X(vkCmdDrawMeshTasksIndirectEXT)

struct Caps {
    uint32_t sg32_stages = 0;   // (stages the device runs at a required 32 lanes)
    uint32_t subgroup_size = 32, subgroup_max = 32;
    VkDriverId driver_id{};
    bool maximal_reconvergence = false;
    uint32_t max_push = 128;
    bool alpha_to_one = false, logic_op = false, depth_clamp = false;
    uint32_t mesh_max_groups = 0, max_compute_groups_x = 0;   // (the task step's bounds: maxMeshWorkGroupCount[0] / Total, maxComputeWorkGroupCount[0])
    bool mesh = false;   // (VK_EXT_mesh_shader's mesh stage (no task stage: task stages run as compute steps, foliage))
    uint8_t shader_binary_uuid[16] = {};   // (the driver's shader-object binaries: their compatibility)
    uint32_t shader_binary_version = 0;
};

struct Buffer {
    VkBuffer buffer = VK_NULL_HANDLE;
    VmaAllocation alloc = nullptr;
    uint8_t* map = nullptr;
    VkDeviceAddress address = 0;
    VkDeviceSize size = 0;
};
struct Image {
    VkImage image = VK_NULL_HANDLE;
    VmaAllocation alloc = nullptr;
    VkFormat format = VK_FORMAT_UNDEFINED;
    uint32_t width = 0, height = 0, layers = 1, mips = 1;
};

class Device {
public:
    struct Options {
        bool validation = false;   // (VK_LAYER_KHRONOS_validation and a messenger counting what it reports)
    };
    /// false: no device (error says why)
    bool create(const Options& o, std::string& error);
    void destroy();

    VkInstance instance = VK_NULL_HANDLE;
    VkPhysicalDevice physical = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    VkQueue queue = VK_NULL_HANDLE;
    uint32_t family = 0;
    VmaAllocator vma = nullptr;
    VkPhysicalDeviceProperties props{};
    VkPhysicalDeviceFeatures features{};
    Caps caps;
#define HR_DECL(f) PFN_##f f = nullptr;
    HR_VK_DEVICE_EXT(HR_DECL)
#undef HR_DECL

    /// Messages the validation layer reported (errors, warnings); the first few are printed
    uint32_t validation_errors = 0, validation_warnings = 0;
    std::string validation_last;   // (the last message's id name (its VUID), for the sweep's classes)

    /// A buffer with a device address; mapped: host-visible (sequential writes) and mapped
    bool make_buffer(VkDeviceSize size, VkBufferUsageFlags usage, bool mapped, Buffer& out, bool readback = false);
    void free_buffer(Buffer& b);
    bool make_image(const VkImageCreateInfo& ci, Image& out);
    void free_image(Image& im);
    /// Records with fn into a one-shot command buffer, submits it and waits
    bool run(const std::function<void(VkCommandBuffer)>& fn);
    /// The same, but fn's false drops the recorded commands unsubmitted (and run_or_drop returns false): a frame whose
    /// recording failed (the renderer's arena overflowed) never reaches the GPU
    bool run_or_drop(const std::function<bool(VkCommandBuffer)>& fn);
    /// Allocations VMA holds now (leak checks)
    uint64_t allocations() const;

private:
    VkDebugUtilsMessengerEXT messenger_ = VK_NULL_HANDLE;
    VkCommandPool pool_ = VK_NULL_HANDLE;
    VkFence fence_ = VK_NULL_HANDLE;
    static VKAPI_ATTR VkBool32 VKAPI_CALL on_message(VkDebugUtilsMessageSeverityFlagBitsEXT, VkDebugUtilsMessageTypeFlagsEXT,
                                                     const VkDebugUtilsMessengerCallbackDataEXT*, void*);
};

}  // namespace hr
