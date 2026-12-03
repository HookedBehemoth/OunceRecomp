// The entries of the views' and the environment's blocks (hr_host.h)
#include "agl/agl_DrawContext.h"
#include "gsys/gsys_ScreenSpaceShadow.h"
#include "gsys/gsys_Ssao.h"
#include "gsys/gsys_ViewSteps.h"
#include "gsys/gsys_WhiteBalance.h"
#include "hr_host.h"
#include "hr/stand_in.h"

#define SPINE_ENTRY extern "C" __attribute__((visibility("default")))

namespace {
const sead::Frustum& Frustum(const void* frustum) { return *static_cast<const sead::Frustum*>(frustum); }
const nn::util::Float3& Direction(const void* direction) { return *static_cast<const nn::util::Float3*>(direction); }
}  // namespace

SPINE_ENTRY void hr_host_spine_sun_occlusion_view(void* occlusion, uint32_t view, const void* frustum, const void* direction) {
    const hr::TranslatedFrame frame;
    static_cast<gsys::SunOcclusion*>(occlusion)->UpdateView(view, Frustum(frustum), Direction(direction));
}
SPINE_ENTRY void hr_host_spine_item_camera(void* camera, uint32_t copy, const void* view, const void* projection) {
    const hr::TranslatedFrame frame;
    static_cast<gsys::EnvItemCamera*>(camera)->Update(copy, *static_cast<const nn::util::MatrixRowMajor4x3f*>(view),
                                                      *static_cast<const nn::util::MatrixRowMajor4x4f*>(projection));
}
SPINE_ENTRY void hr_host_spine_cull_camera(void* camera, const void* frustum) {
    const hr::TranslatedFrame frame;
    static_cast<gsys::GpuCullCamera*>(camera)->Update(Frustum(frustum), agl::GetGraphicsDepthMode());
}
SPINE_ENTRY void hr_host_spine_ssao_blur(void* ssao) {
    const hr::TranslatedFrame frame;
    static_cast<gsys::Ssao*>(ssao)->UpdateBlur();
}
SPINE_ENTRY void hr_host_spine_grid_view(void* grid, uint32_t view, const void* frustum) {
    const hr::TranslatedFrame frame;
    static_cast<gsys::EnvAf8*>(grid)->UpdateView(view, Frustum(frustum));
}
SPINE_ENTRY void hr_host_spine_ssao_view(void* ssao, const void* frustum, uint32_t view) {
    const hr::TranslatedFrame frame;
    static_cast<gsys::Ssao*>(ssao)->UpdateView(Frustum(frustum), view);
}
SPINE_ENTRY void hr_host_spine_white_balance(void* balance) {
    const hr::TranslatedFrame frame;
    static_cast<gsys::EnvWhiteBalance*>(balance)->Update();
}
SPINE_ENTRY void hr_host_spine_screen_space_shadow_view(void* shadow, const void* direction, const void* frustum) {
    const hr::TranslatedFrame frame;
    static_cast<gsys::ScreenSpaceShadow*>(shadow)->UpdateView(Direction(direction), Frustum(frustum));
}
