// What the renderer shares across its topics. The device and the loaded functions are vk_device.h; the memory accounts
// are vk_account.h. This file keeps the calls between topics.
#pragma once

#include <atomic>
#include <cstdint>
#include <vector>

#include <vulkan/vulkan.h>

#include "nn/gfx/gfx_Enum.h"
#include "vk_Queue.h"
#include "vk_PoolClass.h"
#include "vk_Texture.h"
#include "vk_TextureView.h"
#include "vk_device.h"
#include "vk_account.h"

namespace vk {

// ---- vk_sync.cpp: the queues' timelines, the engine's queues and fences ----
void sync_init();
uint64_t sync_pushed(bool on_compute = false);      // (timeline values sent)
uint64_t sync_completed(bool on_compute = false);   // (reached on the GPU)
bool sync_wait_value(uint64_t value, uint64_t timeout_ns, bool on_compute = false);
/// A submission that signals the next timeline value, handed to the sender thread (submitted in value order); the value
uint64_t sync_send(uint64_t wait_value, const VkCommandBuffer* cbs = nullptr, uint32_t n = 0);
/// The work handed to the sender and not submitted yet, submitted now (queue_mu held): before any other use of the queue
void sync_send_handed();
/// The host's present, run in its queue's order (present_run)
void sync_present(vk::NativeQueue* queue, const vk::Texture& t, const int crop[4]);

// ---- vk_lists.cpp ----
/// Per present: the job lists with draws that ended two presents back or earlier and that no list called, logged by pass key
void lists_present(uint64_t n);

// ---- vk_present.cpp ----
void present_start(bool window);
void shots_init();   // (vk_Options.h ShotOptions; before the swapchain is made)
void present_resize(int width, int height);
void present(vk::NativeQueue* queue, const vk::Texture& t, const int crop[4]);   // (vk::Present: noted, run in the queue's order)
/// The present's GPU work, when every submission handed to its queue before it has been sent (vk_sync.cpp's mu held)
void present_run(const vk::Texture& t, const int crop[4]);
bool shots_anchor_seen();   // (vk::SetShotsAnchor was called)
uint64_t present_count();   // (presents the host asked for so far: the frame number)

// ---- vk_memory.cpp: the memory pools' Vulkan backing by class (libs/include/vk/vk_PoolClass.h, docs/graphics/memory.md) ----
/// What a list's command does with a pool range it binds or names (a write use of an uploaded pool is fatal)
enum MemUse : uint8_t {
    MU_UNIFORM, MU_VERTEX, MU_INDEX, MU_INDIRECT, MU_STORAGE, MU_STORAGE_WRITTEN, MU_COPY_SRC, MU_COPY_DST, MU_FILL, MU_TEXELS, MU_CONDITION,
    MU_TASK_RECORD, MU_KINDS
};
using List = nn::gfx::NativeCommandList;
bool memory_init();
bool memory_in_region(uint64_t gpu);   // (diagnosis: a region holds gpu now)
/// [gpu, gpu + size) is in one pool the GPU can use: for candidates a program picks among at
/// run time (descriptor tables, report addresses), which may name memory no GPU work uses. No error when not
bool memory_holds(uint64_t gpu, uint64_t size);
/// [gpu, gpu + size) as its region's buffer and offset (or device address). Fatal when no pool the GPU can use
/// holds it, or for a write use of an uploaded pool
void memory_span(MemUse use, uint64_t gpu, uint64_t size, VkBuffer& buffer, VkDeviceSize& offset);
// (vk_pass.cpp's call still names its list)
inline void memory_span(List*, MemUse use, uint64_t gpu, uint64_t size, VkBuffer& buffer, VkDeviceSize& offset) { memory_span(use, gpu, size, buffer, offset); }
VkDeviceAddress memory_address(MemUse use, uint64_t gpu, uint64_t size);
/// The same for a storage buffer, which its program reaches by its address: checked only. One in the transient pool's range
/// is reached through the pool's own buffer
void memory_storage(bool written, uint64_t gpu, uint64_t size);
/// The pool that holds an address, and its class (false: none)
bool memory_pool_class(uint64_t addr, uint64_t& base, uint64_t& size, uint32_t& flags, vk::PoolClass& cls);
/// [gpu, gpu + size) is in one pool the CPU and the GPU share one copy of (host-cached, mapped): the CPU may write it
bool memory_one_copy(uint64_t gpu, uint64_t size);
/// The uploaded pools' first copies and the ranges named by memory_upload since the last one, recorded just before a vkQueueSubmit2
/// (sender thread): VK_NULL_HANDLE when nothing is due; its staging is released once timeline_value completes
VkCommandBuffer memory_prepare_submit(uint64_t timeline_value);
bool memory_uploads_due();

}  // namespace vk
