#include "agl/agl_OcclusionDepth.h"
#include "nn/util/util_MinMax.h"

#include <cfloat>

#include "agl/agl_DrawContext.h"
#include "nn/util/util_BitUtil.h"

namespace agl {

ViewportBounds CalcViewportBounds(f32 width, f32 height, sead::DeviceRotation viewportMode) {
    ViewportBounds vp{};
    vp.x0 = FLT_MAX;
    vp.y0 = FLT_MAX;
    vp.x1 = -FLT_MAX;
    vp.y1 = -FLT_MAX;
    vp.mode = viewportMode;
    vp.depthNear = 0.0f;
    vp.depthFar = 1.0f;

    const u32 mode = static_cast<u32>(viewportMode);
    if (mode == 0u || (mode - 3u) < 3u) {
        if (!(width > 0.0f)) {
            vp.x0 = width;
            vp.x1 = 0.0f;
        } else {
            vp.x0 = 0.0f;
            vp.x1 = width;
        }
        vp.y0 = nn::util::Min(height, 0.0f);
        vp.y1 = nn::util::Max(height, 0.0f);
    } else if ((mode - 1u) < 2u) {
        vp.x0 = nn::util::Min(height, 0.0f);
        vp.x1 = nn::util::Max(height, 0.0f);
        vp.y0 = nn::util::Min(width, 0.0f);
        vp.y1 = nn::util::Max(width, 0.0f);
    }
    return vp;
}

}  // namespace agl
