// The GPU's hardware counters by pass (debug.pass_counters, VK_KHR_performance_query), in place of vk_passtime's times: how much
// a pass computes, how busy the shader units are, what it moves to and from the card's memory and how often the caches had it.
//
// A query goes from one unit of work's end to the next one's, under the units and labels of vk_passtime.h. The GPU runs empty
// between two units, so the frame is slower than without; the numbers of a unit are its own. The counters are measured in sets
// that one pass over a command buffer can count, one set after the other over some presents each. The compute queue has no
// counters: its lists go to the graphics queue. Written to passcounters.csv in the run's folder
#pragma once

#include <cstdint>
#include <vector>

#include <vulkan/vulkan.h>

#include "vk_passtime.h"

namespace vk {

bool passcount_asked();
/// Before vkCreateDevice: the extension, and its features put in front of the chain
void passcount_device_extensions(const std::vector<VkExtensionProperties>& have, std::vector<const char*>& want, void**& tail);
/// After it
void passcount_init();

/// The presents that measuring all the sets takes
uint64_t passcount_presents();
/// A primary command buffer's start, a unit of work's end in it, and its own end
void passcount_top(VkCommandBuffer cb);
void passcount_end(VkCommandBuffer cb, const PassLabel& l);
void passcount_bottom(VkCommandBuffer cb);
/// The n-th present since measuring began
void passcount_present(uint64_t n);
/// The GPU is past the last one: the file is written
void passcount_write();

}  // namespace vk
