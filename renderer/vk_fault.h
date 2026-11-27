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
/// At a lost device: the driver's fault info, the ring's ranges at each address, and the ring to the run folder
void fault_report(const char* why);

}  // namespace hsd
