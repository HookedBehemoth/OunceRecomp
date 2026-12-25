// Images and buffers in Vulkan Memory Allocator's blocks (v3.3.0, OUNCE_VMA_HEADERS): device-local images, host-visible
// buffers (staging, dumps). Its Vulkan functions come from vkGetInstanceProcAddr.
#define VMA_IMPLEMENTATION
#define VMA_STATIC_VULKAN_FUNCTIONS 0
#define VMA_DYNAMIC_VULKAN_FUNCTIONS 1
#include "vk_check.h"
#include "vk_internal.h"
#include "vk_fault.h"
#include "os.h"
#include "host.h"   // (hos_mem_ledger: libs/src/ounce/ounce_MemoryReport.cpp)
#include "vk_list_api.h"    // (GPU_TRANSIENT_BLOCK)
#include <vk_mem_alloc.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <vector>

namespace hsd {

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
void mem_main_mapped(size_t n) { mapped_bytes.fetch_add((int64_t)n, std::memory_order_relaxed); }

bool vma_init() {
    VmaVulkanFunctions f{};
    f.vkGetInstanceProcAddr = get_instance_proc;
    f.vkGetDeviceProcAddr = vkGetDeviceProcAddr;
    VmaAllocatorCreateInfo ci{};
    ci.flags = VMA_ALLOCATOR_CREATE_BUFFER_DEVICE_ADDRESS_BIT | (dev.memory_budget ? VMA_ALLOCATOR_CREATE_EXT_MEMORY_BUDGET_BIT : 0);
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
// GPU_TRANSIENT_BLOCK of the range, each its own vkAllocateMemory outside VMA's blocks (nothing else may land in them), made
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
uint64_t pool_bytes = 0, pool_lo = 0;
int pool_type = -1;
VkBuffer pool_buffer = VK_NULL_HANDLE;
VkDeviceAddress pool_address = 0;
std::atomic<uint64_t> pool_window_lo{0}, pool_window_hi{0}, pool_window_delta{0};

/// block b's memory, allocated (and bound into the sparse buffer) when it has none (pool_mu held)
bool pool_block(uint64_t b) {
    if (pool_blocks[b]) return true;
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize = std::min<uint64_t>(GPU_TRANSIENT_BLOCK, pool_bytes - b * GPU_TRANSIENT_BLOCK);
    ai.memoryTypeIndex = (uint32_t)pool_type;
    VkMemoryAllocateFlagsInfo fi{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO};
    fi.flags = VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT;   // (the sparse buffer is reached by device address)
    if (pool_buffer) ai.pNext = &fi;
    if (vkAllocateMemory(dev.device, &ai, nullptr, &pool_blocks[b]) != VK_SUCCESS) {
        pool_blocks[b] = VK_NULL_HANDLE;
        logf("direct: transient pool: block %llu (%llu MB) not allocated", (unsigned long long)b, (unsigned long long)(ai.allocationSize >> 20));
        return false;
    }
    mem_account(MO_TRANSIENT, (uint32_t)pool_type, (int64_t)ai.allocationSize);
    logf("direct: transient pool: block %llu of %zu allocated (%llu MB) at present %llu", (unsigned long long)b, pool_blocks.size(),
         (unsigned long long)(ai.allocationSize >> 20), (unsigned long long)present_count());
    if (pool_buffer) {   // (into the buffer before any later submission: the bind's fence is waited for here)
        VkSparseMemoryBind mb{};
        mb.resourceOffset = b * GPU_TRANSIENT_BLOCK, mb.size = ai.allocationSize, mb.memory = pool_blocks[b];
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
        if (r != VK_SUCCESS) logf("direct: transient pool: block %llu not bound into the pool's buffer (%d)", (unsigned long long)b, (int)r);
        else fault_note(VK_OBJECT_TYPE_BUFFER, (uint64_t)pool_buffer, pool_address + mb.resourceOffset, mb.size, true);   // (HOOKSHOT_GPU_FAULT)
    }
    return true;
}
}  // namespace

/// (vk_image.cpp image_pool_range, once the pool is made) the range's storage addresses start at lo: the sparse buffer over
/// it, and the virtual range draws and dispatches push (false: no sparse buffer; buffer uses of the range stay unserved)
bool mem_pool_buffer_make(uint64_t lo) {
    std::lock_guard lk(pool_mu);
    if (pool_type < 0 || pool_buffer) return pool_buffer != VK_NULL_HANDLE;
    pool_lo = lo;
    VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bi.flags = VK_BUFFER_CREATE_SPARSE_BINDING_BIT | VK_BUFFER_CREATE_SPARSE_RESIDENCY_BIT;
    bi.size = pool_bytes;
    bi.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT |
               VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    uint32_t fam[2];
    share_concurrent(bi, fam);
    VkBuffer b = VK_NULL_HANDLE;
    if (vkCreateBuffer(dev.device, &bi, nullptr, &b) != VK_SUCCESS) return logf("direct: transient pool: no sparse buffer"), false;
    VkMemoryRequirements req{};
    vkGetBufferMemoryRequirements(dev.device, b, &req);
    if (!(req.memoryTypeBits >> pool_type & 1) || GPU_TRANSIENT_BLOCK % std::max<VkDeviceSize>(req.alignment, 1)) {
        logf("direct: transient pool: its memory type %d or its blocks do not suit a sparse buffer (types %#x, alignment %llu)",
             pool_type, req.memoryTypeBits, (unsigned long long)req.alignment);
        vkDestroyBuffer(dev.device, b, nullptr);
        return false;
    }
    for (VkDeviceMemory m : pool_blocks)
        if (m) {   // (blocks made before the buffer have no device-address flag: not expected, the range is named first)
            logf("direct: transient pool: blocks were allocated before its buffer: buffer uses stay unserved");
            vkDestroyBuffer(dev.device, b, nullptr);
            return false;
        }
    VkBufferDeviceAddressInfo da{VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO};
    da.buffer = b;
    pool_buffer = b, pool_address = vkGetBufferDeviceAddress(dev.device, &da);
    object_made(1, "the transient pool's buffer");
    pool_window_delta.store(pool_address - lo, std::memory_order_relaxed);
    pool_window_hi.store(lo + pool_bytes, std::memory_order_relaxed);
    pool_window_lo.store(lo, std::memory_order_release);
    logf("direct: transient pool: a sparse buffer over its %llu MB serves the game's buffer uses of the range (device address %#llx)",
         (unsigned long long)(pool_bytes >> 20), (unsigned long long)pool_address);
    return true;
}
/// a buffer use of [gpu, gpu + size): true when it lies in the pool's range and its blocks are in the buffer (allocated now if not)
bool mem_pool_buffer_use(uint64_t gpu, uint64_t size) {
    const uint64_t lo = pool_window_lo.load(std::memory_order_acquire);
    if (!lo || gpu < lo || size > pool_window_hi.load(std::memory_order_relaxed) - gpu) return false;
    std::lock_guard lk(pool_mu);
    for (uint64_t b = (gpu - lo) / GPU_TRANSIENT_BLOCK; b <= (gpu - lo + size - 1) / GPU_TRANSIENT_BLOCK; b++)
        if (!pool_block(b)) return false;
    return true;
}
/// the virtual range draws and dispatches push (bda_emit.h Pushed: lo, hi, delta; all 0 without the buffer)
void mem_pool_window(uint64_t out[3]) {
    out[0] = pool_window_lo.load(std::memory_order_acquire);
    out[1] = out[0] ? pool_window_hi.load(std::memory_order_relaxed) : 0;
    out[2] = out[0] ? pool_window_delta.load(std::memory_order_relaxed) : 0;
}
bool mem_pool_make(uint64_t size, uint32_t type_bits) {
    std::lock_guard lk(pool_mu);
    if (pool_type >= 0) return size <= pool_bytes;
    int type = -1;
    for (int pass = 0; pass < 2 && type < 0; pass++)   // (device-local and not host-visible first: VRAM only)
        for (uint32_t i = 0; i < dev.memory.memoryTypeCount; i++) {
            const VkMemoryPropertyFlags f = dev.memory.memoryTypes[i].propertyFlags;
            if (!(type_bits >> i & 1) || !(f & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)) continue;
            if (pass == 0 && (f & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT)) continue;
            type = (int)i;
            break;
        }
    if (type < 0) return false;
    pool_bytes = size, pool_type = type;
    pool_blocks.assign((size + GPU_TRANSIENT_BLOCK - 1) / GPU_TRANSIENT_BLOCK, VK_NULL_HANDLE);
    return true;
}
uint64_t mem_pool_size() { return pool_bytes; }
bool mem_pool_bind(VkImage image, uint64_t offset, const VkMemoryRequirements& req) {
    std::lock_guard lk(pool_mu);
    const uint64_t b = offset / GPU_TRANSIENT_BLOCK, in = offset % GPU_TRANSIENT_BLOCK;
    if (pool_type < 0 || !(req.memoryTypeBits >> pool_type & 1) || offset % std::max<VkDeviceSize>(req.alignment, 1) ||
        offset + req.size > pool_bytes || in + req.size > GPU_TRANSIENT_BLOCK)
        return false;
    if (!pool_block(b)) return false;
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
/// The heaps with their budgets and usage: the driver's (VK_EXT_memory_budget, so the compositor and other processes
/// count), or without it an estimate as VMA makes one: 80% of a heap's size, and the back end's accounted bytes with the
/// free room in VMA's blocks on the largest heap of each kind (device-local, host)
void heap_budgets(VkPhysicalDeviceMemoryProperties2& p, VkPhysicalDeviceMemoryBudgetPropertiesEXT& bp) {
    static PFN_vkGetPhysicalDeviceMemoryProperties2 props2 =
        (PFN_vkGetPhysicalDeviceMemoryProperties2)get_instance_proc(dev.instance, "vkGetPhysicalDeviceMemoryProperties2");
    p = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2};
    bp = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT};
    if (dev.memory_budget) p.pNext = &bp;
    if (props2) props2(dev.physical, &p);
    else p.memoryProperties = dev.memory;
    if (dev.memory_budget && props2) return;
    VmaBudget vb[VK_MAX_MEMORY_HEAPS] = {};
    if (vma) vmaGetHeapBudgets(vma, vb);
    int largest[2] = {-1, -1};
    int64_t used[2] = {};
    for (uint32_t h = 0; h < p.memoryProperties.memoryHeapCount && h < VK_MAX_MEMORY_HEAPS; h++) {
        const VkMemoryHeap& m = p.memoryProperties.memoryHeaps[h];
        const int c = m.flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT ? 0 : 1;
        bp.heapBudget[h] = m.size / 10 * 8;
        used[c] += (int64_t)vb[h].statistics.blockBytes - (int64_t)vb[h].statistics.allocationBytes;
        if (largest[c] < 0 || m.size > p.memoryProperties.memoryHeaps[largest[c]].size) largest[c] = (int)h;
    }
    for (int o = 0; o < MO_N; o++)
        for (int c = 0; c < 2; c++) used[c] += acct_bytes[o][c].load(std::memory_order_relaxed);
    for (int c = 0; c < 2; c++)
        if (largest[c] >= 0) bp.heapUsage[largest[c]] = (VkDeviceSize)std::max<int64_t>(used[c], 0);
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
        logf("direct: fault: heap %u (%s, %llu MB): the driver's usage %llu MB (%s), budget %llu MB; accounted for by this process "
             "(all %s heaps) %lld MB", h, local ? "device-local" : "host", (unsigned long long)(p.memoryProperties.memoryHeaps[h].size >> 20),
             (unsigned long long)(bp.heapUsage[h] >> 20), dev.memory_budget ? "VK_EXT_memory_budget" : "estimated",
             (unsigned long long)(bp.heapBudget[h] >> 20), local ? "device-local" : "host", (long long)(ours[local ? 0 : 1] >> 20));
    }
}

/// Free VRAM: the largest device-local heap's budget minus its usage (heap_budgets), plus the bytes of images already
/// waiting to be destroyed; sampled once a present (present path), read by the host (gpu_vram_free) for the game's cache
/// eviction patch
std::atomic<int64_t> vram_free_now{-1};
/// This process's own figures for the texture budget (gpu_vram_textures): the store's and the game's other images on the
/// device-local heaps less those waiting to be destroyed, the largest device-local heap's size, and this process's usage of
/// it (VK_EXT_memory_budget's heapUsage is the process's own)
std::atomic<int64_t> vram_textures_now{-1}, vram_heap_size{-1}, vram_usage_now{-1};
void mem_budget_sample(int64_t pending) {
    VkPhysicalDeviceMemoryProperties2 p;
    VkPhysicalDeviceMemoryBudgetPropertiesEXT bp;
    heap_budgets(p, bp);
    int best = -1;
    for (uint32_t h = 0; h < p.memoryProperties.memoryHeapCount && h < VK_MAX_MEMORY_HEAPS; h++)
        if ((p.memoryProperties.memoryHeaps[h].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) &&
            (best < 0 || p.memoryProperties.memoryHeaps[h].size > p.memoryProperties.memoryHeaps[best].size))
            best = (int)h;
    if (best < 0) return;
    vram_textures_now.store(acct_bytes[MO_IMAGE_STORE][0].load(std::memory_order_relaxed) - pending, std::memory_order_relaxed);
    vram_heap_size.store((int64_t)p.memoryProperties.memoryHeaps[best].size, std::memory_order_relaxed);
    vram_usage_now.store((int64_t)bp.heapUsage[best] - pending, std::memory_order_relaxed);
    vram_free_now.store((int64_t)bp.heapBudget[best] - (int64_t)bp.heapUsage[best] + pending, std::memory_order_relaxed);
}

/// The device-local heaps: the driver's usage and budget (heap_budgets), and VMA's blocks and allocations in them
void mem_stats(char* out, size_t cap) {
    VkPhysicalDeviceMemoryProperties2 p;
    VkPhysicalDeviceMemoryBudgetPropertiesEXT bp;
    heap_budgets(p, bp);
    VmaTotalStatistics st{};
    if (vma) vmaCalculateStatistics(vma, &st);
    int k = std::snprintf(out, cap, "memory (MB):");
    for (uint32_t h = 0; h < p.memoryProperties.memoryHeapCount && h < VK_MAX_MEMORY_HEAPS; h++) {
        const VmaStatistics& s = st.memoryHeap[h].statistics;
        k += std::snprintf(out + k, k < (int)cap ? cap - k : 0, " heap %u (%s, %llu): driver usage %llu of budget %llu, VMA blocks %llu "
                           "(%u), allocations %llu (%u);", h,
                           p.memoryProperties.memoryHeaps[h].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT ? "device-local" : "host",
                           (unsigned long long)(p.memoryProperties.memoryHeaps[h].size >> 20),
                           (unsigned long long)(bp.heapUsage[h] >> 20), (unsigned long long)(bp.heapBudget[h] >> 20),
                           (unsigned long long)(s.blockBytes >> 20), s.blockCount, (unsigned long long)(s.allocationBytes >> 20),
                           s.allocationCount);
    }
}

// VRAM: VMA's blocks count whole with the driver, so their free room is added to the owners' sum; what is left as
// "unaccounted" is the driver's own (command buffers, shader objects, descriptor state, the swapchain) or an owner missing.
// Main memory: os_mem_use_get, whose counters cost nothing to read. The guest's memory is anonymous (native host mappings,
// libs/src/guest/guest_Memory.cpp), so the anonymous pages are split three ways: the guest's (hos_mem_ledger's resident figures, by mincore:
// program, system region, heap, address regions, VAMM region), ours (the owners' counters and the host's ledger) and the rest.
// The Vulkan host heaps are system memory the driver maps without it counting as resident, so they are printed apart.
void mem_owner_stats(char* vram, char* main_mem, char* counts, size_t cap) {
    VkPhysicalDeviceMemoryProperties2 p;
    VkPhysicalDeviceMemoryBudgetPropertiesEXT bp;
    heap_budgets(p, bp);
    VmaBudget vb[VK_MAX_MEMORY_HEAPS] = {};
    if (vma) vmaGetHeapBudgets(vma, vb);
    int64_t usage[2] = {}, sum[3] = {}, slack[2] = {}, b[MO_N][3];
    for (uint32_t h = 0; h < p.memoryProperties.memoryHeapCount && h < VK_MAX_MEMORY_HEAPS; h++) {
        const int c = p.memoryProperties.memoryHeaps[h].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT ? 0 : 1;
        usage[c] += (int64_t)bp.heapUsage[h];
        slack[c] += (int64_t)vb[h].statistics.blockBytes - (int64_t)vb[h].statistics.allocationBytes;
    }
    for (int o = 0; o < MO_N; o++)
        for (int c = 0; c < 3; c++) sum[c] += b[o][c] = acct_bytes[o][c].load(std::memory_order_relaxed);
    ImageSplit im;
    image_mem_split(im);
    char* out = vram;
    size_t k = 0;
    const auto put = [&](const char* fmt, auto... a) {
        const int n = std::snprintf(out + k, k < cap ? cap - k : 0, fmt, a...);
        if (n > 0) k += (size_t)n;
    };
    const auto mb = [](int64_t v) { return (long long)(v / (1 << 20)); };
    const auto M = [](uint64_t v) { return (long long)(v >> 20); };

    // (the counters are the sum, the walk only splits it: what the walk missed goes with "other")
    uint64_t walked = im.placeholder;
    for (uint64_t v : im.kind) walked += v;
    const int64_t unwalked = b[MO_IMAGE_STORE][0] + b[MO_IMAGE][0] + b[MO_OTHER][0] - (int64_t)walked;
    put("vram (MB): textures: store %lld, terrain %lld, glyphs %lld, texel writes %lld, copied or cleared %lld, never written %lld, "
        "placeholder %.2f; targets: transient pool %lld allocated, in use %lld (shadow maps %lld, other depth %lld, colour %lld), "
        "outside it depth %lld, colour %lld; buffers: arenas %lld, task pools %lld, constants %lld, tables %lld, pool "
        "buffers %lld, others' on these heaps %lld; shots, dumps, offscreen and images beside the walk %lld; room free in VMA's blocks %lld",
        M(im.kind[ImageSplit::STORE]), M(im.kind[ImageSplit::TERRAIN]), M(im.kind[ImageSplit::GLYPH]), M(im.kind[ImageSplit::TEXELS]),
        M(im.kind[ImageSplit::COPIED]), M(im.kind[ImageSplit::NEVER]), im.placeholder / 1048576.0, mb(b[MO_TRANSIENT][0]),
        M(im.pool_use[0] + im.pool_use[1] + im.pool_use[2]), M(im.pool_use[0]), M(im.pool_use[1]), M(im.pool_use[2]),
        M(im.kind[ImageSplit::TARGET_DEPTH]), M(im.kind[ImageSplit::TARGET_COLOUR]), mb(b[MO_ARENA][0]), mb(b[MO_TASK][0]),
        mb(b[MO_CONST][0]), mb(b[MO_TABLES][0]), mb(b[MO_POOL_MEM][0]),
        mb(b[MO_QUERY][0] + b[MO_UPLOAD][0]), mb(unwalked), mb(slack[0]));
    {   // (the difference taken of the MB printed, so the three figures add up as read)
        const long long acc = mb(sum[0] + slack[0]), use = mb(usage[0]);
        put("; accounted %lld of driver usage %lld: unaccounted %lld (the driver's: command buffers, shader objects, the swapchain)",
            acc, use, use - acc);
    }

    // ---- main memory ----
    os_mem_use mu;
    os_mem_use_get(&mu);
    const long long rss = (long long)(mu.resident >> 20), anon = (long long)(mu.private_bytes >> 20),
                    file = (long long)(mu.file_bytes >> 20), shmem = (long long)(mu.shared_bytes >> 20);
    char host_part[512];
    hos_mem_figures g{};
    hos_mem_ledger(host_part, sizeof host_part, &g);
    int64_t store_live[2], store_res[2];
    memory_storage_bytes(store_live, store_res);
    const int64_t ours = sum[2] + (int64_t)im.table + (int64_t)g.ours;
    const uint64_t guest = g.res_program + g.res_system + g.res_heap + g.res_regions + g.res_vamm;
    out = main_mem, k = 0;
    put("main memory (MB): process %lld resident = anonymous %lld + file %lld + shared %lld; anonymous = the guest %lld + ours "
        "%lld + unaccounted %lld; the guest (resident): program %lld, system %lld, heap %lld, address regions %lld, VAMM %lld; of it "
        "pool storage: uploaded %lld (of %lld live), host-only %lld (of %lld); the guest is told: used %lld of %lld (mapped pages "
        "%lld), address space handed out %lld; ours: back end: lists %lld, store scratch %lld, shader code %lld, image records "
        "%lld; host: %s; unaccounted: the driver's and the C library's heaps, stacks, tables not counted; file: the program's code "
        "and the store's maps (%lld mapped)",
        rss, anon, file, shmem, M(guest), mb(ours), anon - M(guest) - mb(ours), M(g.res_program), M(g.res_system), M(g.res_heap),
        M(g.res_regions), M(g.res_vamm), mb(store_res[0]), mb(store_live[0]), mb(store_res[1]), mb(store_live[1]), M(g.used_told),
        M(g.total_told), M(g.pages), M(g.handed_out), mb(b[MO_M_LISTS][2]), mb(b[MO_M_SCRATCH][2]), mb(b[MO_M_SHADERS][2]),
        M(im.table), host_part, mb(mapped_bytes.load(std::memory_order_relaxed)));
    {
        const long long acc = mb(sum[1] + slack[1]), use = mb(usage[1]);
        put("; the Vulkan host heaps (system memory the driver maps, not in the resident figures): uploads %lld, query reports %lld, "
            "other %lld, room free in VMA's blocks %lld: accounted %lld of driver usage %lld: unaccounted %lld", mb(b[MO_UPLOAD][1]),
            mb(b[MO_QUERY][1]), mb(sum[1] - b[MO_UPLOAD][1] - b[MO_QUERY][1]), mb(slack[1]), acc, use, use - acc);
    }

    // ---- counts ----
    out = counts, k = 0;
    put("memory counts: allocations:");
    for (int o = 0; o < MO_M_LISTS; o++)
        put(" %s %lld%s", kOwnerNames[o], (long long)(acct_count[o][0].load(std::memory_order_relaxed) + acct_count[o][1].load(std::memory_order_relaxed)),
            o + 1 < MO_M_LISTS ? "," : "");
    put("; images %llu", (unsigned long long)im.images);
}

uint64_t mem_size(Mem* mem) {
    VmaAllocationInfo info{};
    if (mem) vmaGetAllocationInfo(vma, (VmaAllocation)mem, &info);
    return info.size;
}

}  // namespace hsd
