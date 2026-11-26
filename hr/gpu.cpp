// The device (gpu.h): a Vulkan 1.4 instance and device. Its creation follows renderer/vk_main.cpp create_device and
// vk_pool.cpp draw_device_extensions / draw_features_resolved, which make the game's (every core feature but robust
// buffer access; shader objects, null descriptors, extended dynamic state 3, maximal reconvergence when the device has
// it), without a window. What stays an extension is no part of core 1.4: VK_EXT_shader_object, VK_KHR_robustness2,
// VK_EXT_extended_dynamic_state3, VK_KHR_shader_maximal_reconvergence and VK_EXT_mesh_shader.
#define VMA_IMPLEMENTATION
#define VMA_STATIC_VULKAN_FUNCTIONS 1
#define VMA_DYNAMIC_VULKAN_FUNCTIONS 0
#include "gpu.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace hr {

namespace {
bool has_ext(const std::vector<VkExtensionProperties>& all, const char* n) {
    for (const auto& e : all)
        if (!std::strcmp(e.extensionName, n)) return true;
    return false;
}
}  // namespace

VKAPI_ATTR VkBool32 VKAPI_CALL Device::on_message(VkDebugUtilsMessageSeverityFlagBitsEXT sev, VkDebugUtilsMessageTypeFlagsEXT,
                                                  const VkDebugUtilsMessengerCallbackDataEXT* d, void* user) {
    Device* dev = (Device*)user;
    const bool error = sev & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
    uint32_t& n = error ? dev->validation_errors : dev->validation_warnings;
    dev->validation_last = d->pMessageIdName ? d->pMessageIdName : "(no id)";
    if (n++ < 20) std::fprintf(stderr, "validation %s: %s\n", error ? "error" : "warning", d->pMessage);
    return VK_FALSE;
}

bool Device::create(const Options& o, std::string& error) {
    uint32_t n = 0;
    vkEnumerateInstanceExtensionProperties(nullptr, &n, nullptr);
    std::vector<VkExtensionProperties> iexts(n);
    vkEnumerateInstanceExtensionProperties(nullptr, &n, iexts.data());
    std::vector<const char*> exts, layers;
    if (o.validation) {
        if (!has_ext(iexts, VK_EXT_DEBUG_UTILS_EXTENSION_NAME)) return error = "no VK_EXT_debug_utils for the validation", false;
        exts.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
        layers.push_back("VK_LAYER_KHRONOS_validation");
    }
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName = "hookshot";
    app.apiVersion = VK_API_VERSION_1_4;
    VkDebugUtilsMessengerCreateInfoEXT mi{VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT};
    mi.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT;
    mi.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
                     VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
    mi.pfnUserCallback = on_message, mi.pUserData = this;
    VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ici.pNext = o.validation ? &mi : nullptr;
    ici.pApplicationInfo = &app;
    ici.enabledExtensionCount = (uint32_t)exts.size(), ici.ppEnabledExtensionNames = exts.data();
    ici.enabledLayerCount = (uint32_t)layers.size(), ici.ppEnabledLayerNames = layers.data();
    if (vkCreateInstance(&ici, nullptr, &instance) != VK_SUCCESS) return error = "vkCreateInstance failed", false;
    if (o.validation) {
        auto make = (PFN_vkCreateDebugUtilsMessengerEXT)vkGetInstanceProcAddr(instance, "vkCreateDebugUtilsMessengerEXT");
        if (!make || make(instance, &mi, nullptr, &messenger_) != VK_SUCCESS) return error = "no validation messenger", false;
    }

    vkEnumeratePhysicalDevices(instance, &n, nullptr);
    std::vector<VkPhysicalDevice> all(n);
    vkEnumeratePhysicalDevices(instance, &n, all.data());
    int best = -1, best_score = -1;
    for (uint32_t i = 0; i < n; i++) {
        VkPhysicalDeviceProperties p;
        vkGetPhysicalDeviceProperties(all[i], &p);
        const int score = p.apiVersion < VK_API_VERSION_1_4 ? -1 : p.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 2 : 0;
        if (score > best_score) best = (int)i, best_score = score;
    }
    if (best < 0 || best_score < 0) return error = "no Vulkan 1.4 GPU", false;
    physical = all[best];
    vkGetPhysicalDeviceProperties(physical, &props);

    vkEnumerateDeviceExtensionProperties(physical, nullptr, &n, nullptr);
    std::vector<VkExtensionProperties> dexts(n);
    vkEnumerateDeviceExtensionProperties(physical, nullptr, &n, dexts.data());
    std::vector<const char*> want;
    VkPhysicalDeviceVulkan14Features f14{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_4_FEATURES};
    VkPhysicalDeviceVulkan13Features f13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    VkPhysicalDeviceVulkan12Features f12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
    VkPhysicalDeviceVulkan11Features f11{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES};
    VkPhysicalDeviceFeatures2 f{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
    VkPhysicalDeviceShaderObjectFeaturesEXT shobj{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_OBJECT_FEATURES_EXT};
    VkPhysicalDeviceRobustness2FeaturesEXT robust2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ROBUSTNESS_2_FEATURES_EXT};
    VkPhysicalDeviceExtendedDynamicState3FeaturesEXT eds3{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTENDED_DYNAMIC_STATE_3_FEATURES_EXT};
    VkPhysicalDeviceShaderMaximalReconvergenceFeaturesKHR reconv{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_MAXIMAL_RECONVERGENCE_FEATURES_KHR};
    VkPhysicalDeviceMeshShaderFeaturesEXT mesh{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MESH_SHADER_FEATURES_EXT};
    f.pNext = &f11, f11.pNext = &f12, f12.pNext = &f13, f13.pNext = &f14;
    void** tail = &f14.pNext;
    auto add = [&](const char* name, void* s, void*& s_next) {
        if (!has_ext(dexts, name)) return false;
        want.push_back(name);
        *tail = s, tail = &s_next;
        return true;
    };
    if (!add(VK_EXT_SHADER_OBJECT_EXTENSION_NAME, &shobj, shobj.pNext)) return error = "no VK_EXT_shader_object", false;
    if (!add(VK_KHR_ROBUSTNESS_2_EXTENSION_NAME, &robust2, robust2.pNext) && !add(VK_EXT_ROBUSTNESS_2_EXTENSION_NAME, &robust2, robust2.pNext))
        return error = "no VK_KHR_robustness2", false;
    if (!add(VK_EXT_EXTENDED_DYNAMIC_STATE_3_EXTENSION_NAME, &eds3, eds3.pNext)) return error = "no VK_EXT_extended_dynamic_state3", false;
    const bool has_reconv = add(VK_KHR_SHADER_MAXIMAL_RECONVERGENCE_EXTENSION_NAME, &reconv, reconv.pNext);
    const bool has_mesh = add(VK_EXT_MESH_SHADER_EXTENSION_NAME, &mesh, mesh.pNext);
    vkGetPhysicalDeviceFeatures2(physical, &f);
    // (the game back end's: the mesh stage only; a task stage runs as a compute step before the draw (renderer/vk_task.cpp),
    // as a native one loses the device there)
    caps.mesh = has_mesh && mesh.meshShader;
    mesh.taskShader = VK_FALSE, mesh.multiviewMeshShader = VK_FALSE, mesh.primitiveFragmentShadingRateMeshShader = VK_FALSE;
    mesh.meshShaderQueries = VK_FALSE;
    if (!f13.dynamicRendering || !f13.synchronization2 || !f12.bufferDeviceAddress || !f.features.shaderInt64 || !shobj.shaderObject ||
        !robust2.nullDescriptor || !f12.runtimeDescriptorArray || !f12.descriptorBindingSampledImageUpdateAfterBind ||
        !f12.descriptorBindingStorageImageUpdateAfterBind || !f12.descriptorBindingUpdateUnusedWhilePending)
        return error = "the GPU lacks dynamic rendering, synchronization2, device addresses, 64-bit integers, shader objects, null "
                       "descriptors or descriptor indexing with update after bind",
               false;
    // (not used, so off: with local read on, the validation layer checks the attachment location mapping and warns for
    // each fragment output that has no colour attachment, which the game's programs have by design (their writes drop))
    f14.dynamicRenderingLocalRead = VK_FALSE;
    robust2.robustBufferAccess2 = robust2.robustImageAccess2 = VK_FALSE;   // (null descriptors only, as the game's device)
    f.features.robustBufferAccess = VK_FALSE;
    caps.maximal_reconvergence = has_reconv && reconv.shaderMaximalReconvergence;
    caps.alpha_to_one = f.features.alphaToOne, caps.logic_op = f.features.logicOp, caps.depth_clamp = f.features.depthClamp;
    features = f.features;

    vkGetPhysicalDeviceQueueFamilyProperties(physical, &n, nullptr);
    std::vector<VkQueueFamilyProperties> fams(n);
    vkGetPhysicalDeviceQueueFamilyProperties(physical, &n, fams.data());
    family = UINT32_MAX;
    for (uint32_t i = 0; i < n && family == UINT32_MAX; i++)
        if ((fams[i].queueFlags & (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT)) == (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT)) family = i;
    if (family == UINT32_MAX) return error = "no graphics + compute queue family", false;
    const float prio = 1.0f;
    VkDeviceQueueCreateInfo q{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    q.queueFamilyIndex = family, q.queueCount = 1, q.pQueuePriorities = &prio;
    VkDeviceCreateInfo dci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    dci.pNext = &f;
    dci.queueCreateInfoCount = 1, dci.pQueueCreateInfos = &q;
    dci.enabledExtensionCount = (uint32_t)want.size(), dci.ppEnabledExtensionNames = want.data();
    if (vkCreateDevice(physical, &dci, nullptr, &device) != VK_SUCCESS) return error = "vkCreateDevice failed", false;
    vkGetDeviceQueue(device, family, 0, &queue);
#define HR_LOAD(fn) fn = (PFN_##fn)vkGetDeviceProcAddr(device, #fn);
    HR_VK_DEVICE_EXT(HR_LOAD)
#undef HR_LOAD

    {   // (NVN's programs are written for 32 lanes: the stages the GPU can run at 32 are pinned there, as the game's)
        VkPhysicalDeviceShaderObjectPropertiesEXT so{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_OBJECT_PROPERTIES_EXT};
        VkPhysicalDeviceDriverProperties drv{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES};
        drv.pNext = &so;
        VkPhysicalDeviceSubgroupSizeControlProperties sc{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBGROUP_SIZE_CONTROL_PROPERTIES};
        sc.pNext = &drv;
        VkPhysicalDeviceSubgroupProperties sg{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBGROUP_PROPERTIES};
        sg.pNext = &sc;
        VkPhysicalDeviceMeshShaderPropertiesEXT mp{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MESH_SHADER_PROPERTIES_EXT};
        if (caps.mesh) mp.pNext = sg.pNext, sg.pNext = &mp;
        VkPhysicalDeviceProperties2 p2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
        p2.pNext = &sg;
        vkGetPhysicalDeviceProperties2(physical, &p2);
        if (caps.mesh) caps.mesh_max_groups = std::min(mp.maxMeshWorkGroupCount[0], mp.maxMeshWorkGroupTotalCount);
        caps.max_compute_groups_x = props.limits.maxComputeWorkGroupCount[0];
        caps.sg32_stages = sc.minSubgroupSize <= 32 && sc.maxSubgroupSize >= 32 ? sc.requiredSubgroupSizeStages : 0;
        caps.subgroup_size = sg.subgroupSize;
        caps.subgroup_max = std::max(sc.maxSubgroupSize, sg.subgroupSize);
        caps.driver_id = drv.driverID;
        std::memcpy(caps.shader_binary_uuid, so.shaderBinaryUUID, 16);
        caps.shader_binary_version = so.shaderBinaryVersion;
        caps.max_push = std::min<uint32_t>(props.limits.maxPushConstantsSize, 256);
    }

    VmaAllocatorCreateInfo ai{};
    ai.flags = VMA_ALLOCATOR_CREATE_BUFFER_DEVICE_ADDRESS_BIT;
    ai.physicalDevice = physical, ai.device = device, ai.instance = instance;
    ai.vulkanApiVersion = VK_API_VERSION_1_4;
    if (vmaCreateAllocator(&ai, &vma) != VK_SUCCESS) return error = "vmaCreateAllocator failed", false;
    VkCommandPoolCreateInfo pci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    pci.queueFamilyIndex = family;
    VkFenceCreateInfo fci{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    if (vkCreateCommandPool(device, &pci, nullptr, &pool_) != VK_SUCCESS || vkCreateFence(device, &fci, nullptr, &fence_) != VK_SUCCESS)
        return error = "no command pool", false;
    return true;
}

void Device::destroy() {
    if (device) vkDeviceWaitIdle(device);
    if (fence_) vkDestroyFence(device, fence_, nullptr), fence_ = VK_NULL_HANDLE;
    if (pool_) vkDestroyCommandPool(device, pool_, nullptr), pool_ = VK_NULL_HANDLE;
    if (vma) vmaDestroyAllocator(vma), vma = nullptr;
    if (device) vkDestroyDevice(device, nullptr), device = VK_NULL_HANDLE;
    if (messenger_) {
        auto kill = (PFN_vkDestroyDebugUtilsMessengerEXT)vkGetInstanceProcAddr(instance, "vkDestroyDebugUtilsMessengerEXT");
        if (kill) kill(instance, messenger_, nullptr);
        messenger_ = VK_NULL_HANDLE;
    }
    if (instance) vkDestroyInstance(instance, nullptr), instance = VK_NULL_HANDLE;
}

bool Device::make_buffer(VkDeviceSize size, VkBufferUsageFlags usage, bool mapped, Buffer& out, bool readback) {
    VkBufferCreateInfo ci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    ci.size = std::max<VkDeviceSize>(size, 16);
    ci.usage = usage | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
    VmaAllocationCreateInfo ai{};
    ai.usage = VMA_MEMORY_USAGE_AUTO;
    if (mapped)
        ai.flags = VMA_ALLOCATION_CREATE_MAPPED_BIT | (readback ? VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT
                                                                : VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT);
    VmaAllocationInfo info{};
    if (vmaCreateBuffer(vma, &ci, &ai, &out.buffer, &out.alloc, &info) != VK_SUCCESS) return false;
    out.map = (uint8_t*)info.pMappedData;
    out.size = ci.size;
    VkBufferDeviceAddressInfo bi{VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, nullptr, out.buffer};
    out.address = vkGetBufferDeviceAddress(device, &bi);
    return true;
}

void Device::free_buffer(Buffer& b) {
    if (b.buffer) vmaDestroyBuffer(vma, b.buffer, b.alloc);
    b = Buffer{};
}

bool Device::make_image(const VkImageCreateInfo& ci, Image& out) {
    VmaAllocationCreateInfo ai{};
    ai.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
    if (vmaCreateImage(vma, &ci, &ai, &out.image, &out.alloc, nullptr) != VK_SUCCESS) return false;
    out.format = ci.format, out.width = ci.extent.width, out.height = ci.extent.height, out.layers = ci.arrayLayers, out.mips = ci.mipLevels;
    return true;
}

void Device::free_image(Image& im) {
    if (im.image) vmaDestroyImage(vma, im.image, im.alloc);
    im = Image{};
}

bool Device::run(const std::function<void(VkCommandBuffer)>& fn) {
    VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr, pool_, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
    VkCommandBuffer cb;
    if (vkAllocateCommandBuffers(device, &ai, &cb) != VK_SUCCESS) return false;
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(cb, &bi);
    fn(cb);
    vkEndCommandBuffer(cb);
    VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    si.commandBufferCount = 1, si.pCommandBuffers = &cb;
    bool ok = vkQueueSubmit(queue, 1, &si, fence_) == VK_SUCCESS && vkWaitForFences(device, 1, &fence_, VK_TRUE, UINT64_MAX) == VK_SUCCESS;
    vkResetFences(device, 1, &fence_);
    vkFreeCommandBuffers(device, pool_, 1, &cb);
    return ok;
}

bool Device::run_or_drop(const std::function<bool(VkCommandBuffer)>& fn) {
    VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr, pool_, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
    VkCommandBuffer cb;
    if (vkAllocateCommandBuffers(device, &ai, &cb) != VK_SUCCESS) return false;
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(cb, &bi);
    const bool submit = fn(cb);
    vkEndCommandBuffer(cb);
    bool ok = false;
    if (submit) {
        VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        si.commandBufferCount = 1, si.pCommandBuffers = &cb;
        ok = vkQueueSubmit(queue, 1, &si, fence_) == VK_SUCCESS && vkWaitForFences(device, 1, &fence_, VK_TRUE, UINT64_MAX) == VK_SUCCESS;
        vkResetFences(device, 1, &fence_);
    }
    vkFreeCommandBuffers(device, pool_, 1, &cb);
    return ok;
}

uint64_t Device::allocations() const {
    VmaTotalStatistics st;
    vmaCalculateStatistics(vma, &st);
    return st.total.statistics.allocationCount;
}

}  // namespace hr
