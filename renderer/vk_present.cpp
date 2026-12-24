// The window : each present blits the NVN window texture, with the host's crop, into the swapchain's next image
// (letterboxed by renderer/api/vk_present_rect.h); with no window (headless) into an image of its own. The host's call is
// noted and its GPU work runs in its queue's order (vk_sync.cpp): after every submission handed to that queue
// before it. The swapchain as gpu/legacy/vk/vk_main.cpp makes it, without HDR, the
// overlays' views or Reflex. Every 600 presents: the frame time and the counts of the other parts, one log line each.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "vk_compute.h"
#include "vk_fault.h"
#include "os.h"
#include "vk_assets.h"
#include "vk_cmd.h"
#include "vk_draw.h"
#include "vk_task.h"
#include "vk_dump.h"
#include "vk_pool.h"
#include "vk_shader.h"
#include "vk_image.h"
#include "vk_dlist.h"
#include "vk_dlview.h"
#include "vk_internal.h"
#include "vk_overlay.h"
#include "vk_readback.h"
#include "vk_pass.h"
#include "vk_query.h"
#include "vk_check.h"
#include "vk_marks.h"
#include "vk_passtime.h"
#include "vk_pstats.h"
#include "vk_present_rect.h"

namespace hsd {
// (vk_sync.cpp: debug.gputime / frames, measurement)
bool gputime_on();
void gputime_present_begin(VkCommandBuffer cb, uint32_t& slot);
void gputime_present_end(VkCommandBuffer cb, uint32_t slot);
void gputime_read();
bool gputime_row(double out[3]);
void gputime_stats(char* out, size_t cap);
extern std::atomic<int64_t> st_fence_wait_ns;
namespace {

using clk = std::chrono::steady_clock;
const VkClearColorValue kBlack{{0.0f, 0.0f, 0.0f, 1.0f}};
std::atomic<uint64_t> asked{0};   // (the host's presents)
std::atomic<int64_t> st_no_image{0}, st_shown{0};

VkSwapchainKHR swapchain = VK_NULL_HANDLE;
VkExtent2D extent{1920, 1080};
VkFormat format = VK_FORMAT_R8G8B8A8_UNORM;
std::vector<VkImage> images;
std::vector<VkSemaphore> rendered;   // (per swapchain image: the present waits for its clear)
std::atomic<uint64_t> resize_to{0};
VkImage offscreen = VK_NULL_HANDLE;
VkDeviceMemory offscreen_mem = VK_NULL_HANDLE;
int64_t offscreen_bytes = 0;
uint32_t offscreen_type = 0;
bool unseen = false;
bool swap_src = false;   // (M4d: the swapchain's images can be read: shots)
bool swap_panel = false, offscreen_panel = false;   // (the images can be drawn to: the viewer's panel, vk_overlay.h)   // (no image back in 100 ms: a Wayland window that cannot be seen)

struct Frame {
    VkCommandPool pool = VK_NULL_HANDLE;
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    VkFence done = VK_NULL_HANDLE;
    VkSemaphore acquired = VK_NULL_HANDLE;
    // (M4d: a shot of what this frame presented, read back into its own buffer; written once its fence has passed)
    VkBuffer shot_buf = VK_NULL_HANDLE;
    Mem* shot_mem = nullptr;
    void* shot_map = nullptr;
    int64_t shot_present = 0;   // (0: none waiting)
    int64_t map_present = 0;   // (the waiting brightness map's present, 0: none)
    uint32_t shot_w = 0, shot_h = 0;   // (the waiting shot's size: the presented image's shape, its long side kShotMax)
};

// Shots of the presented frame (gpu_shots: the host's shots / shot_every, as the frozen back end reads
// them): every Nth present the image presented (the swapchain's or the offscreen one, after the blit with the crop) is
// scaled into a 1280x720 RGBA8 image and copied into the frame slot's buffer; once that slot's fence has passed (three
// presents later, where the present waits for it anyway) the pixels go to <dir>/vk_<present>.png on a thread of its own.
// The image and the three buffers are made at the first shot; nothing is made or recorded when shots are off.
// flicker_from: for flicker_presents presents from that one, every present is read back the same way and only its
// brightness map is kept, a line of <dir>/flicker.txt: the present, then the mean grey (0..255) of 16 x 9 cells, rows
// from the top (the smoke test counts single-present glitches in it).
constexpr uint32_t kShotMax = 1280;   // (a shot's long side; the shot image and buffers hold kShotMax x kShotMax)
std::string shot_dir;
int shot_every = 0;
VkImage shot_image = VK_NULL_HANDLE;
Mem* shot_image_mem = nullptr;
bool shot_failed = false;
int64_t run_count = 0;   // (presents run)
// shots_from=in_play|scenario: the shots count their presents from the first present after the shots' anchor (Link first
// in play, or the scenario's anchor command: gpu_shots_anchor, runtime/scenario.c), and none is taken before it, so a
// test's shot N is the same moment after its anchor whatever present the anchor came at
std::atomic<bool> anchor_seen{false};
int64_t shot_origin = 0;   // (the present the shots' numbers count from; -1: waiting for the anchor)
Frame frames[3];
uint32_t frame_index = 0;

// (the 600-present line)
int64_t presents = 0;
clk::time_point last_present{};
std::vector<float> intervals_ms;

/// The frame_rate setting is vsync: presented in step with the display (FIFO); otherwise mailbox where there is one (the
/// game paces itself, runtime/nn_vi.c)
bool vsync_wanted() { return setting_int(SET_FRAME_RATE) == 3; }
bool swap_vsync = false;   // (what the swapchain was made with)

bool create_swapchain(uint32_t width, uint32_t height) {
    VkSurfaceCapabilitiesKHR caps;
    if (vkGetPhysicalDeviceSurfaceCapabilitiesKHR(dev.physical, dev.surface, &caps) != VK_SUCCESS) return false;
    if (caps.currentExtent.width != UINT32_MAX) width = caps.currentExtent.width, height = caps.currentExtent.height;
    if (!width || !height || !(caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT)) return false;
    uint32_t n = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(dev.physical, dev.surface, &n, nullptr);
    if (!n) return false;
    std::vector<VkSurfaceFormatKHR> formats(n);
    vkGetPhysicalDeviceSurfaceFormatsKHR(dev.physical, dev.surface, &n, formats.data());
    VkSurfaceFormatKHR fmt = formats[0];
    for (const auto& f : formats)   // (a UNORM sRGB-tagged one, as vk_main.cpp: Wayland's pass-through entries left out)
        if ((f.format == VK_FORMAT_B8G8R8A8_UNORM || f.format == VK_FORMAT_R8G8B8A8_UNORM) && f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
            fmt = f;
    vkGetPhysicalDeviceSurfacePresentModesKHR(dev.physical, dev.surface, &n, nullptr);
    std::vector<VkPresentModeKHR> modes(n);
    vkGetPhysicalDeviceSurfacePresentModesKHR(dev.physical, dev.surface, &n, modes.data());
    VkPresentModeKHR mode = VK_PRESENT_MODE_FIFO_KHR;
    swap_vsync = vsync_wanted();
    for (auto m : modes)
        if (m == VK_PRESENT_MODE_MAILBOX_KHR && !swap_vsync) mode = m;
    VkSwapchainCreateInfoKHR ci{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
    ci.surface = dev.surface;
    ci.minImageCount = std::max(caps.minImageCount, 3u);
    if (caps.maxImageCount) ci.minImageCount = std::min(ci.minImageCount, caps.maxImageCount);
    ci.imageFormat = fmt.format;
    ci.imageColorSpace = fmt.colorSpace;
    ci.imageExtent = {width, height};
    ci.imageArrayLayers = 1;
    ci.imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    if (shot_every && (caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_SRC_BIT)) ci.imageUsage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;   // (M4d: shots)
    swap_src = (ci.imageUsage & VK_IMAGE_USAGE_TRANSFER_SRC_BIT) != 0;
    if (caps.supportedUsageFlags & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT) ci.imageUsage |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;   // (F9's panel)
    swap_panel = (ci.imageUsage & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT) != 0;
    ci.preTransform = caps.currentTransform;
    ci.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    if (!(caps.supportedCompositeAlpha & ci.compositeAlpha))
        for (VkCompositeAlphaFlagBitsKHR a : {VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR, VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR,
                                              VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR})
            if (caps.supportedCompositeAlpha & a) {
                ci.compositeAlpha = a;
                break;
            }
    ci.presentMode = mode;
    ci.clipped = VK_TRUE;
    ci.oldSwapchain = swapchain;
    VkSwapchainKHR sc = VK_NULL_HANDLE;
    const VkResult r = vkCreateSwapchainKHR(dev.device, &ci, nullptr, &sc);
    if (swapchain) {   // (retired even when the new one failed; its images' presents done first)
        {
            std::lock_guard qk(dev.queue_mu);
            sync_send_handed();
            vkDeviceWaitIdle(dev.device);
        }
        for (VkSemaphore s : rendered) vkDestroySemaphore(dev.device, s, nullptr);
        rendered.clear(), images.clear();
        overlay_forget();
        vkDestroySwapchainKHR(dev.device, swapchain, nullptr);
        swapchain = VK_NULL_HANDLE;
    }
    if (r != VK_SUCCESS) {
        logf("direct: vkCreateSwapchainKHR failed (VkResult %d, %ux%u)", (int)r, width, height);
        return false;
    }
    vkGetSwapchainImagesKHR(dev.device, sc, &n, nullptr);
    images.resize(n);
    vkGetSwapchainImagesKHR(dev.device, sc, &n, images.data());
    rendered.assign(n, VK_NULL_HANDLE);
    VkSemaphoreCreateInfo si{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    for (auto& s : rendered) vkCreateSemaphore(dev.device, &si, nullptr, &s);
    swapchain = sc, extent = {width, height}, format = fmt.format;
    logf("direct: swapchain %ux%u, %u images, %s", width, height, n, mode == VK_PRESENT_MODE_MAILBOX_KHR ? "mailbox" : "fifo");
    return true;
}

bool make_offscreen() {
    VkImageCreateInfo ii{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ii.imageType = VK_IMAGE_TYPE_2D;
    ii.format = format;
    ii.extent = {extent.width, extent.height, 1};
    ii.mipLevels = ii.arrayLayers = 1;
    ii.samples = VK_SAMPLE_COUNT_1_BIT;
    ii.tiling = VK_IMAGE_TILING_OPTIMAL;
    ii.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;   // (M4d: shots read it)
    offscreen_panel = dlview_armed.load();   // (debug.dlist_view: the viewer's panel is drawn into it)
    if (offscreen_panel) ii.usage |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    ii.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (vkCreateImage(dev.device, &ii, nullptr, &offscreen) != VK_SUCCESS) return false;
    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(dev.device, offscreen, &req);
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize = req.size;
    ai.memoryTypeIndex = UINT32_MAX;
    for (uint32_t i = 0; i < dev.memory.memoryTypeCount && ai.memoryTypeIndex == UINT32_MAX; i++)
        if ((req.memoryTypeBits >> i & 1) && (dev.memory.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT))
            ai.memoryTypeIndex = i;
    VkDeviceMemory mem;
    if (ai.memoryTypeIndex == UINT32_MAX || vkAllocateMemory(dev.device, &ai, nullptr, &mem) != VK_SUCCESS) return false;
    mem_account(MO_OTHER, ai.memoryTypeIndex, (int64_t)req.size);
    offscreen_mem = mem, offscreen_bytes = (int64_t)req.size, offscreen_type = ai.memoryTypeIndex;
    return vkBindImageMemory(dev.device, offscreen, mem, 0) == VK_SUCCESS;
}

// (no window: a resize remakes the image at the new size, after the frames that use the old one)
bool resize_offscreen(uint32_t width, uint32_t height) {
    for (Frame& f : frames) vkWaitForFences(dev.device, 1, &f.done, VK_TRUE, UINT64_MAX);
    overlay_forget();
    vkDestroyImage(dev.device, offscreen, nullptr);
    vkFreeMemory(dev.device, offscreen_mem, nullptr);
    mem_account(MO_OTHER, offscreen_type, -offscreen_bytes);
    extent = {width, height};
    logf("direct: no window: the image is now %ux%u", width, height);
    return make_offscreen();
}

void barrier(VkCommandBuffer cmd, VkImage image, VkImageLayout from, VkImageLayout to, VkPipelineStageFlags2 src,
             VkAccessFlags2 src_access, VkPipelineStageFlags2 dst, VkAccessFlags2 dst_access) {
    VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
    b.srcStageMask = src, b.srcAccessMask = src_access, b.dstStageMask = dst, b.dstAccessMask = dst_access;
    b.oldLayout = from, b.newLayout = to;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = image;
    b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    VkDependencyInfo d{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    d.imageMemoryBarrierCount = 1;
    d.pImageMemoryBarriers = &b;
    vkCmdPipelineBarrier2(cmd, &d);
}

void memory_lines() {
    static char v[2048], m[2048], c[2048];
    mem_owner_stats(v, m, c, sizeof v);
    size_t k = std::min(std::strlen(c), sizeof c - 4);
    c[k++] = ';', c[k++] = ' ', c[k] = 0;
    k += cmd_held_stats(c + k, sizeof c - k);
    shader_held_stats(c + k, sizeof c - k);
    logf("direct: %s", v);
    logf("direct: %s", m);
    logf("direct: %s", c);
}

bool shots_ready() {
    if (shot_image) return true;
    if (shot_failed) return false;
    shot_failed = true;
    VkImageCreateInfo ii{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ii.imageType = VK_IMAGE_TYPE_2D;
    ii.format = VK_FORMAT_R8G8B8A8_UNORM;
    ii.extent = {kShotMax, kShotMax, 1};
    ii.mipLevels = ii.arrayLayers = 1;
    ii.samples = VK_SAMPLE_COUNT_1_BIT;
    ii.tiling = VK_IMAGE_TILING_OPTIMAL;
    ii.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    if (!mem_image(ii, shot_image, shot_image_mem)) {
        shot_image = VK_NULL_HANDLE;
        logf("direct: shots: no image for them");
        return false;
    }
    for (Frame& f : frames)
        if (!mem_buffer((uint64_t)kShotMax * kShotMax * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true, f.shot_buf, f.shot_mem, &f.shot_map) || !f.shot_map) {
            logf("direct: shots: no readback buffer");
            return false;
        }
    shot_failed = false;
    logf("direct: shots of the presented frame every %d presents, the presented shape at %u on its long side, into %s", shot_every, kShotMax, shot_dir.c_str());
    return true;
}

void map_write(const Frame& f) {
    static FILE* out = std::fopen((shot_dir + "/flicker.txt").c_str(), "w");
    if (!out) return;
    const uint8_t* px = (const uint8_t*)f.shot_map;
    std::fprintf(out, "%lld", (long long)f.map_present);
    for (uint32_t cy = 0; cy < 9; cy++)
        for (uint32_t cx = 0; cx < 16; cx++) {
            uint64_t sum = 0, n = 0;   // (every fourth pixel each way: cheap on the present thread)
            for (uint32_t y = cy * f.shot_h / 9; y < (cy + 1) * f.shot_h / 9; y += 4)
                for (uint32_t x = cx * f.shot_w / 16; x < (cx + 1) * f.shot_w / 16; x += 4) {
                    const uint8_t* p = px + ((size_t)y * f.shot_w + x) * 4;
                    sum += (p[0] * 19595u + p[1] * 38470u + p[2] * 7471u + 0x8000u) >> 16, n++;
                }
            std::fprintf(out, " %llu", (unsigned long long)(n ? (sum + n / 2) / n : 0));
        }
    std::fputc('\n', out);
    std::fflush(out);
    // (flicker_colour.txt: per mapped present, the pixels (every second each way) of a saturated magenta and of a saturated
    // red, the colours of a light flood: a flicker the brightness map can miss)
    static FILE* col = std::fopen((shot_dir + "/flicker_colour.txt").c_str(), "w");
    if (!col) return;
    uint64_t mag = 0, red = 0, all = 0;
    for (uint32_t y = 0; y < f.shot_h; y += 2)
        for (uint32_t x = 0; x < f.shot_w; x += 2) {
            const uint8_t* p = px + ((size_t)y * f.shot_w + x) * 4;
            all++;
            if (p[0] > 200 && p[1] < 90 && p[2] > 160) mag++;
            else if (p[0] > 200 && p[1] < 90 && p[2] < 90) red++;
        }
    std::fprintf(col, "%lld %llu %llu %llu\n", (long long)f.map_present, (unsigned long long)mag, (unsigned long long)red,
                 (unsigned long long)all);
    std::fflush(col);
    static int kept = 0;   // (the first frames with a flood of either, as PPMs beside it)
    if ((mag > all / 100 || red > all / 100) && kept < 8) {
        char path[1200];
        std::snprintf(path, sizeof path, "%s/flood_%06lld.ppm", shot_dir.c_str(), (long long)f.map_present);
        if (FILE* o = std::fopen(path, "wb")) {
            std::fprintf(o, "P6 %u %u 255\n", f.shot_w, f.shot_h);
            for (size_t i = 0; i < (size_t)f.shot_w * f.shot_h; i++) std::fwrite(px + 4 * i, 1, 3, o);
            std::fclose(o);
            kept++;
        }
    }
}

void shot_write(Frame& f) {   // (its fence has passed)
    if (!f.shot_present && !f.map_present) return;
    mem_invalidate(f.shot_mem);
    if (f.map_present) map_write(f), f.map_present = 0;
    if (!f.shot_present) return;
    auto px = std::make_shared<std::vector<uint8_t>>((const uint8_t*)f.shot_map, (const uint8_t*)f.shot_map + (size_t)f.shot_w * f.shot_h * 4);
    char path[1200];
    std::snprintf(path, sizeof path, "%s/vk_%06lld.png", shot_dir.c_str(), (long long)f.shot_present);
    f.shot_present = 0;
    struct Job { std::shared_ptr<std::vector<uint8_t>> px; std::string p; uint32_t w, h; };
    Job* job = new Job{px, path, f.shot_w, f.shot_h};
    os_thread* t = os_thread_start([](void* arg) {
        const std::unique_ptr<Job> j((Job*)arg);
        for (size_t i = 3; i < j->px->size(); i += 4) (*j->px)[i] = 255;   // (opaque, as shown)
        // (under another name, then renamed: a run stopped while it writes leaves no half-written shot)
        const std::string tmp = j->p + ".part";
        if (!dump_write_png(tmp.c_str(), j->px->data(), j->w, j->h) || std::rename(tmp.c_str(), j->p.c_str()))
            logf("direct: shots: %s not written", j->p.c_str());
    }, job, 0, "direct shot");
    if (t) os_thread_release(t);
    else delete job;
}

// the presented image dst (TRANSFER_DST, its blit done) into the shot image and f's buffer; dst back in TRANSFER_DST
void shot_record(Frame& f, VkImage dst) {
    const uint32_t ew = extent.width ? extent.width : 1, eh = extent.height ? extent.height : 1;
    f.shot_w = ew >= eh ? kShotMax : std::max(1u, (uint32_t)((uint64_t)kShotMax * ew / eh));
    f.shot_h = ew >= eh ? std::max(1u, (uint32_t)((uint64_t)kShotMax * eh / ew)) : kShotMax;
    barrier(f.cmd, dst, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
            VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
    barrier(f.cmd, shot_image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
            VK_ACCESS_2_TRANSFER_READ_BIT, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
    VkImageBlit b{};
    b.srcSubresource = b.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    b.srcOffsets[1] = {(int)extent.width, (int)extent.height, 1};
    b.dstOffsets[1] = {(int)f.shot_w, (int)f.shot_h, 1};
    vkCmdBlitImage(f.cmd, dst, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, shot_image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &b, VK_FILTER_LINEAR);
    barrier(f.cmd, shot_image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
            VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
    VkBufferImageCopy c{};
    c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    c.imageExtent = {f.shot_w, f.shot_h, 1};
    vkCmdCopyImageToBuffer(f.cmd, shot_image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, f.shot_buf, 1, &c);
    VkMemoryBarrier2 mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
    mb.srcStageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, mb.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    mb.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT, mb.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
    VkDependencyInfo d{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    d.memoryBarrierCount = 1;
    d.pMemoryBarriers = &mb;
    vkCmdPipelineBarrier2(f.cmd, &d);
    barrier(f.cmd, dst, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
            VK_ACCESS_2_TRANSFER_READ_BIT, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
}

void log_line() {
    std::vector<float> v = intervals_ms;
    intervals_ms.clear();
    std::sort(v.begin(), v.end());
    double sum = 0;
    for (float x : v) sum += x;
    const double mean = v.empty() ? 0 : sum / v.size();
    auto pct = [&](double p) { return v.empty() ? 0.0 : (double)v[std::min(v.size() - 1, (size_t)(p * v.size()))]; };
    logf("vk: %lld presents, %.1f fps (direct); frame time %.2f ms mean, %.2f median, %.2f p99, %.2f max", (long long)presents,
         mean > 0 ? 1000.0 / mean : 0.0, mean, pct(0.5), pct(0.99), v.empty() ? 0.0 : (double)v.back());
    static char b[8192];
    if (gputime_on()) {
        gputime_stats(b, sizeof b);
        logf("direct: %s", b);
    }
    const double frames = 600;
    lists_stats(b, sizeof b, frames);
    logf("direct: %s", b);
    sync_stats(b, sizeof b, frames);
    logf("direct: %s", b);
    regs_stats(b, sizeof b);
    logf("direct: %s", b);
    pass_stats(b, sizeof b, frames);
    logf("direct: %s", b);
    jobs_stats(b, sizeof b, frames);   // 
    logf("direct: %s", b);
    query_stats(b, sizeof b, frames);
    if (*b) logf("direct: %s", b);
    readback_stats(b, sizeof b, frames);
    logf("direct: %s", b);
    image_stats(b, sizeof b);
    char* own = std::strstr(b, "; not from the store");   // (M6f: the images' memory on a line of its own)
    if (own) *own = 0;
    logf("direct: %s; presents shown %lld, with no image %lld", b, (long long)st_shown.exchange(0), (long long)st_no_image.exchange(0));
    if (own) logf("direct: images' memory: %s", own + 2);
    image_pool_stats(b, sizeof b);
    logf("direct: %s", b);
    static const bool log_pass = dbg_log(SET_DBG_LOGPASS), log_lists = dbg_log(SET_DBG_LOGLISTS);
    pool_stale_census(b, sizeof b);
    char text[8192 + 32];
    std::snprintf(text, sizeof text, "direct: transient pool: %s", b);
    logf_changed("transient pool: descriptor ids", text);
    if (log_pass) {
        sync_age_stats(b, sizeof b);
        logf("direct: transient pool: %s", b);
    }
    cmd_stats(b, sizeof b, frames);
    logf("direct: %s", b);
    assets_stats(b, sizeof b, frames);
    logf("direct: %s", b);
    memory_stats(b, sizeof b);
    logf("direct: %s", b);
    mem_stats(b, sizeof b);   // 
    logf("direct: %s", b);
    if (log_lists) {
        sites_stats(b, sizeof b, frames);
        logf("direct: %s", b);
    }
    draw_log(frames);   // 
    compute_log(frames);   // 
    validation_stats(b, sizeof b);
    std::snprintf(text, sizeof text, "validation: %s", b);
    logf_changed("validation", text);
    strict_stats(b, sizeof b);
    std::snprintf(text, sizeof text, "strict: %s", b);
    logf_changed("strict", text);
}

}  // namespace

/// stats_after=<seconds>: the memory lines and the images', assets' and the memory pools' lines at that time, for a run that
/// presents nothing yet (the 600-present lines never come); from a thread of its own (the lines read atomics and take
/// their own locks)
void stats_after_start() {
    const int64_t after = setting_int(SET_STATS_AFTER);
    if (after <= 0) return;
    std::thread([after] {
        std::this_thread::sleep_for(std::chrono::seconds(after));
        static char b[8192];
        logf("direct: stats after %lld s (presents %lld)", (long long)after, (long long)presents);
        // (the lines that take no image lock first: a thread stuck making an image holds it)
        mem_stats(b, sizeof b);
        logf("direct: %s", b);
        memory_stats(b, sizeof b);
        logf("direct: %s", b);
        assets_stats(b, sizeof b, 1);
        logf("direct: %s", b);
        memory_lines();
        image_stats(b, sizeof b);
        logf("direct: %s", b);
        image_pool_stats(b, sizeof b);
        logf("direct: %s", b);
    }).detach();
}

int present_start(bool window) {
    VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pi.queueFamilyIndex = dev.queue_family;
    VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    fi.flags = VK_FENCE_CREATE_SIGNALED_BIT;
    VkSemaphoreCreateInfo si{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    for (Frame& f : frames) {
        VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        if (vkCreateCommandPool(dev.device, &pi, nullptr, &f.pool) != VK_SUCCESS) return 0;
        ai.commandPool = f.pool, ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, ai.commandBufferCount = 1;
        if (vkAllocateCommandBuffers(dev.device, &ai, &f.cmd) != VK_SUCCESS || vkCreateFence(dev.device, &fi, nullptr, &f.done) != VK_SUCCESS ||
            vkCreateSemaphore(dev.device, &si, nullptr, &f.acquired) != VK_SUCCESS)
            return 0;
    }
    if (!window) {   // (headless: an image of the size a resize before the start asked for, else 1920x1080)
        dev.offscreen = true;
        if (const uint64_t want = resize_to.exchange(0, std::memory_order_acquire)) extent = {(uint32_t)(want >> 32), (uint32_t)want};
        logf("direct: no window: presents clear an image of their own (%ux%u)", extent.width, extent.height);
        return make_offscreen() ? 1 : 0;
    }
    if (!hos_window_vulkan_surface((void*)dev.instance, (void*)&dev.surface)) {
        logf("direct: SDL_Vulkan_CreateSurface failed");
        return 0;
    }
    VkBool32 ok = VK_FALSE;
    vkGetPhysicalDeviceSurfaceSupportKHR(dev.physical, dev.queue_family, dev.surface, &ok);
    int width = 0, height = 0;
    hos_window_pixel_size(&width, &height);
    if (!ok || width <= 0 || height <= 0 || !create_swapchain((uint32_t)width, (uint32_t)height)) {
        logf("direct: no swapchain for the window (%dx%d, present support %u)", width, height, ok);
        return 0;
    }
    return 1;
}

void present_resize(int width, int height) {   // (the window's thread: noted; the next present makes the swapchain or image)
    if (width <= 0 || height <= 0) return;
    resize_to.store((uint64_t)(uint32_t)width << 32 | (uint32_t)height, std::memory_order_release);
}

uint64_t present_count() { return asked.load(std::memory_order_acquire); }

void present(const nvn_tex* t, const int* crop) {   // (the guest's Presentation Thread)
    const auto now = clk::now();
    if (presents) intervals_ms.push_back(std::chrono::duration<float, std::milli>(now - last_present).count());
    {   // (debug.frames= each present's interval in frames.csv; with gputime also the GPU's frame time, busy and idle as the
        // timestamps of an earlier frame came in, a row late; measurement)
        static FILE* frames_file = dbg(SET_DBG_FRAMES) ? std::fopen("frames.csv", "w") : nullptr;
        if (frames_file && presents) {
            double g[3] = {0, 0, 0};
            const bool have = gputime_row(g);
            std::fprintf(frames_file, "%lld,%.4f,%.4f,%.4f,%.4f\n", (long long)presents, std::chrono::duration<double, std::milli>(now - last_present).count(),
                         have ? g[0] : -1.0, have ? g[1] : -1.0, have ? g[2] : -1.0);
            if (presents % 600 == 0) std::fflush(frames_file);
        }
    }
    last_present = now;
    presents++;
    if (presents % 600 == 0) log_line();
    if (presents % kMemoryPeriod == 0) memory_lines();
    const uint64_t n = asked.fetch_add(1, std::memory_order_acq_rel) + 1;
    strict_present(n);   // (M6b: arming)
    image_sweep(n);
    mem_budget_sample(image_dying_bytes());   // 
    assets_present(n);
    dump_present(n);
    dlist_present(n);   // (debug.dlist)
    pstats_present(n);   // (M6h: debug.pstats)
    passtime_present(n);
    lists_present(n);
    pool_samplers_present();
    sync_present(t, crop);
    if (dlview_armed.load(std::memory_order_relaxed)) dlview_present(n, t, crop);   // (the display-list viewer: vk_dlview.h)
}

void present_run(const nvn_tex& t, const int crop[4]) {   // (vk_sync.cpp's mu held: one at a time)
    draw_meshlog_after();   // (M4a: debug.meshlog's GPU-side records)
    if (const uint64_t want = dev.offscreen ? resize_to.exchange(0, std::memory_order_acquire) : 0; want)
        if (!resize_offscreen((uint32_t)(want >> 32), (uint32_t)want)) return;
    // (a new present mode, the frame_rate setting changed while the game runs: the swapchain made again at its size)
    if (!dev.offscreen && swapchain && vsync_wanted() != swap_vsync) resize_to.store((uint64_t)extent.width << 32 | extent.height);
    if (const uint64_t want = dev.offscreen ? 0 : resize_to.exchange(0, std::memory_order_acquire); want || (!dev.offscreen && !swapchain))
        if (!create_swapchain(want ? (uint32_t)(want >> 32) : extent.width, want ? (uint32_t)want : extent.height)) return;
    Frame& f = frames[frame_index];
    frame_index = (frame_index + 1) % 3;
    {
        const auto w0 = clk::now();
        if (vkWaitForFences(dev.device, 1, &f.done, VK_TRUE, UINT64_MAX) == VK_ERROR_DEVICE_LOST) device_lost("a present's fence wait");
        st_fence_wait_ns.fetch_add(std::chrono::duration_cast<std::chrono::nanoseconds>(clk::now() - w0).count(), std::memory_order_relaxed);
    }
    if (gputime_on()) gputime_read();   // 
    shot_write(f);   // (M4d: the shot this slot took three presents ago)
    const int64_t number = ++run_count;
    if (shot_origin < 0 && anchor_seen.load(std::memory_order_relaxed)) {
        shot_origin = number;
        logf("direct: shots counted from present %lld, the first after the shots' anchor (shots_from=%s)", (long long)number,
             setting_int(SET_SHOTS_FROM) == 2 ? "scenario" : "in_play");
    }
    const int64_t shot_n = shot_origin < 0 ? 0 : number - shot_origin;   // (the shot's number)
    const bool shot = shot_every && shot_n > 0 && shot_n % shot_every == 0 && (dev.offscreen || swap_src) && shots_ready();
    const int64_t map_from = shot_every ? setting_int(SET_FLICKER_FROM) : 0;
    const bool map = map_from && number >= map_from && number < map_from + setting_int(SET_FLICKER_PRESENTS) && (dev.offscreen || swap_src) && shots_ready();
    uint32_t index = 0;
    VkImage dst = offscreen;
    if (!dev.offscreen) {
        const VkResult r = vkAcquireNextImageKHR(dev.device, swapchain, unseen ? 0 : 100000000ull, f.acquired, VK_NULL_HANDLE, &index);
        if (r == VK_TIMEOUT || r == VK_NOT_READY) {
            if (!unseen) logf("direct: the window is not shown (no image back in 100 ms): frames are not shown until it is");
            unseen = true;
            return;
        }
        unseen = false;
        if (r == VK_ERROR_OUT_OF_DATE_KHR) {
            create_swapchain(extent.width, extent.height);
            return;
        }
        if (r != VK_SUCCESS && r != VK_SUBOPTIMAL_KHR) return;
        dst = images[index];
    }
    Image* src = t.gpu ? image_find(&t) : nullptr;
    if (src && (src->placeholder || !(src->aspect & VK_IMAGE_ASPECT_COLOR_BIT))) src = nullptr;
    (src ? st_shown : st_no_image).fetch_add(1, std::memory_order_relaxed);
    vkResetFences(dev.device, 1, &f.done);
    vkResetCommandPool(dev.device, f.pool, 0);
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(f.cmd, &bi);
    uint32_t gt_slot = 0;
    if (gputime_on()) gputime_present_begin(f.cmd, gt_slot);   // 
    if (passtime_on()) passtime_top(f.cmd);
    // (after the frame's work on the queue: the window texture's writes, before the blit reads it)
    VkMemoryBarrier2 mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
    mb.srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, mb.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
    mb.dstStageMask = VK_PIPELINE_STAGE_2_BLIT_BIT, mb.dstAccessMask = VK_ACCESS_2_TRANSFER_READ_BIT;
    VkDependencyInfo d{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    d.memoryBarrierCount = 1;
    d.pMemoryBarriers = &mb;
    vkCmdPipelineBarrier2(f.cmd, &d);
    barrier(f.cmd, dst, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, 0,
            VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
    const VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    const hsd::PresentRect rect = src ? hsd::present_rect(src->width, src->height, crop, extent.width, extent.height)
                                        : hsd::PresentRect{0, 0, 0, 0};
    const hsd::PresentSourceRect from = src ? hsd::present_source_rect(src->width, src->height, crop) : hsd::PresentSourceRect{};
    const bool bars = !src || !from.w || !from.h || rect.x || rect.y || rect.w != extent.width || rect.h != extent.height;
    if (bars) {
        vkCmdClearColorImage(f.cmd, dst, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &kBlack, 1, &range);
        barrier(f.cmd, dst, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
    }
    if (src && from.w && from.h && rect.w && rect.h) {
        VkImageBlit b{};
        b.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        b.srcOffsets[0] = {(int)from.x, (int)from.y, 0};
        b.srcOffsets[1] = {(int)(from.x + from.w), (int)(from.y + from.h), 1};
        b.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        b.dstOffsets[0] = {(int)rect.x, (int)rect.y, 0};
        b.dstOffsets[1] = {(int)(rect.x + rect.w), (int)(rect.y + rect.h), 1};
        vkCmdBlitImage(f.cmd, src->image, VK_IMAGE_LAYOUT_GENERAL, dst, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &b, VK_FILTER_LINEAR);
    }
    if (dlview_frozen() && (dev.offscreen ? offscreen_panel : swap_panel)) overlay_draw(f.cmd, dst, format, extent, (uint32_t)(&f - frames));   // (the viewer's panel)
    fault_present_note((uint64_t)number, src && from.w && from.h && rect.w && rect.h ? (uint64_t)src->image : 0, src ? src->width : 0,
                       src ? src->height : 0, (uint64_t)dst);   // (HOOKSHOT_GPU_FAULT: what this present reads)
    if (shot || map) shot_record(f, dst);
    if (shot) f.shot_present = shot_n;
    if (map) f.map_present = number;
    if (!dev.offscreen)
        barrier(f.cmd, dst, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_NONE, 0);
    if (passtime_on()) {
        PassLabel pl;
        pl.what = PT_PRESENT, pl.w = extent.width, pl.h = extent.height;
        passtime_end(f.cmd, pl);
    }
    if (gputime_on()) gputime_present_end(f.cmd, gt_slot);
    vkEndCommandBuffer(f.cmd);
    VkCommandBufferSubmitInfo cb{VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
    cb.commandBuffer = f.cmd;
    VkSemaphoreSubmitInfo wait{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO}, signal{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
    wait.semaphore = f.acquired, wait.stageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
    signal.semaphore = dev.offscreen ? VK_NULL_HANDLE : rendered[index], signal.stageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
    VkSubmitInfo2 si{VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
    si.commandBufferInfoCount = 1;
    si.pCommandBufferInfos = &cb;
    if (!dev.offscreen) si.waitSemaphoreInfoCount = si.signalSemaphoreInfoCount = 1, si.pWaitSemaphoreInfos = &wait, si.pSignalSemaphoreInfos = &signal;
    std::lock_guard qk(dev.queue_mu);
    sync_send_handed();   // (the frame's work handed over before it: on the queue first)
    fault_submit_note("a present", 0, 0, 1, 1, (uint64_t)f.cmd);   // (HOOKSHOT_GPU_FAULT; its fence, not the timeline)
    VkResult r = vkQueueSubmit2(dev.queue, 1, &si, f.done);
    if (r == VK_SUCCESS && !dev.offscreen) {
        VkPresentInfoKHR pi{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
        pi.waitSemaphoreCount = 1;
        pi.pWaitSemaphores = &rendered[index];
        pi.swapchainCount = 1;
        pi.pSwapchains = &swapchain;
        pi.pImageIndices = &index;
        r = vkQueuePresentKHR(dev.queue, &pi);
        if (r == VK_ERROR_OUT_OF_DATE_KHR || r == VK_SUBOPTIMAL_KHR) resize_to.store((uint64_t)extent.width << 32 | extent.height);
        else if (r != VK_SUCCESS) logf("direct: vkQueuePresentKHR: VkResult %d", (int)r);
    } else if (r != VK_SUCCESS) {
        logf("direct: the present's submit failed (VkResult %d)", (int)r);
        if (r == VK_ERROR_DEVICE_LOST) device_lost("the present's submit");
    }
}

}  // namespace hsd

extern "C" void gpu_shots(const char* dir, int every) {   // (before the renderer starts)
    if (!dir || !*dir || every <= 0) return;
    hsd::shot_dir = dir, hsd::shot_every = every;
    if (setting_int(SET_SHOTS_FROM)) hsd::shot_origin = -1;
}

extern "C" void gpu_shots_anchor(void) { hsd::anchor_seen.store(true, std::memory_order_relaxed); }
bool hsd::shots_anchor_seen() { return anchor_seen.load(std::memory_order_relaxed); }
