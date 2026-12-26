// The direct back end's start: libvulkan, the instance, the device (one graphics and compute queue), and the functions
// the host calls (libs/include/vk/vk_Renderer.h).

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <string>

#include "host/host_Log.h"
#include "vk_compute.h"
#include "vk_fault.h"
#include "vk_marks.h"
#include "vk_needs.h"
#include "vk_passtime.h"
#include "vk_pstats.h"
#include "vk_internal.h"
#include "vk_Descriptors.h"
#include "vk_Texture.h"
#include "guest/guest_Thread.h"
#include "os.h"
#include "vk/vk_Assets.h"
#include "vk_Renderer.h"
#include "vk_TransientPool.h"
#include "vk_image.h"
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
    host::Log("%s", b);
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

void create_instance() {
    uint32_t version = VK_API_VERSION_1_0;
    if (vkEnumerateInstanceVersion) vkEnumerateInstanceVersion(&version);
    if (version < VK_API_VERSION_1_3) device_fatal("the Vulkan loader is %u.%u: 1.3 is needed", VK_VERSION_MAJOR(version), VK_VERSION_MINOR(version));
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
    if (const VkResult r = vkCreateInstance(&ci, nullptr, &dev.instance); r != VK_SUCCESS) device_fatal("no Vulkan instance was made (VkResult %d)", (int)r);
#define GPU_VK_LOAD(f) f = (PFN_##f)get_instance_proc(dev.instance, #f);
    GPU_VK_INSTANCE(GPU_VK_LOAD)
#undef GPU_VK_LOAD
    validation_instance_made(dev.instance);
    fault_instance_made(dev.instance);   // (HOOKSHOT_GPU_FAULT: the binding reports' messenger)
}

void pick_device() {   // (the discrete GPU: this PC has one)
    uint32_t n = 0;
    vkEnumeratePhysicalDevices(dev.instance, &n, nullptr);
    std::vector<VkPhysicalDevice> all(n);
    vkEnumeratePhysicalDevices(dev.instance, &n, all.data());
    int best = -1, best_score = -1;
    for (uint32_t i = 0; i < n; i++) {
        VkPhysicalDeviceProperties p;
        vkGetPhysicalDeviceProperties(all[i], &p);
        const int score = p.apiVersion < VK_API_VERSION_1_4 ? -1 : p.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 2 : 0;
        if (score > best_score) best = (int)i, best_score = score;
    }
    if (best < 0) device_fatal("no GPU here has a driver of Vulkan 1.4. Update the graphics driver");
    dev.physical = all[best];
    vkGetPhysicalDeviceProperties(dev.physical, &dev.props);
    vkGetPhysicalDeviceMemoryProperties(dev.physical, &dev.memory);
}

void create_device() {
    uint32_t n = 0;
    vkEnumerateDeviceExtensionProperties(dev.physical, nullptr, &n, nullptr);
    std::vector<VkExtensionProperties> exts(n);
    vkEnumerateDeviceExtensionProperties(dev.physical, nullptr, &n, exts.data());
    std::vector<const char*> want;

    // the queues: one family for graphics+compute, and a dedicated compute-only family for async compute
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
    if (dev.queue_family == UINT32_MAX || dev.compute_family == UINT32_MAX)
        device_fatal("%s has no queue family with both graphics and compute (%d), or none for compute alone (%d). Update the graphics driver",
                     dev.props.deviceName, dev.queue_family != UINT32_MAX, dev.compute_family != UINT32_MAX);
    const float priority[1] = {1.0f};
    VkDeviceQueueCreateInfo qs[2] = {{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO}, {VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO}};
    qs[0].queueFamilyIndex = dev.queue_family, qs[0].queueCount = 1, qs[0].pQueuePriorities = priority;
    qs[1].queueFamilyIndex = dev.compute_family, qs[1].queueCount = 1, qs[1].pQueuePriorities = priority;

    marks_device_extensions(exts, want);   // (debug.marks, breadcrumbs for a lost device)
    void* diagnosis = nullptr;
    void** tail = &diagnosis;
    fault_device_extensions(exts, want, tail);   // (debug.fault: binding reports and the driver's fault info)
    const VkPhysicalDeviceFeatures2* f = needs_resolve(exts, want, static_cast<VkBaseOutStructure*>(diagnosis));
    dev.features = f->features;
    VkDeviceCreateInfo ci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    ci.pNext = f;
    ci.queueCreateInfoCount = 2;
    ci.pQueueCreateInfos = qs;
    ci.enabledExtensionCount = (uint32_t)want.size();
    ci.ppEnabledExtensionNames = want.data();
    if (const VkResult r = vkCreateDevice(dev.physical, &ci, nullptr, &dev.device); r != VK_SUCCESS)
        device_fatal("%s made no Vulkan device (VkResult %d)", dev.props.deviceName, (int)r);
#define GPU_VK_LOAD(f) f = (PFN_##f)vkGetDeviceProcAddr(dev.device, #f);
    GPU_VK_DEVICE(GPU_VK_LOAD)
#undef GPU_VK_LOAD
    vkGetDeviceQueue(dev.device, dev.queue_family, 0, &dev.queue);
    vkGetDeviceQueue(dev.device, dev.compute_family, 0, &dev.compute_queue);
    logf("direct: async compute queue: family %u; graphics family %u", dev.compute_family, dev.queue_family);
    fault_device_made();
}

// ---- the object layer: registrations accepted and counted (nothing reads them) ----
enum { R_TEX, R_SAMP, R_TEX_MADE, R_TEX_GONE, R_WRITE_TEXELS, R_COUNT };
std::atomic<int64_t> regs[R_COUNT];
void count(int k) { regs[k].fetch_add(1, std::memory_order_relaxed); }

void register_texture(int id, const vk::Texture* t, const vk::TextureView* v) {
    count(R_TEX);
    pool_texture_registered(id, t, v);
}
void register_sampler(int id, const nn::gfx::SamplerState* p) {
    count(R_SAMP);
    pool_sampler_registered(id, p);
}
}  // namespace
}  // namespace hsd
namespace hsd {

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

void vk::CreateDevice() {
    using namespace hsd;
    strict_enabled = dbg(SET_DBG_STRICT);
    shots_init();
    if (!load_global()) device_fatal("%s is not found: install the graphics driver", OS_LIB("libvulkan.so.1", "vulkan-1.dll"));
    create_instance();
    pick_device();
    create_device();
    if (!vma_init()) device_fatal("no memory allocator was made for %s", dev.props.deviceName);
    draw_device_created();   // (the pools' set, the draws' functions)
    query_device_created();  // (queries, conditions, the resolve step)
    upscale_device_created();
    marks_init();            // (debug.marks; after the draws' functions are loaded)
    pstats_init();   // (debug.pstats=<present>)
    passtime_init();
    logf("direct: %s, Vulkan %u.%u, driver %#x: the direct back end", dev.props.deviceName,
         VK_VERSION_MAJOR(dev.props.apiVersion), VK_VERSION_MINOR(dev.props.apiVersion), dev.props.driverVersion);
}

void vk::StartPresents(bool isWindow) {
    using namespace hsd;
    sync_init();
    memory_init();
    shader_warm();
    dlview_init();   // (debug.dlist_view)
    present_start(isWindow);
}
void vk::ResizePresents(s32 width, s32 height) { hsd::present_resize(width, height); }
vk::RendererCounts vk::GetRendererCounts() { return {.draws = hsd::draws_recorded(), .shaderJobs = (s64)hsd::work::pending()}; }
bool vk::WaitShaderJobs(s64 timeoutNs) { return hsd::work::wait_all(timeoutNs); }
vk::VideoMemoryUse vk::GetVideoMemoryUse() {
    return {.textures = hsd::vram_textures_now.load(std::memory_order_relaxed), .heap = hsd::vram_heap_size.load(std::memory_order_relaxed),
            .process = hsd::vram_usage_now.load(std::memory_order_relaxed), .free = hsd::vram_free_now.load(std::memory_order_relaxed)};
}

void vk::SetTransientRange(u64 begin, u64 end) { hsd::image_pool_range(begin, end); }
void vk::SetTransientPlace(u64 address, u64 size) { hsd::image_pool_slot(address, size); }

void vk::Present(NativeQueue* pQueue, const Texture& texture, const s32 (&crop)[4]) { hsd::present(pQueue, texture, crop); }
void vk::TextureCached(const Texture& texture, bool isCached) { hsd::image_texture_cached(&texture, isCached); }
u64 vk::MeasureImage(const TextureShape& shape, u64* pAlignment) { return hsd::image_need(shape, pAlignment); }
void vk::TargetGiven(const Texture& texture) { hsd::image_target_given(&texture); }
hsd::Image* vk::TextureMade(const vk::Texture& texture, const char* pMaker) {
    hsd::count(hsd::R_TEX_MADE);
    return hsd::image_texture_created(&texture, pMaker);
}
void vk::TextureEnded(const vk::Texture& texture) {
    hsd::count(hsd::R_TEX_GONE);
    hsd::image_texture_released(&texture);
}
void vk::RegisterTexture(s32 id, const vk::Texture* pTexture, const vk::TextureView* pView) { hsd::register_texture(id, pTexture, pView); }
void vk::WriteTexels(const vk::Texture* pTexture, const TextureView* pView, const nn::gfx::CopyRegion& region, const u8* pTexels) {
    if (pView != nullptr && pView->HasFormat() && pView->GetFormat() != pTexture->GetFormat()) {
        host::Fatal("texels written to texture %#llx through a view of format %#x (its own: %#x)", (unsigned long long)pTexture->GetGpuAddress(),
                  (unsigned)pView->GetFormat(), (int)pTexture->GetFormat());
    }
    // (tightly packed: rows of whole blocks)
    const FormatBlock block = GetFormatBlock(pTexture->GetFormat());
    const u64 rowBytes = (u64)((region.width > 0 ? region.width : 0) + block.width - 1) / block.width * (u64)block.bytes;
    const u64 rows = (u64)((region.height > 0 ? region.height : 0) + block.height - 1) / block.height;
    hsd::count(hsd::R_WRITE_TEXELS);
    hsd::image_write_texels(pTexture, pView != nullptr ? pView->GetFirstLevel() : 0, pView != nullptr ? pView->GetFirstLayer() : 0, &region, pTexels,
                            rowBytes, rowBytes * rows);
}
void vk::ReadTexels(const vk::Texture* pTexture, const TextureView*, const nn::gfx::CopyRegion& region, u8*) {
    const TextureShape& d = pTexture->GetShape();
    host::Fatal("texels are read back from texture %p (%ux%ux%u, format %#x, at GPU %#llx), %dx%dx%d of them: the renderer has no such read",
              static_cast<const void*>(pTexture), d.width, d.height, d.depth, static_cast<u32>(d.format), static_cast<unsigned long long>(pTexture->GetGpuAddress()), region.width,
              region.height, region.depth);
}
void vk::RegisterSampler(s32 id, const nn::gfx::SamplerState& sampler) { hsd::register_sampler(id, &sampler); }
