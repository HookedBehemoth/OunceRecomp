// What the GPU's driver must have (vk_needs.inc, the table): asked once, before the device is made.
#pragma once

#include <vector>

#include "vk_internal.h"

namespace hsd {

/// The device cannot run the game: the log says why, and the game ends
[[noreturn]] void device_fatal(const char* fmt, ...) __attribute__((format(printf, 1, 2)));

/// The table against dev.physical; the game ends when something is missing. Adds the extensions to `want` and gives the features to
/// make the device with: the table's, `pExtra` (more structures, filled here), and the statistics that debug.pstats asks for
const VkPhysicalDeviceFeatures2* needs_resolve(const std::vector<VkExtensionProperties>& exts, std::vector<const char*>& want, VkBaseOutStructure* pExtra);

}  // namespace hsd
