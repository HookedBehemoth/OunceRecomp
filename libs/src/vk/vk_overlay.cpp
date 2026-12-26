// The display-list viewer's panel (vk_overlay.h, docs/dlist.md): Dear ImGui over the presented image while the viewer
// holds a frame. The frame's tree (submissions, lists, packets, passes, commands) with a filter, the selected node's
// state and the images it writes and reads, the step, the mutes and the highlight, which go to the viewer as its DlCtl
// (vk_dlview.h); and the view: a texture the frame writes or reads, as it is at the step, scaled for the eye
// (shaders/dlist_view.glsl), with the diff of the step's command, the pixel under the pointer and the pixel history. And the
// host's line for the player (host_Notice.h), with or without the viewer.
#include "vk_overlay.h"
#include "vk_monitor.h"

#include <imgui.h>
#include <imgui_impl_vulkan.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include <shaders/dlist_view_f_spv.h>
#include <shaders/dlist_view_i_spv.h>
#include <shaders/dlist_view_u_spv.h>

#include "host/host_Notice.h"
#include "host/media/host_Window.h"
#include "vk_Viewer.h"
#include "vk_dlview.h"
#include "vk_image.h"
#include "vk_pool.h"

namespace vk {
namespace {

using clk = std::chrono::steady_clock;
using host::media::PanelEvent;

// ---- the input, from the window's loop (main thread), taken at the next panel frame
std::mutex in_mu;
std::vector<PanelEvent> inbox;

ImGuiKey key_of(int sc) {   // (SDL's scancodes, USB HID usages)
    if (sc >= 4 && sc <= 29) return (ImGuiKey)(ImGuiKey_A + (sc - 4));
    if (sc >= 30 && sc <= 38) return (ImGuiKey)(ImGuiKey_1 + (sc - 30));
    if (sc >= 58 && sc <= 69) return (ImGuiKey)(ImGuiKey_F1 + (sc - 58));
    switch (sc) {
    case 39: return ImGuiKey_0;
    case 40: return ImGuiKey_Enter;
    case 41: return ImGuiKey_Escape;
    case 42: return ImGuiKey_Backspace;
    case 43: return ImGuiKey_Tab;
    case 44: return ImGuiKey_Space;
    case 45: return ImGuiKey_Minus;
    case 46: return ImGuiKey_Equal;
    case 54: return ImGuiKey_Comma;
    case 55: return ImGuiKey_Period;
    case 56: return ImGuiKey_Slash;
    case 73: return ImGuiKey_Insert;
    case 74: return ImGuiKey_Home;
    case 75: return ImGuiKey_PageUp;
    case 76: return ImGuiKey_Delete;
    case 77: return ImGuiKey_End;
    case 78: return ImGuiKey_PageDown;
    case 79: return ImGuiKey_RightArrow;
    case 80: return ImGuiKey_LeftArrow;
    case 81: return ImGuiKey_DownArrow;
    case 82: return ImGuiKey_UpArrow;
    case 224: return ImGuiKey_LeftCtrl;
    case 225: return ImGuiKey_LeftShift;
    case 226: return ImGuiKey_LeftAlt;
    case 228: return ImGuiKey_RightCtrl;
    case 229: return ImGuiKey_RightShift;
    case 230: return ImGuiKey_RightAlt;
    default: return ImGuiKey_None;
    }
}

void feed(ImGuiIO& io) {
    std::vector<PanelEvent> evs;
    {
        std::lock_guard lk(in_mu);
        evs.swap(inbox);
    }
    for (const PanelEvent& e : evs) {
        switch (e.kind) {
        case PanelEvent::Kind::Motion: io.AddMousePosEvent(e.x, e.y); break;
        case PanelEvent::Kind::Leave: io.AddMousePosEvent(-FLT_MAX, -FLT_MAX); break;
        case PanelEvent::Kind::Button:
            io.AddMousePosEvent(e.x, e.y);
            if (e.button >= 1 && e.button <= 3) io.AddMouseButtonEvent(e.button == 1 ? 0 : e.button == 3 ? 1 : 2, e.isDown);
            break;
        case PanelEvent::Kind::Wheel: io.AddMouseWheelEvent(0, e.wheel); break;
        case PanelEvent::Kind::Key:
            io.AddKeyEvent(ImGuiMod_Ctrl, (e.modifiers & 0x00C0) != 0);
            io.AddKeyEvent(ImGuiMod_Shift, (e.modifiers & 0x0003) != 0);
            io.AddKeyEvent(ImGuiMod_Alt, (e.modifiers & 0x0300) != 0);
            io.AddKeyEvent(ImGuiMod_Super, (e.modifiers & 0x0C00) != 0);
            if (const ImGuiKey k = key_of(e.scancode); k != ImGuiKey_None) io.AddKeyEvent(k, e.isDown);
            break;
        case PanelEvent::Kind::Text: io.AddInputCharactersUTF8(e.text); break;
        }
    }
}

// ---- Dear ImGui and its Vulkan backend, made at the first frame held
bool ready = false, failed = false;
VkFormat made_for = VK_FORMAT_UNDEFINED;
VkFormat pipeline_format = VK_FORMAT_UNDEFINED;   // (the backend keeps a pointer to it)
std::unordered_map<VkImage, VkImageView> views;
ImGuiStyle base_style;
float style_scale = 0;
clk::time_point last_frame{};

PFN_vkVoidFunction load(const char* name, void*) { return get_instance_proc(dev.instance, name); }

ImGui_ImplVulkan_PipelineInfo pipeline_info(VkFormat format) {
    pipeline_format = format;
    ImGui_ImplVulkan_PipelineInfo p{};
    p.MSAASamples = VK_SAMPLE_COUNT_1_BIT;
    p.PipelineRenderingCreateInfo = {VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
    p.PipelineRenderingCreateInfo.colorAttachmentCount = 1;
    p.PipelineRenderingCreateInfo.pColorAttachmentFormats = &pipeline_format;
    return p;
}

bool start(VkFormat format) {
    if (ready) {
        if (format != made_for) {   // (a swapchain of another format)
            std::lock_guard qk(dev.queue_mu);
            vkDeviceWaitIdle(dev.device);
            const ImGui_ImplVulkan_PipelineInfo p = pipeline_info(format);
            ImGui_ImplVulkan_CreateMainPipeline(&p);
            made_for = format;
        }
        return true;
    }
    if (failed) return false;
    failed = true;
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr, io.LogFilename = nullptr;   // (no files)
    io.BackendPlatformName = "ounce";
    io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
    ImGui::StyleColorsDark();
    ImGuiStyle& st = ImGui::GetStyle();
    st.WindowRounding = 0, st.Colors[ImGuiCol_WindowBg].w = 0.86f;
    base_style = st;
    if (!ImGui_ImplVulkan_LoadFunctions(VK_API_VERSION_1_3, load)) {
        logf("dlist view: the panel's Vulkan functions did not load: no panel");
        return false;
    }
    ImGui_ImplVulkan_InitInfo ii{};
    ii.ApiVersion = VK_API_VERSION_1_3;
    ii.Instance = dev.instance, ii.PhysicalDevice = dev.physical, ii.Device = dev.device;
    ii.QueueFamily = dev.queue_family, ii.Queue = dev.queue;
    ii.DescriptorPoolSize = 8;
    ii.MinImageCount = 2, ii.ImageCount = 3;   // (present_run's three frames)
    ii.UseDynamicRendering = true;
    ii.PipelineInfoMain = pipeline_info(format);
    if (!ImGui_ImplVulkan_Init(&ii)) {
        logf("dlist view: the panel's Vulkan backend did not start: no panel");
        return false;
    }
    made_for = format;
    ready = true, failed = false;
    logf("overlay: Dear ImGui %s is drawn over the presents", ImGui::GetVersion());
    return true;
}

VkImageView view_of(VkImage image, VkFormat format) {
    auto it = views.find(image);
    if (it != views.end()) return it->second;
    VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vi.image = image, vi.viewType = VK_IMAGE_VIEW_TYPE_2D, vi.format = format;
    vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    VkImageView v = VK_NULL_HANDLE;
    if (vkCreateImageView(dev.device, &vi, nullptr, &v) != VK_SUCCESS) return VK_NULL_HANDLE;
    views.emplace(image, v);
    return v;
}

void barrier(VkCommandBuffer cb, VkImage image, bool to_attachment) {
    VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
    const VkPipelineStageFlags2 xfer = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, out = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
    const VkAccessFlags2 xw = VK_ACCESS_2_TRANSFER_WRITE_BIT | VK_ACCESS_2_TRANSFER_READ_BIT,
                         cw = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT;
    b.srcStageMask = to_attachment ? xfer : out, b.srcAccessMask = to_attachment ? xw : cw;
    b.dstStageMask = to_attachment ? out : xfer, b.dstAccessMask = to_attachment ? cw : xw;
    b.oldLayout = to_attachment ? VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    b.newLayout = to_attachment ? VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = image;
    b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    VkDependencyInfo d{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    d.imageMemoryBarrierCount = 1;
    d.pImageMemoryBarriers = &b;
    vkCmdPipelineBarrier2(cb, &d);
}

// ---- the view's GPU side (dlist_view_*.comp): an RGBA8 image of the screen's size that the view's region is drawn into, an
// atlas of thumbnails, and per present slot the readout (the image's least and greatest value, the pixels the diff's
// command changed and their box, the pixel under the pointer). Made at the first frame held; the work is recorded into
// the present's command buffer before the panel is drawn, reading the textures in their GENERAL layout
constexpr uint32_t kCellW = 160, kCellH = 96, kCols = 12, kRows = 12, kCells = kCols * kRows;
constexpr VkExtent2D kAtlas{kCols * kCellW, kRows * kCellH};
struct Readout {
    uint32_t lo, hi, changed, pad;
    int32_t box[4];
    float val[4], bval[4];
};
static_assert(sizeof(Readout) == 64, "dlist_view.glsl's Out");
struct Push {   // (dlist_view.glsl's P)
    int32_t rect[4];
    float map[4];
    int32_t size[2], pick[2];
    float lo, hi, mul, pad;
    uint32_t flags;
};
enum : uint32_t { F_CHAN = 15, F_GREY = 16, F_DIFF = 32, F_BEFORE = 64, F_STATS = 128, F_SRGB = 256, F_NOIMAGE = 512, F_PICK = 1024 };
/// One dispatch: an image's level and layer (or its before copy) into a region of the main image or of the atlas
struct Job {
    int kind = 0;   // (the pipeline: 0 floats, 1 unsigned, 2 signed)
    VkImageView src = VK_NULL_HANDLE, before = VK_NULL_HANDLE;
    bool atlas = false;
    Push p{};
};

struct Vis {
    bool tried = false, ok = false;
    VkSampler sampler = VK_NULL_HANDLE;
    VkDescriptorSetLayout dsl = VK_NULL_HANDLE;
    VkPipelineLayout layout = VK_NULL_HANDLE;
    VkPipeline pipe[3]{};
    VkDescriptorPool pools[3]{};
    struct Target {
        VkImage image = VK_NULL_HANDLE;
        Mem* mem = nullptr;
        VkImageView view = VK_NULL_HANDLE;
        VkDescriptorSet tex = VK_NULL_HANDLE;   // (the panel's texture)
        VkExtent2D ext{};
        bool fresh = false;   // (its layout not GENERAL yet)
    } main, atlas;
    VkBuffer out = VK_NULL_HANDLE;
    Mem* out_mem = nullptr;
    uint8_t* out_map = nullptr;
} vis;
// (the device functions the view needs beyond the renderer's tables)
#define VIS_FNS(X)                                                                                                     \
    X(vkCreateShaderModule) X(vkDestroyShaderModule) X(vkCreateComputePipelines) X(vkResetDescriptorPool)               \
    X(vkCmdUpdateBuffer) X(vkCmdBindPipeline) X(vkCmdDispatch)
#define VIS_DECLARE(f) PFN_##f f = nullptr;
VIS_FNS(VIS_DECLARE)
#undef VIS_DECLARE

VkPipeline make_pipe(const uint32_t* code, size_t bytes) {
    VkShaderModuleCreateInfo mi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    mi.codeSize = bytes, mi.pCode = code;
    VkShaderModule mod = VK_NULL_HANDLE;
    if (vkCreateShaderModule(dev.device, &mi, nullptr, &mod) != VK_SUCCESS) return VK_NULL_HANDLE;
    VkComputePipelineCreateInfo ci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    ci.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
    ci.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT, ci.stage.module = mod, ci.stage.pName = "main";
    ci.layout = vis.layout;
    VkPipeline p = VK_NULL_HANDLE;
    if (vkCreateComputePipelines(dev.device, VK_NULL_HANDLE, 1, &ci, nullptr, &p) != VK_SUCCESS) p = VK_NULL_HANDLE;
    vkDestroyShaderModule(dev.device, mod, nullptr);
    return p;
}
bool make_target(Vis::Target& t, VkExtent2D ext) {
    VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ci.imageType = VK_IMAGE_TYPE_2D, ci.format = VK_FORMAT_R8G8B8A8_UNORM, ci.extent = {ext.width, ext.height, 1};
    ci.mipLevels = ci.arrayLayers = 1, ci.samples = VK_SAMPLE_COUNT_1_BIT, ci.tiling = VK_IMAGE_TILING_OPTIMAL;
    ci.usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;   // (cleared at first)
    if (!mem_image(ci, t.image, t.mem)) return t.image = VK_NULL_HANDLE, false;
    VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vi.image = t.image, vi.viewType = VK_IMAGE_VIEW_TYPE_2D, vi.format = ci.format;
    vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    if (vkCreateImageView(dev.device, &vi, nullptr, &t.view) != VK_SUCCESS) return false;
    t.tex = ImGui_ImplVulkan_AddTexture(t.view, VK_IMAGE_LAYOUT_GENERAL);
    t.ext = ext, t.fresh = true;
    return t.tex != VK_NULL_HANDLE;
}
void drop_target(Vis::Target& t) {
    if (t.tex) ImGui_ImplVulkan_RemoveTexture(t.tex);
    if (t.view) vkDestroyImageView(dev.device, t.view, nullptr);
    if (t.image) mem_image_free(t.image, t.mem);
    t = Vis::Target{};
}
bool vis_start(VkExtent2D ext) {
    if (vis.ok && (vis.main.ext.width != ext.width || vis.main.ext.height != ext.height)) {   // (a resize, or opened again: the device idle)
        {
            std::lock_guard qk(dev.queue_mu);
            sync_send_handed();
            vkDeviceWaitIdle(dev.device);
        }
        drop_target(vis.main);
        if (!make_target(vis.main, ext)) return vis.ok = false;
    }
    if (vis.ok && !vis.atlas.image && !make_target(vis.atlas, kAtlas)) return vis.ok = false;   // (opened again)
    if (vis.tried) return vis.ok;
    vis.tried = true;
#define VIS_LOAD(f) f = (PFN_##f)vkGetDeviceProcAddr(dev.device, #f);
    VIS_FNS(VIS_LOAD)
#undef VIS_LOAD
    if (!vkCreateShaderModule || !vkDestroyShaderModule || !vkCreateComputePipelines || !vkResetDescriptorPool || !vkCmdUpdateBuffer ||
        !vkCmdBindPipeline || !vkCmdDispatch) {
        logf("dlist view: the view's device functions were not found: no view");
        return false;
    }
    VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};   // (texelFetch: nearest, no filtering)
    si.magFilter = si.minFilter = VK_FILTER_NEAREST, si.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    VkDescriptorSetLayoutBinding b[4]{};
    for (uint32_t i = 0; i < 4; i++)
        b[i].binding = i, b[i].descriptorCount = 1, b[i].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT,
        b[i].descriptorType = i < 2 ? VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER : i == 2 ? VK_DESCRIPTOR_TYPE_STORAGE_IMAGE : VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    VkDescriptorSetLayoutCreateInfo li{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    li.bindingCount = 4, li.pBindings = b;
    const VkPushConstantRange pr{VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(Push)};
    VkPipelineLayoutCreateInfo pi{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pi.setLayoutCount = 1, pi.pSetLayouts = &vis.dsl, pi.pushConstantRangeCount = 1, pi.pPushConstantRanges = &pr;
    if (vkCreateSampler(dev.device, &si, nullptr, &vis.sampler) != VK_SUCCESS || vkCreateDescriptorSetLayout(dev.device, &li, nullptr, &vis.dsl) != VK_SUCCESS ||
        vkCreatePipelineLayout(dev.device, &pi, nullptr, &vis.layout) != VK_SUCCESS) {
        logf("dlist view: the view's layouts were not made: no view");
        return false;
    }
    vis.pipe[0] = make_pipe(dlist_view_f_spv, sizeof dlist_view_f_spv);
    vis.pipe[1] = make_pipe(dlist_view_u_spv, sizeof dlist_view_u_spv);
    vis.pipe[2] = make_pipe(dlist_view_i_spv, sizeof dlist_view_i_spv);
    const VkDescriptorPoolSize sizes[3] = {{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 2 * (kCells + 8)}, {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, kCells + 8},
                                           {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, kCells + 8}};
    VkDescriptorPoolCreateInfo dp{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    dp.maxSets = kCells + 8, dp.poolSizeCount = 3, dp.pPoolSizes = sizes;
    for (VkDescriptorPool& p : vis.pools)
        if (vkCreateDescriptorPool(dev.device, &dp, nullptr, &p) != VK_SUCCESS) p = VK_NULL_HANDLE;
    void* map = nullptr;
    if (!vis.pipe[0] || !vis.pipe[1] || !vis.pipe[2] || !vis.pools[0] || !vis.pools[1] || !vis.pools[2] ||
        !mem_buffer(3 * sizeof(Readout), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, true, vis.out, vis.out_mem, &map) || !map ||
        !make_target(vis.main, ext) || !make_target(vis.atlas, kAtlas)) {
        logf("dlist view: the view's pipelines, images or readback were not made: no view");
        return false;
    }
    vis.out_map = (uint8_t*)map;
    std::memset(vis.out_map, 0, 3 * sizeof(Readout));
    mem_flush(vis.out_mem);
    vis.ok = true;
    return true;
}
/// The slot's readout, as its last present left it (that present's fence has passed: present_run waited for it)
Readout vis_readout(uint32_t slot) {
    Readout r{};
    if (!vis.ok) return r;
    mem_invalidate(vis.out_mem);
    std::memcpy(&r, vis.out_map + slot * sizeof(Readout), sizeof r);
    return r;
}
void mem_barrier(VkCommandBuffer cb, VkPipelineStageFlags2 ss, VkAccessFlags2 sa, VkPipelineStageFlags2 ds, VkAccessFlags2 da) {
    VkMemoryBarrier2 mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
    mb.srcStageMask = ss, mb.srcAccessMask = sa, mb.dstStageMask = ds, mb.dstAccessMask = da;
    VkDependencyInfo d{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    d.memoryBarrierCount = 1;
    d.pMemoryBarriers = &mb;
    vkCmdPipelineBarrier2(cb, &d);
}
void vis_record(VkCommandBuffer cb, uint32_t slot, const std::vector<Job>& jobs) {
    vkResetDescriptorPool(dev.device, vis.pools[slot], 0);
    for (Vis::Target* t : {&vis.main, &vis.atlas}) {
        if (!t->fresh) continue;
        VkImageMemoryBarrier2 ib{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
        ib.srcStageMask = VK_PIPELINE_STAGE_2_NONE, ib.dstStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_TRANSFER_BIT;
        ib.dstAccessMask = VK_ACCESS_2_SHADER_WRITE_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT;
        ib.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, ib.newLayout = VK_IMAGE_LAYOUT_GENERAL;
        ib.srcQueueFamilyIndex = ib.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        ib.image = t->image, ib.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        VkDependencyInfo d{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        d.imageMemoryBarrierCount = 1, d.pImageMemoryBarriers = &ib;
        vkCmdPipelineBarrier2(cb, &d);
        const VkClearColorValue black{{0.1f, 0.1f, 0.1f, 1.0f}};
        const VkImageSubresourceRange r{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        vkCmdClearColorImage(cb, t->image, VK_IMAGE_LAYOUT_GENERAL, &black, 1, &r);
        t->fresh = false;
    }
    // (the frame's writes, the copies' and the last present's reads of these images before; then the readout's start)
    mem_barrier(cb, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_TRANSFER_BIT,
                VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT);
    const Readout init{0xffffffffu, 0, 0, 0, {0x7fffffff, 0x7fffffff, -1, -1}, {}, {}};
    vkCmdUpdateBuffer(cb, vis.out, slot * sizeof(Readout), sizeof init, &init);
    mem_barrier(cb, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT);
    int bound = -1;
    for (const Job& j : jobs) {
        if (!j.src || j.p.rect[2] <= 0 || j.p.rect[3] <= 0) continue;
        VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        ai.descriptorPool = vis.pools[slot], ai.descriptorSetCount = 1, ai.pSetLayouts = &vis.dsl;
        VkDescriptorSet set = VK_NULL_HANDLE;
        if (vkAllocateDescriptorSets(dev.device, &ai, &set) != VK_SUCCESS) break;
        const VkDescriptorImageInfo src{vis.sampler, j.src, VK_IMAGE_LAYOUT_GENERAL}, before{vis.sampler, j.before ? j.before : j.src, VK_IMAGE_LAYOUT_GENERAL},
            dst{VK_NULL_HANDLE, (j.atlas ? vis.atlas : vis.main).view, VK_IMAGE_LAYOUT_GENERAL};
        const VkDescriptorBufferInfo out{vis.out, slot * sizeof(Readout), sizeof(Readout)};
        VkWriteDescriptorSet w[4]{};
        for (uint32_t i = 0; i < 4; i++)
            w[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, w[i].dstSet = set, w[i].dstBinding = i, w[i].descriptorCount = 1,
            w[i].descriptorType = i < 2 ? VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER : i == 2 ? VK_DESCRIPTOR_TYPE_STORAGE_IMAGE : VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        w[0].pImageInfo = &src, w[1].pImageInfo = &before, w[2].pImageInfo = &dst, w[3].pBufferInfo = &out;
        vkUpdateDescriptorSets(dev.device, 4, w, 0, nullptr);
        if (bound >= 0)   // (every job writes the readout, and an image another one writes)
            mem_barrier(cb, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_WRITE_BIT, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                        VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT);
        if (j.kind != bound) vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, vis.pipe[j.kind]), bound = j.kind;
        vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_COMPUTE, vis.layout, 0, 1, &set, 0, nullptr);
        vkCmdPushConstants(cb, vis.layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(Push), &j.p);
        vkCmdDispatch(cb, ((uint32_t)j.p.rect[2] + 7) / 8, ((uint32_t)j.p.rect[3] + 7) / 8, 1);
    }
    mem_barrier(cb, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_HOST_BIT,
                VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_HOST_READ_BIT);
}

// ---- formats, for the view's scaling
/// 0: read as floats (float, unorm, snorm, sRGB, depth), 1: unsigned integers, 2: signed
int format_kind(uint32_t f) {
    const char* s = format_name((VkFormat)f);
    return std::strstr(s, "_UINT") ? 1 : std::strstr(s, "_SINT") ? 2 : 0;
}
/// Its values are linear light to encode as sRGB for the screen: sRGB formats (read decoded) and float ones
bool format_linear(uint32_t f) {
    const char* s = format_name((VkFormat)f);
    return std::strstr(s, "_SRGB") || std::strstr(s, "FLOAT");
}
/// Its only channel is red (shown as grey)
bool format_single(uint32_t f) {
    const std::string s = format_name((VkFormat)f);
    return !s.compare(0, 4, "BC4_") || (s[0] == 'R' && s.find_first_of("GBA") > s.find('_'));
}
std::string format_short(uint32_t f) { return format_name((VkFormat)f); }

// ---- the panel
/// How the view scales an image: lo..hi to black..white after times 2^ev, the channels, sRGB encoding, a depth target's
/// stencil; its zoom (0: fit) and the texel at the region's corner
struct Show {
    float ev = 0, lo = 0, hi = 1;
    uint32_t chan = 7;   // (r 1, g 2, b 4, a 8)
    int srgb = -1;       // (-1: by the format)
    bool stencil = false;
    bool fit_range = false;   // (lo..hi from the image's own values, once they are read back)
    float zoom = 0, ox = 0, oy = 0;
    float cx = -1, cy = -1;   // (debug.dlist_show's zoom@x:y: centred on that texel once the region's size is known)
};
/// debug.dlist_show: <lo>:<hi>, auto, ev<n>, channels (r g b a), stencil, linear, srgb, zoom<n>@<x>:<y>
Show parse_show(const char* v, Show s) {
    if (!v) return s;
    std::string all = v;
    for (size_t at = 0; at <= all.size();) {
        size_t end = all.find(',', at);
        if (end == std::string::npos) end = all.size();
        const std::string w = all.substr(at, end - at);
        at = end + 1;
        float a = 0, b = 0;
        if (w.empty()) continue;
        if (w == "stencil") s.stencil = true;
        else if (w == "auto") s.fit_range = true;
        else if (w == "linear") s.srgb = 0;
        else if (w == "srgb") s.srgb = 1;
        else if (!w.compare(0, 2, "ev")) s.ev = std::strtof(w.c_str() + 2, nullptr);
        else if (!w.compare(0, 4, "zoom")) std::sscanf(w.c_str() + 4, "%f@%f:%f", &s.zoom, &s.cx, &s.cy);
        else if (w.find(':') != std::string::npos && std::sscanf(w.c_str(), "%f:%f", &a, &b) == 2) s.lo = a, s.hi = b;
        else if (w.find_first_not_of("rgba") == std::string::npos) {
            s.chan = 0;
            for (const char c : w) s.chan |= c == 'r' ? 1 : c == 'g' ? 2 : c == 'b' ? 4 : 8;
        } else logf("dlist view: debug.dlist_show: '%s' is not a range, auto, ev<n>, channels, stencil, linear, srgb or zoom<n>@<x>:<y>", w.c_str());
    }
    return s;
}

struct Panel {
    std::shared_ptr<const DlModel> m;
    int32_t sel = -1;        // (the selected node)
    bool reveal = false;     // (its ancestors opened and the tree scrolled to it, this frame)
    bool hl_sel = true;      // (the selected draw highlighted)
    bool writers_only = false;   // (the tree: only the commands that write the view's image)
    char filter[128] = "";
    DlCtl seen;              // (the viewer's control as the panel last left it or found it)
    // (the view)
    std::unordered_map<int32_t, Show> shows;   // (by image)
    Show base;                                 // (debug.dlist_show's: of the first image the view shows)
    bool base_used = false;
    std::unordered_map<int32_t, uint32_t> cell_of;   // (the thumbnails this present: image -> atlas cell)
    std::vector<int32_t> cell_img;
    struct Slot {   // (what a present slot's readout is of)
        int32_t img = -1;
        int64_t at = -1;
        bool diff = false, pick = false;
        int px = -1, py = -1;
    } slots[3];
    Readout last{};            // (the readout of the view's image, the newest)
    bool have_stats = false, have_diff = false, have_pick = false;
    int last_px = -1, last_py = -1;
    int32_t logged_img = -1;   // (the diff and the pixel logged once each)
    int64_t logged_at = -2;
    uint32_t settling = UINT32_MAX;   // (the last present's changed pixels: logged once two agree)
    uint32_t logged_pick = 0, handled_pick = 0;
    int hover_x = -1, hover_y = -1;
    struct Area {
        float x = 0, y = 0, w = 0, h = 0;
    } area;   // (the view's region on the screen this present)
    std::vector<Job> jobs;

    bool muted(const DlCtl& c, int64_t a, int64_t b) const {
        for (const auto& [x, y] : c.mute)
            if (x <= a && b <= y) return true;
        return false;
    }
    int64_t next_draw(int64_t from, int dir) const {
        for (int64_t k = from + dir; k >= 0 && k < (int64_t)m->action_node.size(); k += dir)
            if (m->nodes[m->action_node[k]].draw) return k;
        return from;
    }
    void select(int32_t i, DlCtl& c, bool& changed) {
        sel = i;
        const DlNode& d = m->nodes[i];
        const int64_t num = d.kind == DlNode::Action ? d.num : -1;
        if (num != c.sel) c.sel = num, changed = true;
        if (!hl_sel) return;
        const int64_t want = d.kind == DlNode::Action && d.draw ? d.num : -1;
        if (want != c.hl) c.hl = want, changed = true;
    }
    void step_to(int64_t k, DlCtl& c, bool& changed) {
        if (k == c.step) return;
        c.step = k, changed = true;
        if (k >= 0 && k < (int64_t)m->action_node.size()) select(m->action_node[k], c, changed), reveal = true;
    }
    // (a row dimmed: muted, or past the step)
    bool dim(const DlNode& d, const DlCtl& c) const {
        if (d.first < 0) return false;
        if (c.step >= 0 && d.first > c.step) return true;
        return (d.draws || d.dispatches) && muted(c, d.first, d.last);
    }
    /// a row: open (its children follow)
    bool row(int32_t i, const DlCtl& c, DlCtl& out, bool& changed, bool leaf_only) {
        const DlNode& d = m->nodes[i];
        const bool leaf = leaf_only || d.end <= i + 1;
        ImGuiTreeNodeFlags f = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_OpenOnDoubleClick | ImGuiTreeNodeFlags_SpanAvailWidth;
        if (leaf) f |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;
        if (sel == i) f |= ImGuiTreeNodeFlags_Selected;
        const bool dimmed = dim(d, c);
        if (dimmed) ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        else if (d.kind == DlNode::Action && d.num == c.hl) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.35f, 1.0f, 1.0f));
        else ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_Text));
        const bool open = ImGui::TreeNodeEx((void*)(intptr_t)i, f, "%s", d.text.c_str());   // (the builder's row: #n, counts, range)
        ImGui::PopStyleColor();
        if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) select(i, out, changed);
        if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0) && d.kind == DlNode::Action) step_to(d.num, out, changed);
        if (sel == i && reveal) ImGui::SetScrollHereY(0.35f);
        return open && !leaf;
    }
    bool is_ancestor_of_sel(int32_t i) const {
        for (int32_t k = sel; k >= 0; k = m->nodes[k].parent)
            if (k == i) return true;
        return false;
    }
    void tree(const DlCtl& c, DlCtl& out, bool& changed) {
        const int32_t n = (int32_t)m->nodes.size();
        std::vector<int32_t> ends;
        for (int32_t i = 0; i < n;) {
            while (!ends.empty() && i >= ends.back()) ImGui::TreePop(), ends.pop_back();
            const DlNode& d = m->nodes[i];
            const bool leaf = d.end <= i + 1;
            if (d.kind == DlNode::Packet && d.first < 0) {   // (a packet with no command that does work: not shown)
                i = d.end;
                continue;
            }
            if (!leaf && reveal && sel >= 0 && is_ancestor_of_sel(i) && i != sel) ImGui::SetNextItemOpen(true);
            if (row(i, c, out, changed, false)) ends.push_back(d.end), i++;
            else i = leaf ? i + 1 : d.end;
        }
        while (!ends.empty()) ImGui::TreePop(), ends.pop_back();
    }
    void flat(const DlCtl& c, DlCtl& out, bool& changed, const std::vector<int32_t>& hits, const char* what) {
        ImGui::TextDisabled("%zu commands %s", hits.size(), what);
        ImGuiListClipper clip;
        clip.Begin((int)hits.size());
        if (reveal)
            for (size_t k = 0; k < hits.size(); k++)
                if (hits[k] == sel) clip.IncludeItemByIndex((int)k);
        while (clip.Step())
            for (int k = clip.DisplayStart; k < clip.DisplayEnd; k++) row(hits[k], c, out, changed, true);
    }

    // ---- the view's images
    Show& show_of(int32_t img) {
        auto it = shows.find(img);
        if (it != shows.end()) return it->second;
        Show s;
        if (!base_used && img == dlview_view_of(*m, dlview_ctl())) s = base, base_used = true;
        const DlImage& d = m->images[img];
        if (!(d.depth || d.stencil) && format_kind(d.format) && s.lo == 0 && s.hi == 1) s.hi = 255;   // (integers: 0..255 at first)
        if (s.chan == 7 && format_single(d.format)) s.chan = 1;
        return shows.emplace(img, s).first->second;
    }
    VkImageView src_view(const DlImage& d, bool stencil) const {
        if (!d.shown || !d.im) return VK_NULL_HANDLE;
        VkImageAspectFlags a = VK_IMAGE_ASPECT_COLOR_BIT;
        if (d.depth || d.stencil) a = (stencil && d.stencil) || !d.depth ? VK_IMAGE_ASPECT_STENCIL_BIT : VK_IMAGE_ASPECT_DEPTH_BIT;
        VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        vi.image = d.im->image, vi.viewType = VK_IMAGE_VIEW_TYPE_2D, vi.format = (VkFormat)d.format;
        vi.components = image_swizzle(d.im, {});   // (a prepared asset's channels as the game's texture has them)
        vi.subresourceRange = {a, d.level, 1, d.layer, 1};
        return image_pool_view(d.im, vi, VK_IMAGE_USAGE_SAMPLED_BIT);
    }
    /// A job's pipeline, flags and scaling for an image as its Show says
    Job job_of(int32_t img) {
        const DlImage& d = m->images[img];
        const Show& s = show_of(img);
        Job j;
        const bool stencil = (d.depth || d.stencil) && ((s.stencil && d.stencil) || !d.depth);
        j.src = src_view(d, stencil);
        j.p.size[0] = (int32_t)d.w, j.p.size[1] = (int32_t)d.h;
        j.p.pick[0] = j.p.pick[1] = -1;
        j.p.lo = s.lo, j.p.hi = s.hi, j.p.mul = std::exp2(s.ev);
        if (d.depth || d.stencil) {
            j.kind = stencil ? 1 : 0;
            j.p.flags = F_GREY;
            j.p.mul = 1;
            if (stencil) j.p.lo = 0, j.p.hi = 255;
        } else {
            j.kind = format_kind(d.format);
            j.p.flags = (s.chan & F_CHAN) ? (s.chan & F_CHAN) : 7;
            if (s.srgb == 1 || (s.srgb < 0 && j.kind == 0 && format_linear(d.format))) j.p.flags |= F_SRGB;
        }
        return j;
    }
    /// A thumbnail's rectangle in the atlas (the image's shape in its cell)
    void cell_rect(int32_t img, uint32_t cell, float r[4]) const {
        const DlImage& d = m->images[img];
        float w = (float)kCellW, h = kCellW * (float)d.h / std::max(1u, d.w);
        if (h > kCellH) h = (float)kCellH, w = kCellH * (float)d.w / std::max(1u, d.h);
        r[0] = (float)(cell % kCols * kCellW), r[1] = (float)(cell / kCols * kCellH), r[2] = std::max(1.0f, std::floor(w)), r[3] = std::max(1.0f, std::floor(h));
    }
    /// An image's thumbnail, height h on the screen (its cell's, when it has one this present); true: clicked
    bool thumb(int32_t img, float h, const char* id) {
        auto it = cell_of.find(img);
        const DlImage& d = m->images[img];
        float r[4] = {0, 0, kCellW, kCellH};
        if (it != cell_of.end()) cell_rect(img, it->second, r);
        const float w = h * r[2] / r[3];
        bool clicked;
        if (it == cell_of.end() || !d.shown || !vis.ok) {
            clicked = ImGui::Button(id, ImVec2(w, h));
        } else {
            const ImVec2 aw((float)(kCols * kCellW), (float)(kRows * kCellH));
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(1, 1));
            clicked = ImGui::ImageButton(id, ImTextureRef((ImTextureID)(uint64_t)vis.atlas.tex), ImVec2(w, h), ImVec2(r[0] / aw.x, r[1] / aw.y),
                                         ImVec2((r[0] + r[2]) / aw.x, (r[1] + r[3]) / aw.y));
            ImGui::PopStyleVar();
        }
        ImGui::SetItemTooltip("%s\n%ux%u %s, level %u, layer %u%s", d.name.c_str(), d.w, d.h, format_short(d.format).c_str(), d.level, d.layer,
                              d.shown ? "" : "\n(multisampled or 3D: the view does not show it)");
        return clicked;
    }
    void pin(int32_t img, DlCtl& out, bool& changed) {
        if (out.pin != img) out.pin = img, changed = true;
        if (img >= 0 && out.follow) out.follow = false, changed = true;
    }

    /// The selected command's images: what it writes (pinned on a click) and what its stages read
    void images_of(const DlNode& d, DlCtl& out, bool& changed) {
        const float h = ImGui::GetTextLineHeight() * 2.4f;
        auto line = [&](int32_t img, const char* label, int k) {
            char id[32];
            std::snprintf(id, sizeof id, "##%s%d", label, k);
            if (thumb(img, h, id)) pin(img, out, changed);
            ImGui::SameLine();
            ImGui::BeginGroup();
            ImGui::Text("%s %s", label, m->images[img].name.c_str());
            ImGui::TextDisabled("%ux%u %s%s", m->images[img].w, m->images[img].h, format_short(m->images[img].format).c_str(),
                                out.pin == img ? "  (pinned)" : "");
            ImGui::EndGroup();
        };
        for (size_t k = 0; k < d.writes.size(); k++) line(d.writes[k], "writes", (int)k);
        for (size_t k = 0; k < d.reads.size(); k++) line(d.reads[k].img, ("reads " + d.reads[k].slot).c_str(), (int)k);
    }

    /// The view: the pinned (or followed) image as it is at the step, its scaling, the diff, the pixel under the pointer
    /// and the pixel history; the targets' thumbnails along its foot
    void view(VkExtent2D ext, float x0, const DlCtl& c, DlCtl& out, bool& changed, const DlReport& rep) {
        const int32_t v = dlview_view_of(*m, c);
        const float scale = ImGui::GetStyle().FontScaleMain;
        ImGui::SetNextWindowPos(ImVec2(x0, 0), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2((float)ext.width - x0, (float)ext.height), ImGuiCond_Always);
        ImGui::Begin("view", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBackground |
                                      ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoScrollWithMouse);
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImGui::GetStyleColorVec4(ImGuiCol_WindowBg));
        ImGui::BeginChild("controls", ImVec2(0, 0), ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding);
        ImGui::SetNextItemWidth(std::min(520.0f * scale, ImGui::GetContentRegionAvail().x * 0.6f));
        if (ImGui::BeginCombo("##target", v >= 0 ? m->images[v].name.c_str() : "the view shows nothing: pin a target, or follow")) {
            if (ImGui::Selectable("(none)", c.pin < 0)) pin(-1, out, changed);
            for (const int32_t i : m->targets) {
                ImGui::PushID(i);
                if (ImGui::Selectable(m->images[i].name.c_str(), c.pin == i)) pin(i, out, changed);
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        bool follow = c.follow;
        if (ImGui::Checkbox("follow", &follow)) {
            out.follow = follow, changed = true;
            if (follow) out.pin = -1;
        }
        ImGui::SetItemTooltip("show what the selected command (else the step's) writes");
        ImGui::SameLine();
        int diff = c.diff;
        ImGui::RadioButton("after", &diff, 0);
        ImGui::SameLine();
        ImGui::RadioButton("before", &diff, 2);
        ImGui::SameLine();
        ImGui::RadioButton("diff", &diff, 1);
        ImGui::SetItemTooltip("the pixels the step's command changed, tinted (the whole frame: the image's last writer)");
        if (diff != c.diff) out.diff = diff, changed = true;
        if (v >= 0) {
            const DlImage& d = m->images[v];
            Show& s = show_of(v);
            if (d.depth || d.stencil) {
                if (d.stencil && d.depth) {
                    ImGui::SameLine();
                    ImGui::Checkbox("stencil", &s.stencil);
                }
            } else {
                for (int k = 0; k < 4; k++) {
                    ImGui::SameLine();
                    bool on = s.chan >> k & 1;
                    const char* names[4] = {"R", "G", "B", "A"};
                    if (ImGui::Checkbox(names[k], &on)) s.chan = (s.chan & ~(1u << k)) | (on ? 1u << k : 0);
                }
                ImGui::SameLine();
                bool enc = s.srgb == 1 || (s.srgb < 0 && format_kind(d.format) == 0 && format_linear(d.format));
                if (ImGui::Checkbox("sRGB", &enc)) s.srgb = enc ? 1 : 0;
                ImGui::SetItemTooltip("encode the values as sRGB for the screen (linear light: float and sRGB formats)");
                ImGui::SetNextItemWidth(160 * scale);
                ImGui::SliderFloat("exposure", &s.ev, -12.0f, 12.0f, "%+.1f EV");
                ImGui::SameLine();
            }
            if (!(d.stencil && s.stencil) || d.depth) {
                if (d.depth || d.stencil) ImGui::SetNextItemWidth(260 * scale);
                else ImGui::SetNextItemWidth(220 * scale);
                const float speed = std::max(1e-5f, std::fabs(s.hi - s.lo) * 0.002f);
                ImGui::DragFloatRange2("range", &s.lo, &s.hi, speed, 0, 0, d.depth ? "%.5f" : "%.3f", d.depth ? "%.5f" : "%.3f");
                ImGui::SameLine();
                if (ImGui::Button("auto")) s.fit_range = true;
                ImGui::SetItemTooltip("the range of the image's values (the chosen channels)");
                ImGui::SameLine();
            }
            if (ImGui::Button("fit")) s.zoom = 0;
            ImGui::SameLine();
            if (s.zoom > 0) ImGui::TextDisabled("%d%%", (int)std::lround(s.zoom * 100));
            else ImGui::TextDisabled("fitted");
            // (what it shows)
            ImGui::TextUnformatted(d.name.c_str());
            ImGui::TextDisabled("%ux%u %s%s, as it is %s%s", d.w, d.h, format_short(d.format).c_str(),
                                d.level || d.layer ? (" level " + std::to_string(d.level) + " layer " + std::to_string(d.layer)).c_str() : "",
                                c.step >= 0 ? ("after #" + std::to_string(c.step)).c_str() : "after the whole frame",
                                c.diff == 2 ? " (before: as it was before the diff's command)" : "");
            const int64_t at = dlview_diff_at(*m, c);
            const bool before_ok = rep.before_img == v && rep.before_at == at && rep.before;
            if (c.diff) {
                if (at < 0) ImGui::TextDisabled("no command up to the step writes it: no diff");
                else if (!before_ok) ImGui::TextDisabled("copying it as it was before #%lld...", (long long)at);
                else if (c.diff == 1 && have_diff && last.changed) {
                    ImGui::Text("#%lld changed %u pixels, in %d,%d-%d,%d", (long long)at, last.changed, last.box[0], last.box[1], last.box[2], last.box[3]);
                    ImGui::SameLine();
                    if (ImGui::SmallButton("zoom to them")) {
                        const float bw = (float)(last.box[2] - last.box[0] + 1), bh = (float)(last.box[3] - last.box[1] + 1);
                        s.zoom = std::max(0.05f, std::min(area.w / (bw * 1.3f + 8), area.h / (bh * 1.3f + 8)));
                        s.ox = last.box[0] + bw / 2 - area.w / 2 / s.zoom, s.oy = last.box[1] + bh / 2 - area.h / 2 / s.zoom;
                    }
                } else if (c.diff == 1 && have_diff) ImGui::Text("#%lld changed no pixel of it", (long long)at);
            }
            if (have_pick && last_px >= 0) {
                if (d.depth && !s.stencil) ImGui::Text("pixel %d,%d: %.6f%s", last_px, last_py, last.val[0], before_ok ? (", before " + std::to_string(last.bval[0])).c_str() : "");
                else
                    ImGui::Text("pixel %d,%d: %g %g %g %g%s", last_px, last_py, last.val[0], last.val[1], last.val[2], last.val[3],
                                before_ok ? ("  before " + std::to_string(last.bval[0]) + " " + std::to_string(last.bval[1]) + " " + std::to_string(last.bval[2]) + " " +
                                             std::to_string(last.bval[3])).c_str() : "");
            } else {
                ImGui::TextDisabled("click a pixel: the last command up to the step that changed it");
            }
            if (rep.pick && rep.pick == c.pick && rep.pick_img == v) {
                if (!rep.done) ImGui::Text("pixel %d,%d: looking... %zu of %zu writers tried", rep.pick_x, rep.pick_y, rep.probed, rep.of);
                else if (rep.found >= 0) {
                    const DlNode& f = m->nodes[rep.found];
                    if (f.kind == DlNode::Action) ImGui::Text("pixel %d,%d: last changed by #%lld", rep.pick_x, rep.pick_y, (long long)f.num);
                    else ImGui::Text("pixel %d,%d: last changed by a list not captured (%s)", rep.pick_x, rep.pick_y, f.text.c_str());
                    ImGui::SameLine();
                    if (ImGui::SmallButton("select")) select(rep.found, out, changed), reveal = true;
                    if (f.kind == DlNode::Action) {
                        ImGui::SameLine();
                        if (ImGui::SmallButton("step to it")) step_to(f.num, out, changed);
                    }
                } else ImGui::Text("pixel %d,%d: no command up to the step changed it", rep.pick_x, rep.pick_y);
            }
        }
        ImGui::EndChild();
        // (the thumbnails along the foot; the region between is the image)
        const float th = 54 * scale, strip = th + ImGui::GetTextLineHeightWithSpacing() + ImGui::GetStyle().ScrollbarSize + 2 * ImGui::GetStyle().WindowPadding.y;
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const ImVec2 avail = ImGui::GetContentRegionAvail();
        const float ah = std::max(32.0f, avail.y - strip - ImGui::GetStyle().ItemSpacing.y);
        ImGui::InvisibleButton("##image", ImVec2(std::max(32.0f, avail.x), ah), ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
        area = {std::floor(p0.x), std::floor(p0.y), std::floor(std::max(32.0f, avail.x)), std::floor(ah)};
        hover_x = hover_y = -1;
        if (v >= 0) {
            const DlImage& d = m->images[v];
            Show& s = show_of(v);
            if (s.cx >= 0 && s.zoom > 0)   // (a zoom about a texel, asked by debug.dlist_show)
                s.ox = s.cx - area.w / 2 / s.zoom, s.oy = s.cy - area.h / 2 / s.zoom, s.cx = s.cy = -1;
            if (s.zoom <= 0) {   // (fit: the whole image, centred)
                const float z = std::min(area.w / d.w, area.h / d.h);
                s.ox = (d.w - area.w / z) / 2, s.oy = (d.h - area.h / z) / 2;
            }
            const float z = s.zoom > 0 ? s.zoom : std::min(area.w / d.w, area.h / d.h);
            ImGuiIO& io = ImGui::GetIO();
            if (ImGui::IsItemHovered()) {
                const float tx = s.ox + (io.MousePos.x - area.x) / z, ty = s.oy + (io.MousePos.y - area.y) / z;
                if (tx >= 0 && ty >= 0 && tx < d.w && ty < d.h) hover_x = (int)tx, hover_y = (int)ty;
                if (io.MouseWheel != 0) {   // (about the pointer)
                    const float nz = std::clamp(z * std::pow(1.25f, io.MouseWheel), 0.02f, 64.0f);
                    s.ox = tx - (io.MousePos.x - area.x) / nz, s.oy = ty - (io.MousePos.y - area.y) / nz, s.zoom = nz;
                }
                if (ImGui::IsMouseReleased(0) && !ImGui::IsMouseDragging(0, 4) && hover_x >= 0)
                    out.px = hover_x, out.py = hover_y, out.pick = c.pick + 1, changed = true;
            }
            for (const ImGuiMouseButton b : {1, 2, 0})
                if (ImGui::IsItemActive() && ImGui::IsMouseDragging(b, 4)) {
                    const ImVec2 dd = io.MouseDelta;
                    if (s.zoom <= 0) s.zoom = z;
                    s.ox -= dd.x / s.zoom, s.oy -= dd.y / s.zoom;
                    break;
                }
            const float zz = s.zoom > 0 ? s.zoom : z;
            const int64_t at = dlview_diff_at(*m, c);
            const bool before_ok = rep.before_img == v && rep.before_at == at && rep.before;
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const ImVec2 a0(area.x, area.y), a1(area.x + area.w, area.y + area.h);
            if (vis.ok && d.shown) {
                const ImVec2 uv0(area.x / vis.main.ext.width, area.y / vis.main.ext.height), uv1(a1.x / vis.main.ext.width, a1.y / vis.main.ext.height);
                dl->AddImage(ImTextureRef((ImTextureID)(uint64_t)vis.main.tex), a0, a1, uv0, uv1);
                Job j = job_of(v);
                // (the present's images have the highlight in them: the copy without it; none yet: nothing drawn or read)
                if (rep.highlighted)
                    j.src = rep.plain_img != v ? VK_NULL_HANDLE : d.stencil && s.stencil && rep.plain_stencil ? rep.plain_stencil : rep.plain;
                j.p.rect[0] = (int32_t)area.x, j.p.rect[1] = (int32_t)area.y, j.p.rect[2] = (int32_t)area.w, j.p.rect[3] = (int32_t)area.h;
                j.p.map[0] = s.ox, j.p.map[1] = s.oy, j.p.map[2] = j.p.map[3] = 1 / zz;
                const int px = hover_x >= 0 ? hover_x : (c.pick && rep.pick_img == v ? c.px : -1), py = hover_x >= 0 ? hover_y : (c.pick && rep.pick_img == v ? c.py : -1);
                j.p.pick[0] = px, j.p.pick[1] = py;
                j.p.flags |= F_PICK;
                if (c.diff && before_ok) {
                    j.before = (d.stencil && s.stencil && rep.before_stencil) ? rep.before_stencil : rep.before;
                    j.p.flags |= c.diff == 2 ? F_BEFORE : F_DIFF;
                }
                Job st = j;   // (the stats of the whole image, 1:1, no image written)
                st.p.rect[0] = st.p.rect[1] = 0, st.p.rect[2] = (int32_t)d.w, st.p.rect[3] = (int32_t)d.h;
                st.p.map[0] = st.p.map[1] = 0, st.p.map[2] = st.p.map[3] = 1;
                st.p.flags = (st.p.flags & ~(F_PICK | F_BEFORE)) | F_STATS | F_NOIMAGE;
                jobs.push_back(j), jobs.push_back(st);
                Slot& sl = slots[cur_slot];
                sl.img = v, sl.at = at, sl.diff = c.diff == 1 && before_ok, sl.pick = px >= 0, sl.px = px, sl.py = py;
                if (!j.src) sl = Slot{};
                // (the picked pixel: a cross)
                if (c.pick && rep.pick_img == v && c.px >= 0) {
                    const float sx = area.x + (c.px + 0.5f - s.ox) * zz, sy = area.y + (c.py + 0.5f - s.oy) * zz;
                    const float r = std::max(6.0f, zz * 0.5f + 4);
                    dl->AddLine(ImVec2(sx - r, sy), ImVec2(sx + r, sy), IM_COL32(255, 255, 0, 255), 1.5f);
                    dl->AddLine(ImVec2(sx, sy - r), ImVec2(sx, sy + r), IM_COL32(255, 255, 0, 255), 1.5f);
                }
                if (c.diff == 1 && have_diff && last.changed) {   // (the changed pixels' box)
                    dl->AddRect(ImVec2(area.x + (last.box[0] - s.ox) * zz - 1, area.y + (last.box[1] - s.oy) * zz - 1),
                                ImVec2(area.x + (last.box[2] + 1 - s.ox) * zz + 1, area.y + (last.box[3] + 1 - s.oy) * zz + 1), IM_COL32(255, 0, 255, 255));
                }
            } else {
                dl->AddRectFilled(a0, a1, IM_COL32(20, 20, 20, 220));
                dl->AddText(ImVec2(a0.x + 8, a0.y + 8), IM_COL32(200, 200, 200, 255), "the view cannot show this image (multisampled or 3D)");
            }
            if (hover_x >= 0) ImGui::SetItemTooltip("%d,%d", hover_x, hover_y);
        }
        ImGui::BeginChild("strip", ImVec2(0, 0), ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_HorizontalScrollbar);
        for (size_t k = 0; k < m->targets.size(); k++) {
            const int32_t i = m->targets[k];
            if (k) ImGui::SameLine();
            ImGui::BeginGroup();
            char id[32];
            std::snprintf(id, sizeof id, "##strip%zu", k);
            if (v == i) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(1, 0.35f, 1, 1));
            if (thumb(i, th, id)) pin(c.pin == i ? -1 : i, out, changed);
            if (v == i) ImGui::PopStyleColor();
            const bool writes_now = c.step >= 0 && std::binary_search(m->images[i].writers.begin(), m->images[i].writers.end(), c.step);
            if (writes_now) ImGui::TextColored(ImVec4(1, 0.35f, 1, 1), "t%zu *", k);
            else ImGui::TextDisabled("t%zu", k);
            ImGui::EndGroup();
        }
        ImGui::EndChild();
        ImGui::PopStyleColor();
        ImGui::End();
    }

    uint32_t cur_slot = 0;
    /// The readout of the present slot about to be used again: what the view's image held there
    void take(uint32_t slot, const Readout& r) {
        const Slot sl = slots[slot];
        slots[slot] = Slot{};
        const DlCtl c = dlview_ctl();
        if (!m || sl.img < 0 || sl.img != dlview_view_of(*m, c)) return;
        const bool settled = sl.diff && r.changed == settling;
        settling = sl.diff ? r.changed : UINT32_MAX;
        last = r, have_stats = true, have_diff = sl.diff, have_pick = sl.pick, last_px = sl.px, last_py = sl.py;
        const DlImage& d = m->images[sl.img];
        if (Show& s = show_of(sl.img); s.fit_range && r.lo != 0xffffffffu) {
            float lo, hi;
            std::memcpy(&lo, &r.lo, 4), std::memcpy(&hi, &r.hi, 4);
            s.lo = lo, s.hi = hi > lo ? hi : lo + 1e-6f, s.ev = 0, s.fit_range = false;
            logf("dlist view: %s holds values %g..%g: its range", d.name.c_str(), lo, hi);
        }
        if (settled && (logged_img != sl.img || logged_at != sl.at)) {
            logged_img = sl.img, logged_at = sl.at;
            if (r.changed)
                logf("dlist view: #%lld changed %u pixels of %s, in %d,%d-%d,%d", (long long)sl.at, r.changed, d.name.c_str(), r.box[0], r.box[1], r.box[2], r.box[3]);
            else
                logf("dlist view: #%lld changed no pixel of %s", (long long)sl.at, d.name.c_str());
        }
        const DlReport rep = dlview_report();
        if (sl.pick && rep.pick && rep.pick != logged_pick && rep.pick_img == sl.img && sl.px == rep.pick_x && sl.py == rep.pick_y) {
            logged_pick = rep.pick;
            if (sl.diff)
                logf("dlist view: pixel %d,%d of %s holds %g %g %g %g (before the diff's command: %g %g %g %g)", sl.px, sl.py, d.name.c_str(), r.val[0], r.val[1],
                     r.val[2], r.val[3], r.bval[0], r.bval[1], r.bval[2], r.bval[3]);
            else logf("dlist view: pixel %d,%d of %s holds %g %g %g %g", sl.px, sl.py, d.name.c_str(), r.val[0], r.val[1], r.val[2], r.val[3]);
        }
    }

    void draw(VkExtent2D ext, uint32_t slot) {
        jobs.clear();
        cur_slot = slot;
        std::shared_ptr<const DlModel> now = dlview_model();
        if (!now) return;
        DlCtl c = dlview_ctl();
        if (now != m) {
            m = now, sel = -1, seen = DlCtl{}, seen.step = -2, filter[0] = 0;
            shows.clear(), base = parse_show(dbg_value(SET_DBG_DLIST_SHOW), Show{}), base_used = false;
            have_stats = have_diff = have_pick = false, logged_img = -1, logged_at = -2, logged_pick = handled_pick = 0;
            for (Slot& s : slots) s = Slot{};
        }
        if (c.step != seen.step || c.hl != seen.hl || c.sel != seen.sel) {   // (set from outside: the settings, a scripted run)
            const int64_t k = c.sel >= 0 ? c.sel : c.hl >= 0 ? c.hl : c.step;
            if (k >= 0 && k < (int64_t)m->action_node.size()) sel = m->action_node[k], reveal = true;
        }
        const DlReport rep = dlview_report();
        DlCtl out = c;
        bool changed = false;
        if (rep.pick && rep.pick == c.pick && rep.done && rep.found >= 0 && handled_pick != rep.pick) {   // (the pixel history's answer: selected)
            handled_pick = rep.pick;
            select(rep.found, out, changed), reveal = true;
        }
        // (this present's thumbnails: every target, then the selected command's reads)
        cell_of.clear(), cell_img.clear();
        auto give = [&](int32_t img) {
            if (img < 0 || cell_of.count(img) || cell_img.size() >= kCells || !m->images[img].shown) return;
            cell_of[img] = (uint32_t)cell_img.size(), cell_img.push_back(img);
        };
        for (const int32_t i : m->targets) give(i);
        if (sel >= 0)
            for (const DlRead& r : m->nodes[sel].reads) give(r.img);
        const float scale = ImGui::GetStyle().FontScaleMain;
        const float w = std::min(std::max(560.0f * scale, ext.width * 0.36f), ext.width * 0.6f);
        ImGui::SetNextWindowPos(ImVec2(0, 0), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(w, (float)ext.height), ImGuiCond_Always);
        ImGui::Begin("display list", nullptr, ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse);
        ImGui::TextUnformatted(m->summary.c_str());
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        ImGui::TextWrapped("F9 closes. Left/Right: a draw back or on (Shift: 10). Home: the whole frame. H: highlight. M: mute. "
                           "Double-click a command to step to it. The view: wheel zooms, drag pans, a click finds the pixel's last writer.");
        ImGui::PopStyleColor();
        // (the step)
        int64_t step = c.step;
        const int64_t lo = -1, hi = std::max<int64_t>(0, (int64_t)m->action_node.size() - 1);
        if (ImGui::Button("whole frame")) step_to(-1, out, changed);
        ImGui::SameLine();
        if (ImGui::ArrowButton("##back", ImGuiDir_Left)) step_to(next_draw(step < 0 ? hi + 1 : step, -1), out, changed);
        ImGui::SameLine();
        if (ImGui::ArrowButton("##on", ImGuiDir_Right)) step_to(next_draw(step, 1), out, changed);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::SliderScalar("##step", ImGuiDataType_S64, &step, &lo, &hi, step < 0 ? "the whole frame" : "to #%lld")) step_to(step, out, changed);
        // (highlight and mute)
        if (ImGui::Checkbox("highlight the selected draw", &hl_sel)) {
            if (hl_sel && sel >= 0) select(sel, out, changed);
            else if (!hl_sel && out.hl >= 0) out.hl = -1, changed = true;
        }
        const DlNode* sd = sel >= 0 ? &m->nodes[sel] : nullptr;
        const bool can_mute = sd && sd->first >= 0 && (sd->draws || sd->dispatches);
        const bool is_muted = can_mute && muted(c, sd->first, sd->last);
        ImGui::SameLine();
        ImGui::BeginDisabled(!can_mute);
        auto toggle_mute = [&] {   // (unmuting drops the ranges inside the selection and those holding it)
            if (is_muted)
                std::erase_if(out.mute, [&](const auto& r) { return (r.first >= sd->first && r.second <= sd->last) || (r.first <= sd->first && sd->last <= r.second); });
            else out.mute.emplace_back(sd->first, sd->last);
            changed = true;
        };
        if (ImGui::Button(is_muted ? "unmute" : "mute")) toggle_mute();
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(c.mute.empty());
        if (ImGui::Button("unmute all")) out.mute.clear(), changed = true;
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::TextDisabled("%zu muted", c.mute.size());
        // (the keys, when no text field takes them)
        if (!ImGui::GetIO().WantTextInput) {
            const int by = ImGui::GetIO().KeyShift ? 10 : 1;
            for (ImGuiKey k : {ImGuiKey_RightArrow, ImGuiKey_LeftArrow})
                if (ImGui::IsKeyPressed(k)) {
                    int64_t s = out.step;
                    for (int i = 0; i < by; i++) s = k == ImGuiKey_RightArrow ? next_draw(s, 1) : next_draw(s < 0 ? hi + 1 : s, -1);
                    step_to(s, out, changed);
                }
            if (ImGui::IsKeyPressed(ImGuiKey_Home, false)) step_to(-1, out, changed);
            if (ImGui::IsKeyPressed(ImGuiKey_H, false)) {
                hl_sel = !hl_sel;
                if (hl_sel && sel >= 0) select(sel, out, changed);
                else if (!hl_sel && out.hl >= 0) out.hl = -1, changed = true;
            }
            if (ImGui::IsKeyPressed(ImGuiKey_M, false) && can_mute) toggle_mute();
        }
        // (the view's image's writers: the tree filtered to them, a step to the one before or after)
        const int32_t v = dlview_view_of(*m, c);
        ImGui::BeginDisabled(v < 0);
        ImGui::Checkbox("only the commands that write the view's image", &writers_only);
        ImGui::SameLine();
        if (ImGui::ArrowButton("##wback", ImGuiDir_Left) && v >= 0) {
            const auto& ws = m->images[v].writers;
            auto it = std::lower_bound(ws.begin(), ws.end(), c.step < 0 ? INT64_MAX : c.step);
            if (it != ws.begin()) step_to(*std::prev(it), out, changed);
        }
        ImGui::SetItemTooltip("step to the write of the view's image before the step");
        ImGui::SameLine();
        if (ImGui::ArrowButton("##won", ImGuiDir_Right) && v >= 0) {
            const auto& ws = m->images[v].writers;
            auto it = std::upper_bound(ws.begin(), ws.end(), c.step);
            if (it != ws.end()) step_to(*it, out, changed);
        }
        ImGui::SetItemTooltip("step to the write of the view's image after the step");
        ImGui::EndDisabled();
        ImGui::SetNextItemWidth(-FLT_MIN);
        ImGui::InputTextWithHint("##filter", "filter: a texture, program, issuer, target (t3)...", filter, sizeof filter);
        // (the tree, then the selection's state)
        const float detail_h = ImGui::GetContentRegionAvail().y * 0.40f;
        ImGui::BeginChild("tree", ImVec2(0, -detail_h), ImGuiChildFlags_Borders);
        std::string q = filter;
        for (char& ch : q) ch = (char)std::tolower((unsigned char)ch);
        if (writers_only && v >= 0) {
            std::vector<int32_t> hits;
            for (const int64_t a : m->images[v].writers)
                if (q.empty() || m->nodes[m->action_node[a]].search.find(q) != std::string::npos) hits.push_back(m->action_node[a]);
            flat(c, out, changed, hits, "write the view's image");
        } else if (q.empty()) {
            tree(c, out, changed);
        } else {
            std::vector<int32_t> hits;
            for (int32_t i = 0; i < (int32_t)m->nodes.size(); i++)
                if (m->nodes[i].kind == DlNode::Action && m->nodes[i].search.find(q) != std::string::npos) hits.push_back(i);
            flat(c, out, changed, hits, ("hold '" + q + "'").c_str());
        }
        ImGui::EndChild();
        ImGui::BeginChild("detail", ImVec2(0, 0), ImGuiChildFlags_Borders);
        sd = sel >= 0 ? &m->nodes[sel] : nullptr;
        if (sd) {
            ImGui::TextWrapped("%s", sd->text.c_str());
            if (sd->kind == DlNode::Action) images_of(*sd, out, changed);
            if (!sd->detail.empty()) ImGui::TextUnformatted(sd->detail.c_str());
            if (sd->kind == DlNode::Action && sd->num == c.step) ImGui::TextDisabled("the screen behind the view shows this command's first colour target");
        } else {
            ImGui::TextDisabled("select a row: what it writes and reads, its program, textures, targets, viewport and issuer");
        }
        ImGui::EndChild();
        ImGui::End();
        view(ext, w, c, out, changed, rep);
        // (the thumbnails' jobs)
        for (size_t k = 0; k < cell_img.size(); k++) {
            const int32_t img = cell_img[k];
            Job j = job_of(img);
            float r[4];
            cell_rect(img, (uint32_t)k, r);
            const DlImage& d = m->images[img];
            j.atlas = true;
            j.p.rect[0] = (int32_t)r[0], j.p.rect[1] = (int32_t)r[1], j.p.rect[2] = (int32_t)r[2], j.p.rect[3] = (int32_t)r[3];
            j.p.map[0] = j.p.map[1] = 0, j.p.map[2] = d.w / r[2], j.p.map[3] = d.h / r[3];
            jobs.push_back(j);
        }
        reveal = false;
        if (changed) dlview_set(out);
        seen = changed ? out : c;
    }
};
Panel panel;

/// The host's line for the player, at the top of the picture
void draw_notice(const char* text, VkExtent2D extent) {
    const float width = (float)extent.width * 0.8f;
    ImGui::SetNextWindowPos(ImVec2((float)extent.width * 0.5f, (float)extent.height * 0.04f), ImGuiCond_Always, ImVec2(0.5f, 0));
    ImGui::SetNextWindowSizeConstraints(ImVec2(0, 0), ImVec2(width, FLT_MAX));
    ImGui::Begin("##notice", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoFocusOnAppearing);
    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.6f);
    ImGui::PushTextWrapPos(width * 0.95f);
    ImGui::TextUnformatted(text);
    ImGui::PopTextWrapPos();
    ImGui::PopFont();
    ImGui::End();
}

}  // namespace

bool overlay_wanted() {
    char text[4];
    return dlview_frozen() || IsMonitorOpen() || host::GetNotice(text, sizeof text);
}

void overlay_draw(VkCommandBuffer cb, VkImage image, VkFormat format, VkExtent2D extent, uint32_t slot) {
    if (!start(format) || slot >= 3) return;
    const VkImageView view = view_of(image, format);
    if (!view) return;
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2((float)extent.width, (float)extent.height);
    const auto now = clk::now();
    io.DeltaTime = last_frame == clk::time_point{} ? 1.0f / 60 : std::clamp(std::chrono::duration<float>(now - last_frame).count(), 1e-4f, 0.25f);
    last_frame = now;
    feed(io);
    const float scale = std::clamp(extent.height / 900.0f, 1.0f, 3.0f);   // (13-pixel text at 900 lines)
    if (scale != style_scale) {
        ImGuiStyle& st = ImGui::GetStyle();
        st = base_style;
        st.ScaleAllSizes(scale);
        st.FontScaleMain = scale;
        style_scale = scale;
    }
    const bool held = dlview_frozen();
    const bool shown = held && vis_start(extent);   // (the view's images: or the panel without them)
    if (shown) panel.take(slot, vis_readout(slot));
    ImGui_ImplVulkan_NewFrame();
    ImGui::NewFrame();
    if (held) panel.draw(extent, slot);
    if (IsMonitorOpen()) monitor_draw((int)extent.width, (int)extent.height);
    if (char text[1200]; host::GetNotice(text, sizeof text)) draw_notice(text, extent);
    ImGui::Render();
    if (shown) vis_record(cb, slot, panel.jobs);
    barrier(cb, image, true);
    VkRenderingAttachmentInfo ca{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    ca.imageView = view, ca.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    ca.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD, ca.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
    ri.renderArea = {{0, 0}, extent};
    ri.layerCount = 1;
    ri.colorAttachmentCount = 1;
    ri.pColorAttachments = &ca;
    vkCmdBeginRendering(cb, &ri);
    {   // (its texture uploads go on the queue then and there)
        std::lock_guard qk(dev.queue_mu);
        ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), cb);
    }
    vkCmdEndRendering(cb);
    barrier(cb, image, false);
}

void overlay_forget() {
    for (auto& [img, v] : views) vkDestroyImageView(dev.device, v, nullptr);
    views.clear();
}
void overlay_close() {
    drop_target(vis.main), drop_target(vis.atlas);
    panel = Panel{};
}

}  // namespace vk

void vk::ToggleViewer() { vk::dlview_toggle(); }
bool vk::IsViewerOpen() { return vk::dlview_armed.load(std::memory_order_relaxed); }
void vk::SendViewerEvent(const host::media::PanelEvent& event) {
    if (!IsViewerOpen()) return;
    std::lock_guard lk(vk::in_mu);
    if (vk::inbox.size() < 4096) vk::inbox.push_back(event);
}
