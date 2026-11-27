// NVN's barriers as Vulkan memory dependencies: recording one (the translation: vk_barrier_dep.cpp).
#include "vk_barrier.h"

#include "vk_internal.h"

namespace hsd {

void record_dep(VkCommandBuffer cb, const Dep& d) {
    VkMemoryBarrier2 b{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
    b.srcStageMask = d.src, b.srcAccessMask = d.src_access, b.dstStageMask = d.dst, b.dstAccessMask = d.dst_access;
    VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    di.dependencyFlags = d.flags;
    di.memoryBarrierCount = 1, di.pMemoryBarriers = &b;
    vkCmdPipelineBarrier2(cb, &di);
}

}  // namespace hsd
