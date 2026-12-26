// meshobjects: the mesh stages of a shader seed (`ounce tool shaders --all`) translated as the back end translates them
// (offline.h, vk_shader.cpp translate_mesh_variant) and made as the shader objects the game makes of them, with or without the
// register-pressure pass. For the pass's gate (tools/shaders/late_gate.py, docs/direct/spv-late.md); built by tools/shaders/build.sh.
//
//   meshobjects <seed> --list                                      the mesh stages' indices, a line each
//   meshobjects <seed> --spv <dir> <index>...                      their SPIR-V before the pass, <dir>/<code key>.spv
//   meshobjects <seed> [--late] [--budget N] [--sink-peak N] <index>...
// The last makes the objects: with RADV_DEBUG=shaders each compile is printed between "@@object <index> <key>" and "@@end" on
// stderr, and a JSON line on stdout has the pass's own count (made with --late: the object has the pass's SPIR-V).
#include <chrono>
#include <cinttypes>
#include <cstdlib>

#include <vulkan/vulkan.h>

#include "../../libs/src/vk/vk_spv_late.cpp"
#include "seed.h"

namespace {

struct Device {
    VkDevice dev = VK_NULL_HANDLE;
    bool pins32 = false;   // (a mesh stage's subgroup size can be required)
    VkDescriptorSetLayout set_layout = VK_NULL_HANDLE;
    PFN_vkCreateShadersEXT create_shaders = nullptr;
    PFN_vkDestroyShaderEXT destroy_shader = nullptr;

    bool open() {
        VkApplicationInfo ai{VK_STRUCTURE_TYPE_APPLICATION_INFO};
        ai.pApplicationName = "meshobjects", ai.apiVersion = VK_API_VERSION_1_4;
        VkInstanceCreateInfo ii{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
        ii.pApplicationInfo = &ai;
        VkInstance inst;
        if (vkCreateInstance(&ii, nullptr, &inst) != VK_SUCCESS) return false;
        uint32_t n = 0;
        vkEnumeratePhysicalDevices(inst, &n, nullptr);
        std::vector<VkPhysicalDevice> all(n);
        vkEnumeratePhysicalDevices(inst, &n, all.data());
        VkPhysicalDevice phys = VK_NULL_HANDLE;
        for (VkPhysicalDevice p : all) {
            VkPhysicalDeviceProperties pr;
            vkGetPhysicalDeviceProperties(p, &pr);
            if (pr.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU || !phys) phys = p;
        }
        if (!phys) return false;
        VkPhysicalDeviceVulkan14Features f14{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_4_FEATURES};
        VkPhysicalDeviceVulkan13Features f13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES, &f14};
        VkPhysicalDeviceVulkan12Features f12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, &f13};
        VkPhysicalDeviceVulkan11Features f11{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES, &f12};
        VkPhysicalDeviceShaderObjectFeaturesEXT so{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_OBJECT_FEATURES_EXT, &f11};
        VkPhysicalDeviceRobustness2FeaturesKHR rb{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ROBUSTNESS_2_FEATURES_KHR, &so};
        VkPhysicalDeviceMeshShaderFeaturesEXT ms{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MESH_SHADER_FEATURES_EXT, &rb};
        VkPhysicalDeviceShaderAtomicFloatFeaturesEXT af{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_ATOMIC_FLOAT_FEATURES_EXT, &ms};
        VkPhysicalDeviceFeatures2 f{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &af};
        vkGetPhysicalDeviceFeatures2(phys, &f);
        f.features.robustBufferAccess = VK_FALSE, f14.pipelineRobustness = VK_FALSE;
        rb.robustBufferAccess2 = rb.robustImageAccess2 = VK_FALSE;
        ms.taskShader = VK_FALSE, ms.multiviewMeshShader = ms.primitiveFragmentShadingRateMeshShader = ms.meshShaderQueries = VK_FALSE;
        const char* exts[] = {VK_EXT_SHADER_OBJECT_EXTENSION_NAME, VK_KHR_ROBUSTNESS_2_EXTENSION_NAME, VK_EXT_MESH_SHADER_EXTENSION_NAME,
                              VK_EXT_SHADER_ATOMIC_FLOAT_EXTENSION_NAME, VK_KHR_MAINTENANCE_5_EXTENSION_NAME};
        const float prio = 1;
        VkDeviceQueueCreateInfo q{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
        q.queueCount = 1, q.pQueuePriorities = &prio;
        VkDeviceCreateInfo ci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &f};
        ci.queueCreateInfoCount = 1, ci.pQueueCreateInfos = &q;
        ci.enabledExtensionCount = (uint32_t)std::size(exts), ci.ppEnabledExtensionNames = exts;
        if (vkCreateDevice(phys, &ci, nullptr, &dev) != VK_SUCCESS) return false;
        VkPhysicalDeviceSubgroupSizeControlProperties sc{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBGROUP_SIZE_CONTROL_PROPERTIES};
        VkPhysicalDeviceProperties2 p2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &sc};
        vkGetPhysicalDeviceProperties2(phys, &p2);
        pins32 = sc.minSubgroupSize <= 32 && sc.maxSubgroupSize >= 32 && (sc.requiredSubgroupSizeStages & VK_SHADER_STAGE_MESH_BIT_EXT);
        create_shaders = (PFN_vkCreateShadersEXT)vkGetDeviceProcAddr(dev, "vkCreateShadersEXT");
        destroy_shader = (PFN_vkDestroyShaderEXT)vkGetDeviceProcAddr(dev, "vkDestroyShaderEXT");
        return create_shaders && destroy_shader && make_layout();
    }
    /// vk_pool.cpp make_set: the pools' set's layout
    bool make_layout() {
        using namespace Shader::Backend::SPIRV;
        VkDescriptorSetLayoutBinding b[kPoolBindings];
        VkDescriptorBindingFlags bf[kPoolBindings];
        for (uint32_t i = 0; i < kPoolBindings; i++) {
            const VkDescriptorType type = i < kPoolStorageBinding ? VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE
                                        : i < kPoolSamplerBinding ? VK_DESCRIPTOR_TYPE_STORAGE_IMAGE : VK_DESCRIPTOR_TYPE_SAMPLER;
            b[i] = {i, type, type == VK_DESCRIPTOR_TYPE_SAMPLER ? kPoolSamplers : kPoolSlots, VK_SHADER_STAGE_ALL, nullptr};
            bf[i] = VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT | VK_DESCRIPTOR_BINDING_UPDATE_UNUSED_WHILE_PENDING_BIT;
        }
        VkDescriptorSetLayoutBindingFlagsCreateInfo bfi{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO};
        bfi.bindingCount = kPoolBindings, bfi.pBindingFlags = bf;
        VkDescriptorSetLayoutCreateInfo li{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, &bfi};
        li.flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT, li.bindingCount = kPoolBindings, li.pBindings = b;
        return vkCreateDescriptorSetLayout(dev, &li, nullptr, &set_layout) == VK_SUCCESS;
    }
    /// The stage as the shader object the game makes of it (vk_shader.cpp finish)
    VkResult make_object(const std::vector<uint32_t>& spv) const {
        const VkPushConstantRange push{VK_SHADER_STAGE_ALL, 0, 256};
        VkPipelineShaderStageRequiredSubgroupSizeCreateInfo sz{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_REQUIRED_SUBGROUP_SIZE_CREATE_INFO};
        sz.requiredSubgroupSize = 32;
        VkShaderCreateInfoEXT ci{VK_STRUCTURE_TYPE_SHADER_CREATE_INFO_EXT};
        if (pins32) ci.pNext = &sz;
        ci.flags = VK_SHADER_CREATE_NO_TASK_SHADER_BIT_EXT;
        ci.stage = VK_SHADER_STAGE_MESH_BIT_EXT, ci.nextStage = VK_SHADER_STAGE_FRAGMENT_BIT;
        ci.codeType = VK_SHADER_CODE_TYPE_SPIRV_EXT, ci.codeSize = spv.size() * 4, ci.pCode = spv.data(), ci.pName = "main";
        ci.setLayoutCount = 1, ci.pSetLayouts = &set_layout, ci.pushConstantRangeCount = 1, ci.pPushConstantRanges = &push;
        VkShaderEXT object = VK_NULL_HANDLE;
        const VkResult r = create_shaders(dev, 1, &ci, nullptr, &object);
        if (object) destroy_shader(dev, object, nullptr);
        return r;
    }
};

std::vector<uint32_t> emit(const seed::Seed& s, int id) {
    seed::Translated m = seed::translate(s, id, seed::kNew);
    Shader::RuntimeInfo rt{};
    rt.previous_stage_stores.mask.set();
    rt.convert_depth_mode = true;
    rt.mesh_without_task = true;
    rt.task_buffer = s.partners[(size_t)id].task >= 0;
    Shader::Backend::Bindings b{};
    return Shader::Backend::SPIRV::EmitSPIRV(offline::profile(), rt, m.t->program, b);
}

}  // namespace

int main(int argc, char** argv) {
    seed::Seed s;
    if (argc < 3) return std::fprintf(stderr, "meshobjects <seed> --list | [--spv <dir>] [--late] [--budget N] [--sink-peak N] <index>...\n"), 2;
    if (!seed::read(argv[1], s)) return std::fprintf(stderr, "cannot read the seed %s\n", argv[1]), 1;
    const char* spv_dir = nullptr;
    bool applies = false;
    hsd::LateOptions options;
    std::vector<int> ids;
    for (int i = 2; i < argc; i++) {
        const std::string a = argv[i];
        if (a == "--list") {
            for (size_t k = 0; k < s.stages.size(); k++)
                if (s.stages[k].stage == 7) std::printf("%zu\n", k);
            return 0;
        }
        if (a == "--late") applies = true;
        else if (a == "--spv" && i + 1 < argc) spv_dir = argv[++i];
        else if (a == "--budget" && i + 1 < argc) options.budget = (uint32_t)std::atoi(argv[++i]);
        else if (a == "--sink-peak" && i + 1 < argc) options.sink_peak = (uint32_t)std::atoi(argv[++i]);
        else ids.push_back(std::atoi(a.c_str()));
    }
    Device device;
    if (!spv_dir && !device.open()) return std::fprintf(stderr, "no device\n"), 1;
    int failed = 0;
    for (int id : ids) {
        if (id < 0 || (size_t)id >= s.stages.size() || s.stages[(size_t)id].stage != 7) return std::fprintf(stderr, "%d is no mesh stage\n", id), 2;
        const uint64_t key = s.stages[(size_t)id].key();
        try {
            std::vector<uint32_t> spv = emit(s, id);
            if (spv_dir) {
                char name[24];
                std::snprintf(name, sizeof name, "/%016" PRIx64 ".spv", key);
                std::ofstream((std::string(spv_dir) + name), std::ios::binary).write((const char*)spv.data(), (std::streamsize)(spv.size() * 4));
                continue;
            }
            std::vector<uint32_t> late = spv;
            hsd::LateResult r;
            const auto start = std::chrono::steady_clock::now();
            hsd::spv_schedule_late(late, &r, options);
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            std::fprintf(stderr, "@@object %d %016" PRIx64 "\n", id, key);
            const VkResult made = device.make_object(applies ? late : spv);
            std::fprintf(stderr, "@@end\n");
            failed += made != VK_SUCCESS;
            std::printf("{\"key\":\"%016" PRIx64 "\",\"object\":%d,\"moved\":%u,\"before\":%u,\"after\":%u,\"ms\":%.3f}\n", key, (int)made, r.moved, r.peak_before,
                        r.peak_after, ms);
        } catch (const std::exception& e) {
            std::fprintf(stderr, "stage %d (%016" PRIx64 "): %s\n", id, key, e.what());
            failed++;
        }
    }
    return failed ? 1 : 0;
}
