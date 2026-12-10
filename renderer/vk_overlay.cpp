// The display-list viewer's panel (vk_overlay.h, docs/dlist.md): Dear ImGui over the presented image while the viewer
// holds a frame. The frame's tree (submissions, lists, packets, passes, commands) with a filter, the selected node's
// state, the step, the mutes and the highlight, which go to the viewer as its DlCtl (vk_dlview.h).
#include "vk_overlay.h"

#include <imgui.h>
#include <imgui_impl_vulkan.h>

#include <algorithm>
#include <cfloat>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include "vk_api.h"
#include "vk_dlview.h"

namespace hsd {
namespace {

using clk = std::chrono::steady_clock;

// ---- the input, from the window's loop (main thread), taken at the next panel frame
std::mutex in_mu;
std::vector<RendererOverlayEvent> inbox;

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
    std::vector<RendererOverlayEvent> evs;
    {
        std::lock_guard lk(in_mu);
        evs.swap(inbox);
    }
    for (const RendererOverlayEvent& e : evs) {
        switch (e.kind) {
        case RENDERER_OVL_MOTION: io.AddMousePosEvent(e.x, e.y); break;
        case RENDERER_OVL_LEAVE: io.AddMousePosEvent(-FLT_MAX, -FLT_MAX); break;
        case RENDERER_OVL_BUTTON:
            io.AddMousePosEvent(e.x, e.y);
            if (e.button >= 1 && e.button <= 3) io.AddMouseButtonEvent(e.button == 1 ? 0 : e.button == 3 ? 1 : 2, e.down != 0);
            break;
        case RENDERER_OVL_WHEEL: io.AddMouseWheelEvent(0, e.wheel); break;
        case RENDERER_OVL_KEY:
            io.AddKeyEvent(ImGuiMod_Ctrl, (e.mod & 0x00C0) != 0);
            io.AddKeyEvent(ImGuiMod_Shift, (e.mod & 0x0003) != 0);
            io.AddKeyEvent(ImGuiMod_Alt, (e.mod & 0x0300) != 0);
            io.AddKeyEvent(ImGuiMod_Super, (e.mod & 0x0C00) != 0);
            if (const ImGuiKey k = key_of(e.scancode); k != ImGuiKey_None) io.AddKeyEvent(k, e.down != 0);
            break;
        case RENDERER_OVL_TEXT: io.AddInputCharactersUTF8(e.text); break;
        default: break;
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

PFN_vkVoidFunction load(const char* name, void*) {
    if (PFN_vkVoidFunction f = vkGetDeviceProcAddr(dev.device, name)) return f;
    return get_instance_proc(dev.instance, name);
}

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
    logf("dlist view: the panel (Dear ImGui %s) is drawn over the presents", ImGui::GetVersion());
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

// ---- the panel
struct Panel {
    std::shared_ptr<const DlModel> m;
    int32_t sel = -1;        // (the selected node)
    bool reveal = false;     // (its ancestors opened and the tree scrolled to it, this frame)
    bool hl_sel = true;      // (the selected draw highlighted)
    char filter[128] = "";
    DlCtl seen;              // (the viewer's control as the panel last left it or found it)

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
        if (!hl_sel) return;
        const DlNode& d = m->nodes[i];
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
    void flat(const DlCtl& c, DlCtl& out, bool& changed, const std::string& q) {
        std::vector<int32_t> hits;
        for (int32_t i = 0; i < (int32_t)m->nodes.size(); i++)
            if (m->nodes[i].kind == DlNode::Action && m->nodes[i].search.find(q) != std::string::npos) hits.push_back(i);
        ImGui::TextDisabled("%zu commands hold '%s'", hits.size(), q.c_str());
        ImGuiListClipper clip;
        clip.Begin((int)hits.size());
        if (reveal)
            for (size_t k = 0; k < hits.size(); k++)
                if (hits[k] == sel) clip.IncludeItemByIndex((int)k);
        while (clip.Step())
            for (int k = clip.DisplayStart; k < clip.DisplayEnd; k++) row(hits[k], c, out, changed, true);
    }

    void draw(VkExtent2D ext) {
        std::shared_ptr<const DlModel> now = dlview_model();
        if (!now) return;
        DlCtl c = dlview_ctl();
        if (now != m) m = now, sel = -1, seen = DlCtl{}, seen.step = -2, filter[0] = 0;
        if (c.step != seen.step || c.hl != seen.hl) {   // (set from outside: the settings, a scripted run)
            const int64_t k = c.hl >= 0 ? c.hl : c.step;
            if (k >= 0 && k < (int64_t)m->action_node.size()) sel = m->action_node[k], reveal = true;
        }
        DlCtl out = c;
        bool changed = false;
        const float scale = ImGui::GetStyle().FontScaleMain;
        const float w = std::min(std::max(560.0f * scale, ext.width * 0.36f), ext.width * 0.6f);
        ImGui::SetNextWindowPos(ImVec2(0, 0), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(w, (float)ext.height), ImGuiCond_Always);
        ImGui::Begin("display list", nullptr, ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse);
        ImGui::TextUnformatted(m->summary.c_str());
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        ImGui::TextWrapped("F9 closes. Left/Right: a draw back or on (Shift: 10). Home: the whole frame. H: highlight. M: mute. "
                           "Double-click a command to step to it.");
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
        ImGui::SetNextItemWidth(-FLT_MIN);
        ImGui::InputTextWithHint("##filter", "filter: a texture, program, issuer, target...", filter, sizeof filter);
        // (the tree, then the selection's state)
        const float detail_h = ImGui::GetContentRegionAvail().y * 0.34f;
        ImGui::BeginChild("tree", ImVec2(0, -detail_h), ImGuiChildFlags_Borders);
        std::string q = filter;
        for (char& ch : q) ch = (char)std::tolower((unsigned char)ch);
        if (q.empty()) tree(c, out, changed);
        else flat(c, out, changed, q);
        ImGui::EndChild();
        ImGui::BeginChild("detail", ImVec2(0, 0), ImGuiChildFlags_Borders);
        if (sd) {
            ImGui::TextWrapped("%s", sd->text.c_str());
            if (!sd->detail.empty()) ImGui::TextUnformatted(sd->detail.c_str());
            if (sd->kind == DlNode::Action && sd->num == c.step) ImGui::TextDisabled("the screen shows this command's first colour target");
        } else {
            ImGui::TextDisabled("select a row: its program, textures, targets, viewport and issuer");
        }
        ImGui::EndChild();
        ImGui::End();
        reveal = false;
        if (changed) dlview_set(out);
        seen = changed ? out : c;
    }
};
Panel panel;

}  // namespace

void overlay_draw(VkCommandBuffer cb, VkImage image, VkFormat format, VkExtent2D extent) {
    if (!start(format)) return;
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
    ImGui_ImplVulkan_NewFrame();
    ImGui::NewFrame();
    panel.draw(extent);
    ImGui::Render();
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

}  // namespace hsd

extern "C" int renderer_overlay_toggle(void) { return hsd::dlview_toggle() ? 1 : 0; }
extern "C" int renderer_overlay_open(void) { return hsd::dlview_armed.load(std::memory_order_relaxed) ? 1 : 0; }
extern "C" void renderer_overlay_event(const RendererOverlayEvent* e) {
    if (!e || !hsd::dlview_armed.load(std::memory_order_relaxed)) return;
    std::lock_guard lk(hsd::in_mu);
    if (hsd::inbox.size() < 4096) hsd::inbox.push_back(*e);
}
