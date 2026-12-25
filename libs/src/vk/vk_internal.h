// The direct back end's shared state (libs/src/vk/, linked into the game's executable; docs/direct-backend-plan.md).
// Linux and RADV only.
// Vulkan is loaded from libvulkan.so.1 at start (VK_NO_PROTOTYPES, ounce/builder): the functions below, global, instance
// and device level.
#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>
#include <vector>

#include <vulkan/vulkan.h>

#include "vk_list_api.h"   // (gpu_queue, gpu_event)
#include "vk_api.h"   // (the back end's functions the host calls)
#include "host.h"     // (the host's functions the back end calls)
#include "ounce/ounce_Settings.h"   // (the settings, the host's)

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
namespace hsd::vkfn {
GPU_VK_GLOBAL(GPU_VK_DECLARE)
GPU_VK_INSTANCE(GPU_VK_DECLARE)
GPU_VK_DEVICE(GPU_VK_DECLARE)
}  // namespace hsd::vkfn
#undef GPU_VK_DECLARE

namespace hsd {
using namespace vkfn;

void logf(const char* fmt, ...);
/// Prints the line at its first call under the key, and again only when its text changes
void logf_changed(const char* key, const char* text);
/// A line longer than logf's buffer, in pieces: the first as it is, the rest each "<prefix>+ ..."
void log_long(const char* line, const char* prefix);
/// A debug aid (a debug.* setting, libs/include/ounce/ounce_Settings.h) is on: a bool set, or a string given
bool dbg(setting_id id);   // (a diagnosis; what the host asks for is in vk_Options.h)
extern bool deferred_check;   // (debug.deferredcheck, vk_draw.cpp; set by renderer_init)
/// A debug log: its setting or debug.logall. Read it once into a static
bool dbg_log(setting_id id);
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
    bool has_async_compute = false;
    bool nested_rendering = false;   // (VK_KHR_maintenance7: secondaries and inline commands in one dynamic rendering)
    bool memory_budget = false;      // (VK_EXT_memory_budget: the driver's heap budgets and usage; without it, estimated)
    // the window (none: presents clear an image of their own)
    bool offscreen = false;
    VkSurfaceKHR surface = VK_NULL_HANDLE;
};
extern Device dev;
extern PFN_vkGetInstanceProcAddr get_instance_proc;   // (vk_main.cpp: VMA's functions come from it)

/// Share a buffer or image concurrently across the graphics and async-compute queue families when async compute is enabled
inline void share_concurrent(VkBufferCreateInfo& bi, uint32_t fam[2]) {
    if (dev.has_async_compute) {
        fam[0] = dev.queue_family, fam[1] = dev.compute_family;
        bi.sharingMode = VK_SHARING_MODE_CONCURRENT, bi.queueFamilyIndexCount = 2, bi.pQueueFamilyIndices = fam;
    }
}
inline void share_concurrent(VkImageCreateInfo& ii, uint32_t fam[2]) {
    if (dev.has_async_compute) {
        fam[0] = dev.queue_family, fam[1] = dev.compute_family;
        ii.sharingMode = VK_SHARING_MODE_CONCURRENT, ii.queueFamilyIndexCount = 2, ii.pQueueFamilyIndices = fam;
    }
}

// ---- vk_vma.cpp: images and buffers in VMA's blocks ----
struct Mem;   // (a VmaAllocation)
bool vma_init();
/// Memory by owner. Each allocation of device memory and each of the back end's larger heap allocations is counted to an
/// owner; the periodic memory lines print them against the driver's and the process's totals
enum MemOwner : int {
    MO_ARENA,
    MO_TASK,
    MO_QUERY,       // (the report buffers; the query pools are the driver's)
    MO_CONST,       // (the programs' constants)
    MO_TABLES,      // (the window table, the zero buffer)
    MO_UPLOAD,
    MO_TRANSIENT,
    MO_POOL_MEM,
    MO_IMAGE_STORE,
    MO_IMAGE,       // (the game's images not from the store)
    MO_OTHER,       // (the default: the placeholder, shots, dumps and readbacks)
    // (the process's own memory: mem_account_main)
    MO_M_LISTS,
    MO_M_SCRATCH,   // (the store readers' scratch)
    MO_M_SHADERS,   // (the variants' SPIR-V and constants, kept)
    MO_N
};
/// bytes of Vulkan memory type `type` made, or freed when negative. Lock-free
void mem_account(MemOwner owner, uint32_t type, int64_t bytes);
void mem_account_main(MemOwner owner, int64_t bytes);
/// A file mapped for reading: named in the main memory line, not summed (its resident part is not known)
void mem_main_mapped(size_t n);
/// What the images hold now, in bytes, by what they are for (a walk of the images under their lock)
struct ImageSplit {
    enum { STORE, TERRAIN, GLYPH, TEXELS, COPIED, NEVER, TARGET_DEPTH, TARGET_COLOUR, KINDS };
    uint64_t kind[KINDS] = {};   // (images with memory of their own, by their first source; rendered ones by aspect)
    uint64_t pool_use[3] = {};   // (the transient pool's ranges owned now: square depth (shadow maps), other depth, colour)
    uint64_t placeholder = 0, table = 0, images = 0;   // (table: the images' records, main memory)
};
void image_mem_split(ImageSplit& s);
constexpr uint64_t kMemoryPeriod = 600;   // (presents between two blocks of the memory lines)
/// The memory lines' text: VRAM by purpose, main memory by owner, the allocation counts
void mem_owner_stats(char* vram, char* main_mem, char* counts, size_t cap);
bool mem_image(const VkImageCreateInfo& ci, VkImage& image, Mem*& mem, MemOwner owner = MO_OTHER);
void mem_image_free(VkImage image, Mem* mem);
/// The transient pool: one device allocation of size bytes of a device-local type in type_bits, made once (false: none)
bool mem_pool_make(uint64_t size, uint32_t type_bits);
uint64_t mem_pool_size();
/// An image bound in the pool at offset (false: no pool, a memory type or alignment it cannot take, past its end)
bool mem_pool_bind(VkImage image, uint64_t offset, const VkMemoryRequirements& req);
/// The game's buffer uses of the pool's range (OoT's tile light data): a sparse buffer over it, made once the range's start
/// lo is known (false: none), the use's blocks bound into it (false: not in the range, or not bound), and the virtual range
/// {lo, hi, delta} the draws and dispatches push for the programs' device addresses ({0, 0, 0} without the buffer)
bool mem_pool_buffer_make(uint64_t lo);
bool mem_pool_buffer_use(uint64_t gpu, uint64_t size);
void mem_pool_window(uint64_t out[3]);
/// A buffer; host_visible: mapped (host-cached for reads where the device has it)
bool mem_buffer(uint64_t size, VkBufferUsageFlags usage, bool host_visible, VkBuffer& buffer, Mem*& mem, void** mapped,
                MemOwner owner = MO_OTHER);
void mem_buffer_free(VkBuffer buffer, Mem* mem);
void mem_flush(Mem* mem);
void mem_invalidate(Mem* mem);
uint64_t mem_size(Mem* mem);
void mem_stats(char* out, size_t cap);
void mem_budget_sample(int64_t pending);   // (free VRAM once a present, with the bytes of images waiting to die)
extern std::atomic<int64_t> vram_textures_now, vram_heap_size, vram_usage_now;   // (gpu_vram_textures)
extern std::atomic<int64_t> vram_free_now;   // (the heaps' usage and budget, VMA's blocks)
extern std::atomic<int64_t> st_objects;   // (Vulkan objects made since the start: images, views, buffers, pools, command buffers)

// ---- vk_pool.cpp: mapped buffers with an allocation of their own ----
/// A buffer in device-local, host-visible memory (the BAR) where there is one, mapped, with its device address
bool mapped_buffer(VkDeviceSize size, VkBufferUsageFlags usage, VkBuffer& buffer, VkDeviceMemory& memory, uint8_t*& map,
                   VkDeviceAddress& address, MemOwner owner);
/// One of them destroyed and its memory freed (the GPU is past it)
void mapped_buffer_free(VkBuffer buffer, VkDeviceMemory memory, MemOwner owner);

// ---- vk_sync.cpp: the queues' timelines, the engine's queues and fences ----
bool sync_init();
uint64_t sync_pushed(bool on_compute = false);      // (timeline values sent)
uint64_t sync_completed(bool on_compute = false);   // (reached on the GPU)
bool sync_wait_value(uint64_t value, uint64_t timeout_ns, bool on_compute = false);
/// A submission that signals the next timeline value, handed to the sender thread (submitted in value order); the value
uint64_t sync_send(uint64_t wait_value, const VkCommandBuffer* cbs = nullptr, uint32_t n = 0);
/// The work handed to the sender and not submitted yet, submitted now (queue_mu held): before any other use of the queue
void sync_send_handed();
void sync_stats(char* out, size_t cap, double frames);
void sync_age_stats(char* out, size_t cap);   // (the transient pool: how late lists reach the queue)
/// The host's present, run in its queue's order (present_run)
void sync_present(gpu_queue* queue, const nvn_tex* t, const int crop[4]);

// ---- vk_lists.cpp ----
void lists_stats(char* out, size_t cap, double frames);
/// Per present: the job lists with draws that ended two presents back or earlier and that no list called, logged by pass key
void lists_present(uint64_t n);
void sites_stats(char* out, size_t cap, double frames);

// ---- vk_main.cpp ----
void regs_stats(char* out, size_t cap);

// ---- vk_present.cpp ----
int present_start(bool window);
void shots_init();   // (vk_Options.h ShotOptions; before the swapchain is made)
void stats_after_start();   // (stats_after: the back end's lines at that time)
void present_resize(int width, int height);
void present(gpu_queue* queue, const nvn_tex* t, const int crop[4]);   // (gpu_queue_present: noted, run in the queue's order)
/// The present's GPU work, when every submission handed to its queue before it has been sent (vk_sync.cpp's mu held)
void present_run(const nvn_tex& t, const int crop[4]);
bool shots_anchor_seen();   // (the shots' anchor was reached: gpu_shots_anchor)
uint64_t present_count();   // (presents the host asked for so far: the frame number)

// ---- vk_memory.cpp: the memory pools' Vulkan backing by class (libs/include/vk/nvn_pool_role.h, docs/graphics/memory.md) ----
/// What a list's command does with a pool range it binds or names (a write use of an uploaded pool is fatal)
enum MemUse : uint8_t {
    MU_UNIFORM, MU_VERTEX, MU_INDEX, MU_INDIRECT, MU_STORAGE, MU_STORAGE_WRITTEN, MU_COPY_SRC, MU_COPY_DST, MU_FILL, MU_TEXELS, MU_CONDITION,
    MU_TASK_RECORD, MU_KINDS
};
struct List;
bool memory_init();
/// nvnMemoryPoolInitialize: the pool's class (fatal for a combination no rule covers) and the pointer nvnMemoryPoolMap returns
void* memory_pool_create(uint64_t gpu, void* storage, uint64_t size, uint32_t flags, int role, const char* by, int* cls);
/// nvnMemoryPoolFinalize (a host-cached pool's bytes copied back into its storage first)
void memory_pool_destroy(uint64_t gpu, uint64_t size);
/// nvn*InvalidateMappedRange: nothing for memory the CPU shares with the GPU, fatal for a pool the GPU must not write
void memory_invalidate(uint64_t gpu, uint64_t size);
bool memory_in_region(uint64_t gpu);   // (diagnosis: a region holds gpu now)
/// [gpu, gpu + size) is in one pool the GPU can use (made now if it was not yet): for candidates a program picks among at
/// run time (descriptor tables, report addresses), which may name memory no GPU work uses. No error when not
bool memory_holds(uint64_t gpu, uint64_t size);
/// [gpu, gpu + size) as its region's buffer and offset (or device address), held by list l until it is freed. Fatal when
/// no pool the GPU can use holds it, or for a write use of an uploaded pool
bool memory_span(List* l, MemUse use, uint64_t gpu, uint64_t size, VkBuffer& buffer, VkDeviceSize& offset);
bool memory_address(List* l, MemUse use, uint64_t gpu, uint64_t size, VkDeviceAddress& a);
void memory_list_free(List* l);   // (vk_lists.cpp: the list's holds on regions end)
bool memory_pool_of(uint64_t addr, uint64_t& base, uint64_t& size, uint32_t& flags, bool& in_vram);   // (debug logs)
/// [gpu, gpu + size) is in one pool the CPU and the GPU share one copy of (host-cached, mapped): the CPU may write it
bool memory_one_copy(uint64_t gpu, uint64_t size);
/// The uploaded pools' first copies and the ranges named by memory_upload since the last one, recorded just before a vkQueueSubmit2
/// (sender thread): VK_NULL_HANDLE when nothing is due; its staging is released once timeline_value completes
VkCommandBuffer memory_prepare_submit(uint64_t timeline_value);
bool memory_uploads_due();
void memory_upload(uint64_t gpu, uint64_t size);   // (an UPLOADED pool's range, from its storage, before the next submission)
void memory_stats(char* out, size_t cap);
/// The storage (in the guest's memory) of the live uploaded and host-only pools: [0] uploaded, [1] host-only; their bytes,
/// and of them the pages resident (the main memory line's split of the guest's pages)
void memory_storage_bytes(int64_t live[2], int64_t resident[2]);

}  // namespace hsd
