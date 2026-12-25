// The direct back end's start: libvulkan, the instance, the device (one graphics and compute queue), and the functions
// the host calls (libs/include/vk/vk_api.h, rx_nvn.h).

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <string>

#include "vk_compute.h"
#include "vk_fault.h"
#include "vk_marks.h"
#include "vk_passtime.h"
#include "vk_pstats.h"
#include "vk_internal.h"
#include "gpu_object_api.h"
#include "os.h"
#include "vk_list_api.h"
#include "vk_image.h"
#include "vk_texture_log.h"
#include "vk_pool.h"
#include "vk_shader.h"
#include "vk_query.h"
#include "vk_upscale.h"
#include "vk_check.h"
#include "vk_draw.h"
#include "vk_dlview.h"
#include "vk_work.h"

#define GPU_VK_DEFINE(f) PFN_##f f;
namespace hsd::vkfn {
GPU_VK_GLOBAL(GPU_VK_DEFINE)
GPU_VK_INSTANCE(GPU_VK_DEFINE)
GPU_VK_DEVICE(GPU_VK_DEFINE)
}  // namespace hsd::vkfn
#undef GPU_VK_DEFINE

namespace hsd {

Device dev;

void logf(const char* fmt, ...) {
    char b[4096];   // (a line cut here ends in "~")
    va_list a;
    va_start(a, fmt);
    const int want = std::vsnprintf(b, sizeof b, fmt, a);
    va_end(a);
    if (want >= (int)sizeof b) b[sizeof b - 2] = '~';
    hos_log_line(b);
}

void logf_changed(const char* key, const char* text) {
    static std::mutex mu;
    static std::map<std::string, std::string> last;
    {
        std::lock_guard lk(mu);
        std::string& was = last[key];
        if (was == text) return;
        was = text;
    }
    logf("%s", text);
}

void log_long(const char* line, const char* prefix) {
    const size_t n = std::strlen(line), piece = 1900;
    for (size_t at = 0; at < n; at += piece) {
        if (!at) logf("%.*s", (int)std::min(piece, n), line);
        else logf("%s+ %.*s", prefix, (int)std::min(piece, n - at), line + at);
    }
}

bool dbg(setting_id id) { return setting_int(id) != 0; }

bool dbg_log(setting_id id) { return dbg(id) || dbg(SET_DBG_LOGALL); }

const char* dbg_value(setting_id id) { return setting_given(id) ? setting_str(id) : nullptr; }

bool loader_layer_enabled(const char* part) {
    for (const char* v : {"VK_LOADER_LAYERS_ENABLE", "VK_INSTANCE_LAYERS"})
        if (const char* e = getenv(v); e && std::strstr(e, part)) return true;
    return false;
}

PFN_vkGetInstanceProcAddr get_instance_proc;

namespace {

bool load_global() {
    os_lib* m = os_lib_open(OS_LIB("libvulkan.so.1", "vulkan-1.dll"));
    if (!m) return false;
    get_instance_proc = (PFN_vkGetInstanceProcAddr)os_lib_sym(m, "vkGetInstanceProcAddr");
    if (!get_instance_proc) return false;
#define GPU_VK_LOAD(f) f = (PFN_##f)get_instance_proc(nullptr, #f);
    GPU_VK_GLOBAL(GPU_VK_LOAD)
#undef GPU_VK_LOAD
    return vkCreateInstance != nullptr;
}

bool has_extension(const std::vector<VkExtensionProperties>& all, const char* name) {
    for (const auto& e : all)
        if (!std::strcmp(e.extensionName, name)) return true;
    return false;
}

bool create_instance() {
    uint32_t version = VK_API_VERSION_1_0;
    if (vkEnumerateInstanceVersion) vkEnumerateInstanceVersion(&version);
    if (version < VK_API_VERSION_1_3) {
        logf("direct: the Vulkan loader is %u.%u: 1.3 is needed", VK_VERSION_MAJOR(version), VK_VERSION_MINOR(version));
        return false;
    }
    uint32_t n = 0;
    vkEnumerateInstanceExtensionProperties(nullptr, &n, nullptr);
    std::vector<VkExtensionProperties> all(n);
    vkEnumerateInstanceExtensionProperties(nullptr, &n, all.data());
    // (every window system's surface the loader has, for whichever one SDL's window is on: X11, Wayland or Win32)
    std::vector<const char*> exts = {VK_KHR_SURFACE_EXTENSION_NAME};
    for (const char* want : {"VK_KHR_xlib_surface", "VK_KHR_xcb_surface", "VK_KHR_wayland_surface", "VK_KHR_win32_surface"})
        if (has_extension(all, want)) exts.push_back(want);
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName = "ounce-renderer";
    app.apiVersion = VK_API_VERSION_1_4;
    VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ci.pApplicationInfo = &app;
    validation_instance_info(ci, exts, all);   // (the messenger, when the validation layer is in the process)
    ci.enabledExtensionCount = (uint32_t)exts.size();
    ci.ppEnabledExtensionNames = exts.data();
    if (vkCreateInstance(&ci, nullptr, &dev.instance) != VK_SUCCESS) {
        logf("direct: vkCreateInstance failed");
        return false;
    }
#define GPU_VK_LOAD(f) f = (PFN_##f)get_instance_proc(dev.instance, #f);
    GPU_VK_INSTANCE(GPU_VK_LOAD)
#undef GPU_VK_LOAD
    validation_instance_made(dev.instance);
    fault_instance_made(dev.instance);   // (HOOKSHOT_GPU_FAULT: the binding reports' messenger)
    return true;
}

bool pick_device() {   // (the discrete GPU: this PC has one)
    uint32_t n = 0;
    vkEnumeratePhysicalDevices(dev.instance, &n, nullptr);
    std::vector<VkPhysicalDevice> all(n);
    vkEnumeratePhysicalDevices(dev.instance, &n, all.data());
    int best = -1, best_score = -1;
    for (uint32_t i = 0; i < n; i++) {
        VkPhysicalDeviceProperties p;
        vkGetPhysicalDeviceProperties(all[i], &p);
        const int score = p.apiVersion < VK_API_VERSION_1_3 ? -1 : p.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 2 : 0;
        if (score > best_score) best = (int)i, best_score = score;
    }
    if (best < 0 || best_score < 0) {
        logf("direct: no Vulkan 1.3 GPU");
        return false;
    }
    dev.physical = all[best];
    vkGetPhysicalDeviceProperties(dev.physical, &dev.props);
    vkGetPhysicalDeviceMemoryProperties(dev.physical, &dev.memory);
    return true;
}

bool create_device() {
    uint32_t n = 0;
    vkEnumerateDeviceExtensionProperties(dev.physical, nullptr, &n, nullptr);
    std::vector<VkExtensionProperties> exts(n);
    vkEnumerateDeviceExtensionProperties(dev.physical, nullptr, &n, exts.data());
    std::vector<const char*> want;
    if (!has_extension(exts, VK_KHR_SWAPCHAIN_EXTENSION_NAME)) {
        logf("direct: the device lacks %s", VK_KHR_SWAPCHAIN_EXTENSION_NAME);
        return false;
    }
    want.push_back(VK_KHR_SWAPCHAIN_EXTENSION_NAME);

    // the queues: one family for graphics+compute, and a dedicated compute-only family for async compute when present
    vkGetPhysicalDeviceQueueFamilyProperties(dev.physical, &n, nullptr);
    std::vector<VkQueueFamilyProperties> families(n);
    vkGetPhysicalDeviceQueueFamilyProperties(dev.physical, &n, families.data());
    dev.queue_family = UINT32_MAX;
    dev.compute_family = UINT32_MAX;
    for (uint32_t i = 0; i < n; i++) {
        if (dev.queue_family == UINT32_MAX &&
            (families[i].queueFlags & (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT)) == (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT))
            dev.queue_family = i;
        else if (dev.compute_family == UINT32_MAX &&
                 (families[i].queueFlags & VK_QUEUE_COMPUTE_BIT) && !(families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT))
            dev.compute_family = i;
    }
    if (dev.queue_family == UINT32_MAX) {
        logf("direct: the device has no queue family with both graphics and compute");
        return false;
    }
    dev.has_async_compute = dev.compute_family != UINT32_MAX;
    const float priority[1] = {1.0f};
    VkDeviceQueueCreateInfo qs[2] = {{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO}, {VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO}};
    const uint32_t nq = dev.has_async_compute ? 2u : 1u;
    qs[0].queueFamilyIndex = dev.queue_family, qs[0].queueCount = 1, qs[0].pQueuePriorities = priority;
    if (dev.has_async_compute) qs[1].queueFamilyIndex = dev.compute_family, qs[1].queueCount = 1, qs[1].pQueuePriorities = priority;

    // features: every core one the device has (the later milestones use them), but robust buffer access (it costs)
    VkPhysicalDeviceVulkan14Features f14{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_4_FEATURES};
    VkPhysicalDeviceVulkan13Features f13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    VkPhysicalDeviceVulkan12Features f12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
    VkPhysicalDeviceVulkan11Features f11{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES};
    VkPhysicalDeviceFeatures2 f{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
    f.pNext = &f11, f11.pNext = &f12, f12.pNext = &f13;
    if (dev.props.apiVersion >= VK_API_VERSION_1_4) f13.pNext = &f14;
    void** tail = dev.props.apiVersion >= VK_API_VERSION_1_4 ? &f14.pNext : &f13.pNext;
    draw_device_extensions(exts, want, tail);   // (shader objects, null descriptors, dynamic state 3)
    query_device_extensions(exts, want, tail);   // (conditional rendering, calibrated timestamps)
    marks_device_extensions(exts, want);   // (debug.marks, breadcrumbs for a lost device)
    fault_device_extensions(exts, want, tail);   // (HOOKSHOT_GPU_FAULT: binding reports and the driver's fault info)
    // (a job is a rendering secondary executed among its caller's inline commands in one rendering)
    VkPhysicalDeviceMaintenance7FeaturesKHR m7{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MAINTENANCE_7_FEATURES_KHR};
    const bool has_m7 = has_extension(exts, VK_KHR_MAINTENANCE_7_EXTENSION_NAME);
    if (has_m7) want.push_back(VK_KHR_MAINTENANCE_7_EXTENSION_NAME), *tail = &m7, tail = &m7.pNext;
    // (the driver's heap budgets and usage, for the free VRAM the host's eviction patch reads, and for VMA)
    if ((dev.memory_budget = has_extension(exts, VK_EXT_MEMORY_BUDGET_EXTENSION_NAME))) want.push_back(VK_EXT_MEMORY_BUDGET_EXTENSION_NAME);
    else logf("direct: no VK_EXT_memory_budget: free VRAM is estimated (80%% of the heap less the back end's own bytes)");
    vkGetPhysicalDeviceFeatures2(dev.physical, &f);
    draw_features_resolved(f.features, f12, dev.props.apiVersion >= VK_API_VERSION_1_4 ? &f14 : nullptr);
    if (!f13.dynamicRendering || !f13.synchronization2 || !f12.timelineSemaphore) {
        logf("direct: the GPU lacks dynamic rendering, synchronization2 or timeline semaphores");
        return false;
    }
    if (!caps.ok) {   // (the draws' needs: shader objects, the pools' set, device addresses, dynamic state 3)
        logf("direct: the GPU lacks what the draws need: %s", caps.why);
        return false;
    }
    dev.nested_rendering = has_m7 && m7.maintenance7;
    if (!dev.nested_rendering) logf("direct: no VK_KHR_maintenance7: jobs are not executed");
    f.features.robustBufferAccess = VK_FALSE;
    f14.pipelineRobustness = VK_FALSE;
    dev.features = f.features;
    VkDeviceCreateInfo ci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    ci.pNext = &f;
    ci.queueCreateInfoCount = nq;
    ci.pQueueCreateInfos = qs;
    ci.enabledExtensionCount = (uint32_t)want.size();
    ci.ppEnabledExtensionNames = want.data();
    if (vkCreateDevice(dev.physical, &ci, nullptr, &dev.device) != VK_SUCCESS) {
        logf("direct: vkCreateDevice failed");
        return false;
    }
#define GPU_VK_LOAD(f) f = (PFN_##f)vkGetDeviceProcAddr(dev.device, #f);
    GPU_VK_DEVICE(GPU_VK_LOAD)
#undef GPU_VK_LOAD
    vkGetDeviceQueue(dev.device, dev.queue_family, 0, &dev.queue);
    if (dev.has_async_compute) {
        vkGetDeviceQueue(dev.device, dev.compute_family, 0, &dev.compute_queue);
        logf("direct: async compute queue enabled (family %u; graphics family %u)", dev.compute_family, dev.queue_family);
    }
    fault_device_made();
    return true;
}

// ---- the object layer: registrations accepted and counted (nothing reads them) ----
enum { R_TEX, R_SAMP, R_TEX_MADE, R_TEX_GONE, R_WRITE_TEXELS, R_COUNT };
std::atomic<int64_t> regs[R_COUNT];
void count(int k) { regs[k].fetch_add(1, std::memory_order_relaxed); }

int start(bool window) {
    if (!sync_init()) return 0;
    memory_init();
    shader_warm();
    stats_after_start();
    dlview_init();   // (debug.dlist_view)
    return present_start(window);
}
// (the host's bench: draws recorded since the start, draws skipped since the start for a program not ready, shader jobs
// queued or running now)
void stats(int64_t* draws, int64_t* skipped, int64_t* pipelines) {
    draw_totals(draws, skipped);
    *pipelines = (int64_t)work::pending();
}
void register_texture(int id, const vk::Texture* t, const vk::TextureView* v) {
    count(R_TEX);
    image_texture_registered(t);
    pool_texture_registered(id, t, v);
}
void register_sampler(int id, const nn::gfx::SamplerState* p) {
    count(R_SAMP);
    pool_sampler_registered(id, p);
}
}  // namespace
}  // namespace hsd
extern "C" int64_t gpu_vram_free(void) {   // (-1 not known yet)
    return hsd::vram_free_now.load(std::memory_order_relaxed);
}
extern "C" void gpu_vram_textures(int64_t out[3]) {   // (-1: not known yet)
    out[0] = hsd::vram_textures_now.load(std::memory_order_relaxed);
    out[1] = hsd::vram_heap_size.load(std::memory_order_relaxed);
    out[2] = hsd::vram_usage_now.load(std::memory_order_relaxed);
}
// (the transient pool, docs/direct/transient-pool.md)
extern "C" int gpu_transient_pool(uint64_t lo, uint64_t hi) {
    return hsd::image_pool_range(lo, hi) ? 1 : 0;
}
extern "C" void gpu_transient_slot(uint64_t gpu, uint64_t cap) { hsd::image_pool_slot(gpu, cap); }
extern "C" void gpu_host_event(const char* reason, const char* what) {
    hsd::strict_event(reason, "%s", what ? what : "");
}
namespace hsd {
namespace {
void wait_writebacks_reading(const void*, uint64_t) {}

}  // namespace

/// The registrations since the start, for the 600-present line
void regs_stats(char* out, size_t cap) {
    int64_t programs, released, freed;
    program_counts(&programs, &released, &freed);
    std::snprintf(out, cap, "registrations: %lld textures, %lld samplers, %lld textures made, %lld finalized, %lld programs made, "
                  "%lld released (%lld freed), %lld texel writes",
                  (long long)regs[R_TEX].load(), (long long)regs[R_SAMP].load(), (long long)regs[R_TEX_MADE].load(),
                  (long long)regs[R_TEX_GONE].load(), (long long)programs, (long long)released, (long long)freed,
                  (long long)regs[R_WRITE_TEXELS].load());
}

}  // namespace hsd

extern "C" int renderer_init(void) {
    using namespace hsd;
    {   // (the settings read once)
        strict_enabled = dbg(SET_DBG_STRICT);
        deferred_check = dbg(SET_DBG_DEFERREDCHECK);
        shots_init();
    }
    if (!load_global()) {
        logf("direct: %s not found", OS_LIB("libvulkan.so.1", "vulkan-1.dll"));
        return 0;
    }
    if (!create_instance() || !pick_device() || !create_device()) return 0;
    if (!vma_init()) {
        logf("direct: no memory allocator");
        return 0;
    }
    draw_device_created();   // (the pools' set, the draws' functions)
    query_device_created();  // (queries, conditions, the resolve step)
    upscale_device_created();
    marks_init();            // (debug.marks; after the draws' functions are loaded)
    pstats_init(caps.mesh_queries);   // (debug.pstats=<present>)
    passtime_init();
    logf("direct: %s, Vulkan %u.%u, driver %#x: the direct back end", dev.props.deviceName,
         VK_VERSION_MAJOR(dev.props.apiVersion), VK_VERSION_MINOR(dev.props.apiVersion), dev.props.driverVersion);
    return 1;
}

// ---- the back end's functions the host calls (libs/include/vk/vk_api.h, rx_nvn.h)
extern "C" {
int renderer_start(int window) { return hsd::start(window != 0); }
void renderer_resize(int width, int height) { hsd::present_resize(width, height); }
void renderer_stats(int64_t* draws, int64_t* skipped, int64_t* pipelines) {
    *draws = *skipped = *pipelines = 0;
    hsd::stats(draws, skipped, pipelines);
}
int renderer_wait_jobs(int64_t timeout_ns) { return hsd::work::wait_all(timeout_ns); }
void rx_wait_writebacks_reading(const void* p, uint64_t n) { hsd::wait_writebacks_reading(p, n); }
int64_t gpu_texture_registrations(void) { return hsd::regs[hsd::R_TEX].load(std::memory_order_relaxed); }
int64_t gpu_textures_made(void) { return hsd::regs[hsd::R_TEX_MADE].load(std::memory_order_relaxed); }
}

void vk::Present(gpu_queue* pQueue, const Texture& texture, const s32 (&crop)[4]) { hsd::present(pQueue, texture, crop); }
void vk::TextureCached(const Texture& texture, bool isCached) { hsd::image_texture_cached(&texture, isCached); }
u64 vk::MeasureImage(const TextureShape& shape, u64* pAlignment) { return hsd::image_need(shape, pAlignment); }
void vk::TargetGiven(const Texture& texture) { hsd::image_target_given(&texture); }
hsd::Image* vk::TextureMade(const vk::Texture& texture, const char* pMaker) {
    hsd::count(hsd::R_TEX_MADE);
    hsd::Image* pImage = hsd::image_texture_created(&texture, pMaker);
    hsd::log_texture_made(texture, pMaker);
    return pImage;
}
void vk::TextureMoved(const vk::Texture& from, const vk::Texture& to) { hsd::log_texture_moved(from, to); }
void vk::TextureEnded(const vk::Texture& texture) {
    hsd::log_texture_ended(texture);
    hsd::count(hsd::R_TEX_GONE);
    hsd::image_texture_released(&texture);
}
void vk::RegisterTexture(s32 id, const vk::Texture* pTexture, const vk::TextureView* pView) { hsd::register_texture(id, pTexture, pView); }
void vk::WriteTexels(const vk::Texture* pTexture, const TextureView* pView, const NVNcopyRegion& region, const u8* pTexels) {
    if (pView != nullptr && pView->HasFormat() && pView->GetFormat() != pTexture->GetFormat()) {
        hos_fatal(nullptr, "texels written to texture %#llx through a view of format %#x (its own: %#x)", (unsigned long long)pTexture->GetGpuAddress(),
                  (unsigned)pView->GetFormat(), (int)pTexture->GetFormat());
    }
    // (tightly packed: rows of whole blocks)
    const FormatBlock block = GetFormatBlock(pTexture->GetFormat());
    const u64 rowBytes = (u64)((region.width > 0 ? region.width : 0) + block.width - 1) / block.width * (u64)block.bytes;
    const u64 rows = (u64)((region.height > 0 ? region.height : 0) + block.height - 1) / block.height;
    const u64 size = rowBytes * rows * (u64)(region.depth > 1 ? region.depth : 1);
    static const bool isLogged = setting_bool(SET_NVN_LOG_TEXELS);
    if (isLogged) {   // (who, from where, and how much of the data is not zero)
        size_t nonZero = 0;
        for (u64 i = 0; i < std::min<u64>(size, 64u << 20); ++i) nonZero += pTexels[i] != 0;
        u64 frames[6] = {};
        nvn_guest_frames(frames, 6);
        hsd::logf("direct: texels written from %p (%zu of %llu bytes nonzero) by %llx < %llx < %llx < %llx < %llx < %llx", pTexels, nonZero, (unsigned long long)size,
                  (unsigned long long)frames[0], (unsigned long long)frames[1], (unsigned long long)frames[2], (unsigned long long)frames[3],
                  (unsigned long long)frames[4], (unsigned long long)frames[5]);
    }
    hsd::count(hsd::R_WRITE_TEXELS);
    hsd::image_write_texels(pTexture, pView != nullptr ? pView->GetFirstLevel() : 0, pView != nullptr ? pView->GetFirstLayer() : 0, &region, pTexels,
                            rowBytes, rowBytes * rows);
    hsd::watch_texels_source(*pTexture, pTexels, size);
}
void vk::ReadTexels(const vk::Texture* pTexture, const TextureView*, const NVNcopyRegion& region, u8*) {
    const TextureShape& d = pTexture->GetShape();
    hos_fatal(nullptr, "texels are read back from texture %p (%ux%ux%u, format %#x, at GPU %#llx), %dx%dx%d of them: the renderer has no such read",
              static_cast<const void*>(pTexture), d.width, d.height, d.depth, static_cast<u32>(d.format), static_cast<unsigned long long>(pTexture->GetGpuAddress()), region.width,
              region.height, region.depth);
}
void vk::RegisterSampler(s32 id, const nn::gfx::SamplerState& sampler) { hsd::register_sampler(id, &sampler); }
