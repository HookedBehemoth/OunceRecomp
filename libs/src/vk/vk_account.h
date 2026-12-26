// Who a byte of GPU memory is counted to (vk_vma.cpp).
#pragma once

#include <atomic>
#include <cstdint>

#include <vulkan/vulkan.h>

namespace vk {

struct Mem;   // (a VmaAllocation)
bool vma_init();
/// Memory by owner. Each allocation of device memory and each of the back end's larger heap allocations is counted to an
/// owner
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
    MO_OTHER,       // (the default: shots, dumps and readbacks)
    // (the process's own memory: mem_account_main)
    MO_M_LISTS,
    MO_M_SCRATCH,   // (the store readers' scratch)
    MO_M_SHADERS,   // (the variants' SPIR-V and constants, kept)
    MO_N
};
/// bytes of Vulkan memory type `type` made, or freed when negative. Lock-free
void mem_account(MemOwner owner, uint32_t type, int64_t bytes);
/// The bytes counted to each owner: device-local, host, and the process's own
void mem_owners(int64_t device[MO_N], int64_t host[MO_N], int64_t process[MO_N]);
void mem_account_main(MemOwner owner, int64_t bytes);
/// A file mapped for reading: named in the main memory line, not summed (its resident part is not known)
void mem_main_mapped(size_t n);
bool mem_image(const VkImageCreateInfo& ci, VkImage& image, Mem*& mem, MemOwner owner = MO_OTHER);
void mem_image_free(VkImage image, Mem* mem);
/// The transient pool over the storage addresses from lo, once: its memory type (one of type_bits) and, for the game's buffer uses of
/// the range (OoT's tile light data), a sparse buffer over it. Its blocks get memory when something is in them first
void mem_pool_make(uint64_t lo, uint64_t size, uint32_t type_bits);
uint64_t mem_pool_size();
/// An image bound in the pool at offset (false: a memory type or alignment it cannot take, past its end)
bool mem_pool_bind(VkImage image, uint64_t offset, const VkMemoryRequirements& req);
/// A buffer use of the pool's range, its blocks given memory (false: not in the range), and the virtual range {lo, hi, delta} the
/// draws and dispatches push for the programs' device addresses ({0, 0, 0} before the pool is made)
bool mem_pool_buffer_use(uint64_t gpu, uint64_t size);
void mem_pool_window(uint64_t out[3]);
/// A buffer; host_visible: mapped (host-cached for reads where the device has it)
bool mem_buffer(uint64_t size, VkBufferUsageFlags usage, bool host_visible, VkBuffer& buffer, Mem*& mem, void** mapped,
                MemOwner owner = MO_OTHER);
void mem_buffer_free(VkBuffer buffer, Mem* mem);
void mem_flush(Mem* mem);
void mem_invalidate(Mem* mem);
uint64_t mem_size(Mem* mem);
void mem_budget_sample();   // (free VRAM once a present)
extern std::atomic<int64_t> vram_textures_now, vram_heap_size, vram_usage_now;   // (vk::GetVideoMemoryUse)
extern std::atomic<int64_t> vram_free_now;
extern std::atomic<int64_t> st_objects;   // (Vulkan objects made since the start: images, views, buffers, pools, command buffers)

/// A buffer in device-local, host-visible memory (the BAR) where there is one, mapped, with its device address
bool mapped_buffer(VkDeviceSize size, VkBufferUsageFlags usage, VkBuffer& buffer, VkDeviceMemory& memory, uint8_t*& map,
                   VkDeviceAddress& address, MemOwner owner);
/// One of them destroyed and its memory freed (the GPU is past it)
void mapped_buffer_free(VkBuffer buffer, VkDeviceMemory memory, MemOwner owner);

}  // namespace vk
