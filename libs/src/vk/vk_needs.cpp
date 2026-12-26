#include "host/host_Log.h"
#include "vk_needs.h"

#include <algorithm>
#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <string>

#include "os.h"
#include "vk_pool.h"
#include "vk_pstats.h"

namespace hsd {
namespace {

#define NEED_GROUP(group, structure, type, value, fields)                                                                                  \
    static_assert(type == value && sizeof(structure) == (16 + 4 * fields + 7) / 8 * 8, #structure " in vk_needs.inc");
#define NEED_CORE(index, field) static_assert(offsetof(VkPhysicalDeviceFeatures, field) == 4 * index, #field " in vk_needs.inc");
#define NEED_LIMIT(structure, offset, field, least) static_assert(offsetof(structure, field) == offset, #field " in vk_needs.inc");
#include "vk_needs.inc"

/// The feature structures, in one chain
struct Features {
#define NEED_GROUP(group, structure, type, value, fields) structure group{type};
#include "vk_needs.inc"
    explicit Features(VkBaseOutStructure* pExtra) {
        void** tail = &core.pNext;
#define NEED_GROUP(group, structure, type, value, fields)                                                                                  \
    if (static_cast<void*>(&group) != &core) *tail = &group, tail = &group.pNext;
#include "vk_needs.inc"
        *tail = pExtra;
    }
};
#define NEED_GROUP(group, structure, type, value, fields) using group##_t = structure;
#include "vk_needs.inc"
#define NEED_FEATURE(group, index, field) static_assert(offsetof(group##_t, field) == 16 + 4 * index, #field " in vk_needs.inc");
#include "vk_needs.inc"

bool has(const std::vector<VkExtensionProperties>& exts, const char* name) {
    return std::any_of(exts.begin(), exts.end(), [name](const VkExtensionProperties& e) { return !std::strcmp(e.extensionName, name); });
}

/// Comma-separated names of what is missing
struct Missing {
    std::string names;
    void Add(const std::string& name) { names += (names.empty() ? "" : ", ") + name; }
};

void check_extensions(const std::vector<VkExtensionProperties>& exts, std::vector<const char*>& want, Missing& missing) {
    static const char* const kNames[] = {
#define NEED_EXTENSION(name) #name,
#include "vk_needs.inc"
    };
    for (const char* name : kNames) {
        const bool older = !std::strcmp(name, VK_KHR_ROBUSTNESS_2_EXTENSION_NAME) && !has(exts, name);   // (its EXT name: the same structure)
        if (older) name = VK_EXT_ROBUSTNESS_2_EXTENSION_NAME;
        if (has(exts, name)) want.push_back(name);
        else missing.Add(name);
    }
}

void check_limits(Missing& missing) {
    VkPhysicalDeviceVulkan12Properties p12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_PROPERTIES};
    VkPhysicalDeviceProperties2 p2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
    p2.pNext = &p12;
    vkGetPhysicalDeviceProperties2(dev.physical, &p2);
    const VkPhysicalDeviceProperties& of_VkPhysicalDeviceProperties = p2.properties;
    const VkPhysicalDeviceVulkan12Properties& of_VkPhysicalDeviceVulkan12Properties = p12;
    const auto check = [&missing](const char* name, uint32_t value, uint32_t least) {
        if (value < least) missing.Add(std::string(name) + " of " + std::to_string(least) + " (it has " + std::to_string(value) + ")");
    };
#define NEED_LIMIT(structure, offset, field, least) check(#field, of_##structure.field, least);
#include "vk_needs.inc"
}

/// NVN's programs are written for 32 lanes. A stage runs at 32 because the GPU has no other width (NVIDIA) or because it can be asked
/// for (vertex stages may be 64 wide: RDNA2's driver pins the others only, and the translator handles these)
void check_subgroups(Missing& missing) {
    VkPhysicalDeviceDriverProperties drv{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES};
    VkPhysicalDeviceSubgroupSizeControlProperties sc{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBGROUP_SIZE_CONTROL_PROPERTIES};
    sc.pNext = &drv;
    VkPhysicalDeviceSubgroupProperties sg{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBGROUP_PROPERTIES};
    sg.pNext = &sc;
    VkPhysicalDeviceProperties2 p2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
    p2.pNext = &sg;
    vkGetPhysicalDeviceProperties2(dev.physical, &p2);
    caps.sg32_stages = sc.minSubgroupSize <= 32 && sc.maxSubgroupSize >= 32 ? sc.requiredSubgroupSizeStages : 0;
    caps.subgroup_size = sg.subgroupSize;
    caps.subgroup_max = std::max(sc.maxSubgroupSize, sg.subgroupSize);
    caps.driver_id = drv.driverID;
    constexpr VkShaderStageFlags kPinned =
        VK_SHADER_STAGE_FRAGMENT_BIT | VK_SHADER_STAGE_COMPUTE_BIT | VK_SHADER_STAGE_TASK_BIT_EXT | VK_SHADER_STAGE_MESH_BIT_EXT;
    const bool only32 = sc.minSubgroupSize == 32 && sc.maxSubgroupSize == 32;
    if (!only32 && (caps.sg32_stages & kPinned) != kPinned) missing.Add("subgroups of 32 in fragment, compute, task and mesh shaders");
}

}  // namespace

void device_fatal(const char* fmt, ...) {
    char b[2048];
    va_list a;
    va_start(a, fmt);
    std::vsnprintf(b, sizeof b, fmt, a);
    va_end(a);
    logf("direct: FATAL: %s", b);
    host::FlushLog();
    os_exit(88);
}

const VkPhysicalDeviceFeatures2* needs_resolve(const std::vector<VkExtensionProperties>& exts, std::vector<const char*>& want, VkBaseOutStructure* pExtra) {
    Missing missing;
    check_extensions(exts, want, missing);
    Features have(pExtra);
    vkGetPhysicalDeviceFeatures2(dev.physical, &have.core);
    static Features on(pExtra);
#define NEED_CORE(index, field)                                                                                                            \
    if (have.core.features.field) on.core.features.field = VK_TRUE;                                                                        \
    else missing.Add(#field);
#define NEED_FEATURE(group, index, field)                                                                                                  \
    if (have.group.field) on.group.field = VK_TRUE;                                                                                        \
    else missing.Add(#field);
#include "vk_needs.inc"
    check_limits(missing);
    check_subgroups(missing);
    if (!missing.names.empty())
        device_fatal("the driver of %s lacks what this game needs: %s. Update the graphics driver; the game runs on AMD's RDNA2 (RX 6000), "
                     "NVIDIA's RTX 3000 series and newer", dev.props.deviceName, missing.names.c_str());
    if (pstats_asked()) {
        on.core.features.pipelineStatisticsQuery = have.core.features.pipelineStatisticsQuery;
        on.mesh.meshShaderQueries = have.mesh.meshShaderQueries;
        caps.mesh_queries = have.mesh.meshShaderQueries;
    }
    return &on.core;
}

}  // namespace hsd
