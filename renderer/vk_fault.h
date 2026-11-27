// A lost device's evidence (a debug aid, on with the environment variable HOOKSHOT_GPU_FAULT=1).
//
// With VK_EXT_device_address_binding_report the driver reports every bind and unbind of a GPU virtual address range
// (images, buffers, memory, sparse binds) through a debug messenger; each report goes into an in-memory ring (no per-event
// output). At a lost device or an abort the ring is written to gpu_fault_ring.tsv in the working directory (the run
// folder), and with VK_EXT_device_fault the driver's fault addresses are logged with the ring's last bind and unbind
// of a range that holds each. Off: nothing is enabled and nothing is recorded.
#pragma once

#include <vector>

#include <vulkan/vulkan.h>

namespace hsd {

/// Before the device's features query and vkCreateDevice: the two extensions and their feature structs (the query fills
/// them), when on and the device has them. The instance needs VK_EXT_debug_utils (vk_check.cpp enables it when present)
void fault_device_extensions(const std::vector<VkExtensionProperties>& exts, std::vector<const char*>& want, void**& tail);
/// After vkCreateInstance: the messenger for the binding reports (when on)
void fault_instance_made(VkInstance instance);
/// After vkCreateDevice: the device's fault-info entry point, the abort handler
void fault_device_made();
/// At a lost device: the driver's fault info, the ring's ranges at each address, the presents' last blits, and the ring
/// to the run folder
void fault_report(const char* why);
/// (when on) A bind or unbind the driver does not report, into the ring with flags bit 31 ("ours"): the transient pool's
/// sparse page binds (the driver reports only the sparse buffer's virtual range at its creation)
void fault_note(uint32_t object_type, uint64_t handle, uint64_t base, uint64_t size, bool bind);
/// (when on) What a present's command buffer reads: the blit's source image (0: none) and its size; the last 32 are kept and
/// logged at a lost device with the ring's newest bind and unbind of that image
void fault_present_note(uint64_t number, uint64_t image, uint32_t w, uint32_t h, uint64_t dst);
/// HOOKSHOT_GPU_FAULT is on (the checks below cost nothing when off)
bool fault_on();
/// (when on) A queue submission: what sent it, its timeline values, chunks and command buffers (the first); the last 16 are
/// logged at a lost device with the timeline value the GPU reached
void fault_submit_note(const char* what, uint64_t first_value, uint64_t last_value, uint32_t chunks, uint32_t cbs, uint64_t cb0);
/// (vk_vma.cpp) At a lost device: per heap, the driver's usage (VK_EXT_memory_budget) against the bytes this process
/// accounted for, logged
void mem_fault_snapshot();
/// (vk_sync.cpp) The queue's timeline semaphore
VkSemaphore timeline_semaphore();

}  // namespace hsd
