// Images and buffers in Vulkan Memory Allocator's blocks (v3.3.0, OUNCE_VMA_HEADERS): device-local images, host-visible
// buffers (staging, dumps). Its Vulkan functions come from vkGetInstanceProcAddr.
#define VMA_IMPLEMENTATION
#define VMA_STATIC_VULKAN_FUNCTIONS 0
#define VMA_DYNAMIC_VULKAN_FUNCTIONS 1
#include "vk_check.h"
#include "vk_internal.h"
#include "vk_needs.h"
#include "vk_fault.h"
#include "os.h"
#include "vk_TransientPool.h"
#include <vk_mem_alloc.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <vector>

namespace vk {

std::atomic<int64_t> st_objects{0};

namespace {
VmaAllocator vma = VK_NULL_HANDLE;

// ---- memory by owner ----
// [owner][0: a device-local heap, 1: a host heap, 2: the process's own memory]. A VMA allocation keeps its owner (+ 1) as
// its user data, so its free needs no owner argument.
std::atomic<int64_t> acct_bytes[MO_N][3], acct_count[MO_N][3];
const char* const kOwnerNames[MO_N] = {"arenas", "task pools", "query reports", "constants", "tables", "uploads",
                                       "transient pool", "pool buffers", "images from the store",
                                       "the game's other images", "other", "lists", "store scratch", "shader code"};
std::atomic<int64_t> mapped_bytes{0};
int heap_class(uint32_t type) {
    return type < dev.memory.memoryTypeCount &&
           (dev.memory.memoryHeaps[dev.memory.memoryTypes[type].heapIndex].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) ? 0 : 1;
}
void account_vma(VmaAllocation a, int sign) {
    VmaAllocationInfo info{};
    vmaGetAllocationInfo(vma, a, &info);
    if (info.pUserData) mem_account((MemOwner)((uintptr_t)info.pUserData - 1), info.memoryType, sign * (int64_t)info.size);
}
}  // namespace

void mem_account(MemOwner owner, uint32_t type, int64_t bytes) {
    const int c = heap_class(type);
    acct_bytes[owner][c].fetch_add(bytes, std::memory_order_relaxed);
    acct_count[owner][c].fetch_add(bytes < 0 ? -1 : 1, std::memory_order_relaxed);
}
void mem_account_main(MemOwner owner, int64_t bytes) { acct_bytes[owner][2].fetch_add(bytes, std::memory_order_relaxed); }
void mem_owners(int64_t device[MO_N], int64_t host[MO_N], int64_t process[MO_N]) {
    for (int o = 0; o < MO_N; o++) {
        device[o] = acct_bytes[o][0].load(std::memory_order_relaxed);
        host[o] = acct_bytes[o][1].load(std::memory_order_relaxed);
        process[o] = acct_bytes[o][2].load(std::memory_order_relaxed);
    }
}
void mem_main_mapped(size_t n) { mapped_bytes.fetch_add((int64_t)n, std::memory_order_relaxed); }

bool vma_init() {
    VmaVulkanFunctions f{};
    f.vkGetInstanceProcAddr = get_instance_proc;
    f.vkGetDeviceProcAddr = vkGetDeviceProcAddr;
    VmaAllocatorCreateInfo ci{};
    ci.flags = VMA_ALLOCATOR_CREATE_BUFFER_DEVICE_ADDRESS_BIT | VMA_ALLOCATOR_CREATE_EXT_MEMORY_BUDGET_BIT;
    ci.physicalDevice = dev.physical;
    ci.device = dev.device;
    ci.instance = dev.instance;
    ci.vulkanApiVersion = VK_API_VERSION_1_3;
    ci.pVulkanFunctions = &f;
    ci.preferredLargeHeapBlockSize = 128ull << 20;
    return vmaCreateAllocator(&ci, &vma) == VK_SUCCESS;
}

bool mem_image(const VkImageCreateInfo& ci, VkImage& image, Mem*& mem, MemOwner owner) {
    VmaAllocationCreateInfo ai{};
    ai.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
    ai.requiredFlags = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
    ai.pUserData = (void*)(uintptr_t)(owner + 1);
    VkImageCreateInfo ii = ci;
    uint32_t fam[2];
    share_concurrent(ii, fam);
    VmaAllocation a = nullptr;
    if (vmaCreateImage(vma, &ii, &ai, &image, &a, nullptr) != VK_SUCCESS) return false;
    mem = (Mem*)a;
    account_vma(a, 1);
    object_made(1, "an image");
    return true;
}
void mem_image_free(VkImage image, Mem* mem) {
    if (mem) account_vma((VmaAllocation)mem, -1);
    vmaDestroyImage(vma, image, (VmaAllocation)mem);
}

// ---- the transient pool (docs/direct/transient-pool.md) ----
// Device memory for the game's transient render targets (libs/src/agl/agl_DynamicTexturePlaces.cpp's slot range), in blocks of
// vk::kTransientBlock of the range, each its own vkAllocateMemory outside VMA's blocks (nothing else may land in them), made
// when the first image is bound in it and kept: the host places its slots inside one block each and fills the blocks it
// has before it takes a new one, so the memory follows the targets' working set, not the whole range. A target's image is
// bound in its block at its storage offset, so targets alias as on the console and no memory is freed for them in play.
// The game also binds parts of the range as storage buffers (OoT's per-tile light data, 80 x 45 tiles of 128 bytes at a
// 1280 x 720 frame, written and read by the layer list begun at 0x8007b0c8): one sparse buffer spans the whole range, each
// block bound into it as it is allocated (a buffer use allocates its block too), and the programs reach it through the
// device addresses' virtual range (bda_emit.h Translate: guest address - lo + the buffer's address), so the pass that
// writes and the pass that reads see the same bytes, in the same memory the images there alias, as on the console.
namespace {
std::mutex pool_mu;
std::vector<VkDeviceMemory> pool_blocks;
uint64_t pool_bytes = 0;
int pool_type = -1;
VkBuffer pool_buffer = VK_NULL_HANDLE;
VkDeviceAddress pool_address = 0;
std::atomic<uint64_t> pool_window_lo{0}, pool_window_hi{0}, pool_window_delta{0};

/// block b's memory, allocated and bound into the sparse buffer when it has none (pool_mu held)
void pool_block(uint64_t b) {
    if (pool_blocks[b]) return;
    VkMemoryAllocateFlagsInfo fi{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO};
    fi.flags = VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT;   // (the sparse buffer is reached by device address)
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, &fi};
    ai.allocationSize = std::min<uint64_t>(vk::kTransientBlock, pool_bytes - b * vk::kTransientBlock);
    ai.memoryTypeIndex = (uint32_t)pool_type;
    if (vkAllocateMemory(dev.device, &ai, nullptr, &pool_blocks[b]) != VK_SUCCESS)
        device_fatal("out of video memory: %llu MB for the render targets", (unsigned long long)(ai.allocationSize >> 20));
    mem_account(MO_TRANSIENT, (uint32_t)pool_type, (int64_t)ai.allocationSize);
    logf("direct: transient pool: block %llu of %zu allocated (%llu MB) at present %llu", (unsigned long long)b, pool_blocks.size(),
         (unsigned long long)(ai.allocationSize >> 20), (unsigned long long)present_count());
    // (into the buffer before any later submission: the bind's fence is waited for here)
    VkSparseMemoryBind mb{};
    mb.resourceOffset = b * vk::kTransientBlock, mb.size = ai.allocationSize, mb.memory = pool_blocks[b];
    VkSparseBufferMemoryBindInfo bb{pool_buffer, 1, &mb};
    VkBindSparseInfo si{VK_STRUCTURE_TYPE_BIND_SPARSE_INFO};
    si.bufferBindCount = 1, si.pBufferBinds = &bb;
    VkFenceCreateInfo fci{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    VkFence fence = VK_NULL_HANDLE;
    vkCreateFence(dev.device, &fci, nullptr, &fence);
    VkResult r;
    {
        std::lock_guard qk(dev.queue_mu);
        r = vkQueueBindSparse(dev.queue, 1, &si, fence);
    }
    if (r == VK_SUCCESS) r = vkWaitForFences(dev.device, 1, &fence, VK_TRUE, UINT64_MAX);
    vkDestroyFence(dev.device, fence, nullptr);
    if (r != VK_SUCCESS) device_fatal("block %llu of the render targets' memory is not bound (VkResult %d)", (unsigned long long)b, (int)r);
    fault_note(VK_OBJECT_TYPE_BUFFER, (uint64_t)pool_buffer, pool_address + mb.resourceOffset, mb.size, true);   // (debug.fault)
}
}  // namespace

/// The range's memory type (device-local and not host-visible first: VRAM only) and the sparse buffer over it
void mem_pool_make(uint64_t lo, uint64_t size, uint32_t type_bits) {
    std::lock_guard lk(pool_mu);
    VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bi.flags = VK_BUFFER_CREATE_SPARSE_BINDING_BIT | VK_BUFFER_CREATE_SPARSE_RESIDENCY_BIT;
    bi.size = size;
    bi.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT |
               VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    uint32_t fam[2];
    share_concurrent(bi, fam);
    if (const VkResult r = vkCreateBuffer(dev.device, &bi, nullptr, &pool_buffer); r != VK_SUCCESS)
        device_fatal("the driver makes no sparse buffer of %llu MB for the render targets (VkResult %d)", (unsigned long long)(size >> 20), (int)r);
    VkMemoryRequirements req{};
    vkGetBufferMemoryRequirements(dev.device, pool_buffer, &req);
    for (int pass = 0; pass < 2 && pool_type < 0; pass++)
        for (uint32_t i = 0; i < dev.memory.memoryTypeCount && pool_type < 0; i++) {
            const VkMemoryPropertyFlags f = dev.memory.memoryTypes[i].propertyFlags;
            if (!(type_bits & req.memoryTypeBits & 1u << i) || !(f & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)) continue;
            if (pass == 1 || !(f & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT)) pool_type = (int)i;
        }
    if (pool_type < 0 || vk::kTransientBlock % req.alignment)
        device_fatal("no video memory suits both images and a sparse buffer (types %#x and %#x, alignment %llu)", type_bits, req.memoryTypeBits,
                     (unsigned long long)req.alignment);
    VkBufferDeviceAddressInfo da{VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO};
    da.buffer = pool_buffer;
    pool_address = vkGetBufferDeviceAddress(dev.device, &da);
    object_made(1, "the transient pool's buffer");
    pool_bytes = size;
    pool_blocks.assign((size + vk::kTransientBlock - 1) / vk::kTransientBlock, VK_NULL_HANDLE);
    pool_window_delta.store(pool_address - lo, std::memory_order_relaxed);
    pool_window_hi.store(lo + size, std::memory_order_relaxed);
    pool_window_lo.store(lo, std::memory_order_release);
}
/// a buffer use of [gpu, gpu + size): true when it lies in the pool's range; its blocks are in the buffer then
bool mem_pool_buffer_use(uint64_t gpu, uint64_t size) {
    const uint64_t lo = pool_window_lo.load(std::memory_order_acquire);
    if (!lo || gpu < lo || size > pool_window_hi.load(std::memory_order_relaxed) - gpu) return false;
    std::lock_guard lk(pool_mu);
    for (uint64_t b = (gpu - lo) / vk::kTransientBlock; b <= (gpu - lo + size - 1) / vk::kTransientBlock; b++)
        pool_block(b);
    return true;
}
/// the virtual range draws and dispatches push (bda_emit.h Pushed: lo, hi, delta; all 0 before the pool is made)
void mem_pool_window(uint64_t out[3]) {
    out[0] = pool_window_lo.load(std::memory_order_acquire);
    out[1] = out[0] ? pool_window_hi.load(std::memory_order_relaxed) : 0;
    out[2] = out[0] ? pool_window_delta.load(std::memory_order_relaxed) : 0;
}
uint64_t mem_pool_size() { return pool_bytes; }
bool mem_pool_bind(VkImage image, uint64_t offset, const VkMemoryRequirements& req) {
    std::lock_guard lk(pool_mu);
    const uint64_t b = offset / vk::kTransientBlock, in = offset % vk::kTransientBlock;
    if (!(req.memoryTypeBits >> pool_type & 1) || offset % std::max<VkDeviceSize>(req.alignment, 1) ||
        offset + req.size > pool_bytes || in + req.size > vk::kTransientBlock)
        return false;
    pool_block(b);
    return vkBindImageMemory(dev.device, image, pool_blocks[b], in) == VK_SUCCESS;
}

bool mem_buffer(uint64_t size, VkBufferUsageFlags usage, bool host_visible, VkBuffer& buffer, Mem*& mem, void** mapped,
                MemOwner owner) {
    VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bi.size = size;
    bi.usage = usage;
    VmaAllocationCreateInfo ai{};
    ai.usage = host_visible ? VMA_MEMORY_USAGE_AUTO_PREFER_HOST : VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
    if (host_visible) ai.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT;
    ai.pUserData = (void*)(uintptr_t)(owner + 1);
    uint32_t fam[2];
    share_concurrent(bi, fam);
    VmaAllocation a = nullptr;
    VmaAllocationInfo info{};
    if (vmaCreateBuffer(vma, &bi, &ai, &buffer, &a, &info) != VK_SUCCESS) return false;
    mem = (Mem*)a;
    if (mapped) *mapped = info.pMappedData;
    mem_account(owner, info.memoryType, (int64_t)info.size);
    object_made(1, "a buffer");
    return true;
}
void mem_buffer_free(VkBuffer buffer, Mem* mem) {
    if (mem) account_vma((VmaAllocation)mem, -1);
    vmaDestroyBuffer(vma, buffer, (VmaAllocation)mem);
}
void mem_flush(Mem* mem) { vmaFlushAllocation(vma, (VmaAllocation)mem, 0, VK_WHOLE_SIZE); }
void mem_invalidate(Mem* mem) { vmaInvalidateAllocation(vma, (VmaAllocation)mem, 0, VK_WHOLE_SIZE); }
namespace {
/// The heaps with the driver's budgets and usage (VK_EXT_memory_budget: the compositor and other processes count)
void heap_budgets(VkPhysicalDeviceMemoryProperties2& p, VkPhysicalDeviceMemoryBudgetPropertiesEXT& bp) {
    static const auto props2 =
        (PFN_vkGetPhysicalDeviceMemoryProperties2)get_instance_proc(dev.instance, "vkGetPhysicalDeviceMemoryProperties2");
    p = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2};
    bp = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT};
    p.pNext = &bp;
    props2(dev.physical, &p);
}
}  // namespace

void mem_fault_snapshot() {
    VkPhysicalDeviceMemoryProperties2 p;
    VkPhysicalDeviceMemoryBudgetPropertiesEXT bp;
    heap_budgets(p, bp);
    int64_t ours[2] = {};
    for (int o = 0; o < MO_N; o++)
        for (int c = 0; c < 2; c++) ours[c] += acct_bytes[o][c].load(std::memory_order_relaxed);
    for (uint32_t h = 0; h < p.memoryProperties.memoryHeapCount && h < VK_MAX_MEMORY_HEAPS; h++) {
        const bool local = p.memoryProperties.memoryHeaps[h].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT;
        logf("direct: fault: heap %u (%s, %llu MB): the driver's usage %llu MB, budget %llu MB; accounted for by this process "
             "(all %s heaps) %lld MB", h, local ? "device-local" : "host", (unsigned long long)(p.memoryProperties.memoryHeaps[h].size >> 20),
             (unsigned long long)(bp.heapUsage[h] >> 20),
             (unsigned long long)(bp.heapBudget[h] >> 20), local ? "device-local" : "host", (long long)(ours[local ? 0 : 1] >> 20));
    }
}

/// Free VRAM: the largest device-local heap's budget minus its usage (heap_budgets), plus the bytes of images already
/// waiting to be destroyed; sampled once a present (present path), read by the host (vk::GetVideoMemoryUse) for the game's cache
/// eviction patch
std::atomic<int64_t> vram_free_now{-1};
/// This process's own figures for the texture budget: the store's and the game's other images on the
/// device-local heaps less those waiting to be destroyed, the largest device-local heap's size, and this process's usage of
/// it (VK_EXT_memory_budget's heapUsage is the process's own)
std::atomic<int64_t> vram_textures_now{-1}, vram_heap_size{-1}, vram_usage_now{-1};
void mem_budget_sample() {
    VkPhysicalDeviceMemoryProperties2 p;
    VkPhysicalDeviceMemoryBudgetPropertiesEXT bp;
    heap_budgets(p, bp);
    int best = -1;
    for (uint32_t h = 0; h < p.memoryProperties.memoryHeapCount && h < VK_MAX_MEMORY_HEAPS; h++)
        if ((p.memoryProperties.memoryHeaps[h].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) &&
            (best < 0 || p.memoryProperties.memoryHeaps[h].size > p.memoryProperties.memoryHeaps[best].size))
            best = (int)h;
    if (best < 0) return;
    vram_textures_now.store(acct_bytes[MO_IMAGE_STORE][0].load(std::memory_order_relaxed), std::memory_order_relaxed);
    vram_heap_size.store((int64_t)p.memoryProperties.memoryHeaps[best].size, std::memory_order_relaxed);
    vram_usage_now.store((int64_t)bp.heapUsage[best], std::memory_order_relaxed);
    vram_free_now.store((int64_t)bp.heapBudget[best] - (int64_t)bp.heapUsage[best], std::memory_order_relaxed);
}

uint64_t mem_size(Mem* mem) {
    VmaAllocationInfo info{};
    if (mem) vmaGetAllocationInfo(vma, (VmaAllocation)mem, &info);
    return info.size;
}

}  // namespace vk
