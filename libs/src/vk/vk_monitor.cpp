#include "vk_monitor.h"

#include "vk_Viewer.h"

#include <atomic>
#include <cstdio>

#include <imgui.h>

#include "vk_compute.h"
#include "vk_draw.h"
#include "vk_internal.h"
#include "vk_Renderer.h"
#include "vk_work.h"

namespace vk {
namespace {

std::atomic<bool> open{false};
constexpr int kHistory = 180;
float history[kHistory]{};
int history_n = 0;
int history_at = 0;
float last_ms = 0;
int64_t drawn_at = 0;
int64_t skipped_at = 0;
int64_t dispatched_at = 0;
int64_t drawn_frame = 0;
int64_t skipped_frame = 0;
int64_t dispatched_frame = 0;
bool primed = false;

const char* owner_name(MemOwner owner) {
    switch (owner) {
    case MO_ARENA: return "arenas";
    case MO_TASK: return "task pools";
    case MO_QUERY: return "query reports";
    case MO_CONST: return "constants";
    case MO_TABLES: return "tables";
    case MO_UPLOAD: return "uploads";
    case MO_TRANSIENT: return "transient pool";
    case MO_POOL_MEM: return "pool buffers";
    case MO_IMAGE_STORE: return "store images";
    case MO_IMAGE: return "other images";
    case MO_OTHER: return "other";
    case MO_M_LISTS: return "lists";
    case MO_M_SCRATCH: return "store scratch";
    case MO_M_SHADERS: return "shader code";
    case MO_N: break;
    }
    return "";
}

double mb(int64_t bytes) { return (double)bytes / (1024.0 * 1024.0); }

}  // namespace

void ToggleMonitor() {
    const bool now = !open.load(std::memory_order_relaxed);
    if (now) primed = false;
    open.store(now, std::memory_order_relaxed);
}
bool IsMonitorOpen() { return open.load(std::memory_order_relaxed); }

void monitor_sample(float frameMs) {
    if (!open.load(std::memory_order_relaxed)) return;
    if (!primed) {
        drawn_at = draws_recorded();
        skipped_at = draws_skipped();
        dispatched_at = dispatches_recorded();
        primed = true;
    }
    last_ms = frameMs;
    history[history_at] = frameMs;
    history_at = (history_at + 1) % kHistory;
    if (history_n < kHistory) history_n++;
    const int64_t drawn = draws_recorded();
    const int64_t skipped = draws_skipped();
    const int64_t dispatched = dispatches_recorded();
    drawn_frame = drawn - drawn_at;
    skipped_frame = skipped - skipped_at;
    dispatched_frame = dispatched - dispatched_at;
    drawn_at = drawn;
    skipped_at = skipped;
    dispatched_at = dispatched;
}

void monitor_draw(int width, int height) {
    const float scale = height > 0 ? (float)height / 900.0f : 1.0f;
    const float panel_w = 360.0f * scale;
    ImGui::SetNextWindowPos(ImVec2(12.0f * scale, 12.0f * scale), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(panel_w, 0), ImGuiCond_Always);
    ImGui::Begin("##monitor", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoInputs |
                     ImGuiWindowFlags_NoFocusOnAppearing);
    ImGui::TextUnformatted("F10 closes");
    ImGui::Separator();
    ImGui::Text("frame  %.2f ms", last_ms);
    if (history_n > 1) {
        float ordered[kHistory];
        for (int i = 0; i < history_n; i++) ordered[i] = history[(history_at - history_n + i + kHistory) % kHistory];
        ImGui::PlotLines("##frames", ordered, history_n, 0, nullptr, 0.0f, 50.0f, ImVec2(panel_w - 24.0f * scale, 48.0f * scale));
    }
    ImGui::Text("draws  %lld    skipped  %lld", (long long)drawn_frame, (long long)skipped_frame);
    ImGui::Text("compute  %lld    shader jobs  %lld", (long long)dispatched_frame, (long long)work::pending());
    const VideoMemoryUse use = GetVideoMemoryUse();
    if (use.heap >= 0) ImGui::Text("VRAM  %.0f / %.0f MB    free %.0f", mb(use.process), mb(use.heap), mb(use.free));
    ImGui::Text("textures  %.0f MB", mb(use.textures));
    int64_t device[MO_N]{}, host[MO_N]{}, process[MO_N]{};
    mem_owners(device, host, process);
    ImGui::Separator();
    for (int o = 0; o < MO_N; o++) {
        const int64_t n = device[o] + host[o] + process[o];
        if (!n) continue;
        ImGui::Text("%s  %.1f MB", owner_name((MemOwner)o), mb(n));
    }
    ImGui::End();
}

}  // namespace vk
