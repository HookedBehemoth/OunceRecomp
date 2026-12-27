#include "ounce/ounce_RenderScale.h"

#include <atomic>

#include "host/host_Log.h"
#include "ounce/ounce_SettingKeys.h"
#include "ounce/ounce_Upscale.h"

namespace ounce {

namespace {

constexpr f32 kScales[] = {0.5f, 7.0f / 12.0f, 2.0f / 3.0f, 0.75f, 0.8f, 5.0f / 6.0f, 1.0f, 1.25f, 1.5f, 1.75f, 2.0f};   // (render_scale's choices)
constexpr int kDynamicFrames = 30;

constinit std::atomic<int> s_DynamicFrames{0};
constinit std::atomic<f32> s_FixedScale{0};

}  // namespace

f32 GetChosenRenderScale() { return kScales[host::GetSettings().Get(setting::RENDER_SCALE)]; }
f32 GetBootRenderScale() {
    static const f32 s_Scale = GetChosenRenderScale();
    return s_Scale;
}

f32 GetFixedRenderScale() { return s_FixedScale.load(std::memory_order_relaxed); }
void CountDynamicResolution() { s_DynamicFrames.fetch_add(1, std::memory_order_relaxed); }

void UpdateRenderScale() {
    const f32 chosen = GetChosenRenderScale(), boot = GetBootRenderScale();
    const f32 scale = chosen > 1.0f && chosen > boot ? boot : chosen;
    if (!CanUpscale(GetUpscaler(), scale)) {
        host::Log("upscale: %s does not take a 3D scale of %.3f: bilinear", GetUpscalerName(GetUpscaler()), static_cast<double>(scale));
        SetUpscaler(Upscaler::Bilinear);
    }
    if (s_DynamicFrames.load(std::memory_order_relaxed) >= kDynamicFrames) s_FixedScale.store(scale, std::memory_order_relaxed);
}

}  // namespace ounce
