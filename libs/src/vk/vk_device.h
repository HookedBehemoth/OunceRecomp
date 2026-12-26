// The device, the loaded Vulkan functions, and the log (vk_main.cpp, vk_internal.h).
#pragma once

#include <cstdint>
#include <mutex>

#include <vulkan/vulkan.h>

#include "ounce/ounce_Settings.h"

#define GPU_VK_GLOBAL(X) X(vkCreateInstance) X(vkEnumerateInstanceExtensionProperties) X(vkEnumerateInstanceVersion)
#define GPU_VK_INSTANCE(X)                                                                                             \
    X(vkEnumeratePhysicalDevices) X(vkGetPhysicalDeviceProperties) X(vkGetPhysicalDeviceProperties2)                    \
    X(vkGetPhysicalDeviceFeatures2) X(vkGetPhysicalDeviceQueueFamilyProperties) X(vkGetPhysicalDeviceMemoryProperties) \
    X(vkEnumerateDeviceExtensionProperties) X(vkCreateDevice) X(vkGetDeviceProcAddr)                                    \
    X(vkGetPhysicalDeviceSurfaceSupportKHR) X(vkGetPhysicalDeviceSurfaceCapabilitiesKHR)                                \
    X(vkGetPhysicalDeviceSurfaceFormatsKHR) X(vkGetPhysicalDeviceSurfacePresentModesKHR)                                \
    X(vkGetPhysicalDeviceFormatProperties) X(vkGetPhysicalDeviceImageFormatProperties)
#define GPU_VK_DEVICE(X)                                                                                               \
    X(vkGetDeviceQueue) X(vkDeviceWaitIdle) X(vkQueueSubmit2) X(vkQueueBindSparse) X(vkCreateSwapchainKHR)             \
    X(vkDestroySwapchainKHR) X(vkGetSwapchainImagesKHR) X(vkAcquireNextImageKHR) X(vkQueuePresentKHR)                  \
    X(vkCreateCommandPool) X(vkResetCommandPool) X(vkAllocateCommandBuffers) X(vkFreeCommandBuffers) X(vkBeginCommandBuffer) \
    X(vkEndCommandBuffer) X(vkCmdPipelineBarrier2) X(vkCmdClearColorImage) X(vkCreateFence) X(vkWaitForFences) X(vkDestroyFence)       \
    X(vkResetFences) X(vkCreateSemaphore) X(vkDestroySemaphore) X(vkWaitSemaphores) X(vkGetSemaphoreCounterValue)      \
    X(vkCreateImage) X(vkGetImageMemoryRequirements) X(vkBindImageMemory) X(vkAllocateMemory) X(vkFreeMemory)          \
    X(vkCreateBuffer) X(vkGetBufferMemoryRequirements) X(vkGetBufferDeviceAddress) X(vkGetMemoryFdPropertiesKHR)         \
    X(vkGetMemoryHostPointerPropertiesEXT)                                                                             \
    X(vkDestroyImage) X(vkCreateImageView) X(vkDestroyImageView) X(vkDestroyBuffer) X(vkCmdBeginRendering)               \
    X(vkCmdEndRendering) X(vkCmdClearAttachments) X(vkCmdCopyBufferToImage) X(vkCmdCopyImageToBuffer) X(vkCmdCopyImage) \
    X(vkCmdBlitImage) X(vkCmdResolveImage) X(vkCmdClearDepthStencilImage) X(vkDestroyCommandPool) X(vkResetCommandBuffer)      \
    X(vkCmdExecuteCommands)

#define GPU_VK_DECLARE(f) extern PFN_##f f;
namespace vk::vkfn {
GPU_VK_GLOBAL(GPU_VK_DECLARE)
GPU_VK_INSTANCE(GPU_VK_DECLARE)
GPU_VK_DEVICE(GPU_VK_DECLARE)
}  // namespace vk::vkfn
#undef GPU_VK_DECLARE

namespace vk {
using namespace vkfn;

void logf(const char* fmt, ...);
/// A line longer than logf's buffer, in pieces: the first as it is, the rest each "<prefix>+ ..."
void log_long(const char* line, const char* prefix);
/// A debug aid (a debug.* setting, libs/include/ounce/ounce_Settings.h) is on: a bool set, or a string given
bool dbg(setting_id id);
/// A debug aid's value (null: not given)
const char* dbg_value(setting_id id);
/// The Vulkan loader's own variables (VK_LOADER_LAYERS_ENABLE, VK_INSTANCE_LAYERS) enable a layer whose name has part
bool loader_layer_enabled(const char* part);

struct Device {
    VkInstance instance = VK_NULL_HANDLE;
    VkPhysicalDevice physical = VK_NULL_HANDLE;
    VkPhysicalDeviceProperties props{};
    VkPhysicalDeviceMemoryProperties memory{};
    VkPhysicalDeviceFeatures features{};
    VkDevice device = VK_NULL_HANDLE;
    uint32_t queue_family = 0;
    VkQueue queue = VK_NULL_HANDLE;   // (graphics+compute queue: graphics submits, uploads, presents, under queue_mu)
    std::mutex queue_mu;
    uint32_t compute_family = UINT32_MAX;
    VkQueue compute_queue = VK_NULL_HANDLE;   // (dedicated async-compute queue, under compute_queue_mu)
    std::mutex compute_queue_mu;
    // the window (none: presents clear an image of their own)
    bool offscreen = false;
    VkSurfaceKHR surface = VK_NULL_HANDLE;
};
extern Device dev;
extern PFN_vkGetInstanceProcAddr get_instance_proc;   // (vk_main.cpp: VMA's functions come from it)

/// Share a buffer or image concurrently across the graphics and async-compute queue families
inline void share_concurrent(VkBufferCreateInfo& bi, uint32_t fam[2]) {
    fam[0] = dev.queue_family, fam[1] = dev.compute_family;
    bi.sharingMode = VK_SHARING_MODE_CONCURRENT, bi.queueFamilyIndexCount = 2, bi.pQueueFamilyIndices = fam;
}
inline void share_concurrent(VkImageCreateInfo& ii, uint32_t fam[2]) {
    fam[0] = dev.queue_family, fam[1] = dev.compute_family;
    ii.sharingMode = VK_SHARING_MODE_CONCURRENT, ii.queueFamilyIndexCount = 2, ii.pQueueFamilyIndices = fam;
}

}  // namespace vk
