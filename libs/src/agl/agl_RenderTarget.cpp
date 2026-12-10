// A render buffer over a mip level of its targets.
#include "agl/agl_RenderTarget.h"
#include "nn/util/util_MinMax.h"

namespace agl {

namespace {

constexpr u16 kTarget2DArray = 3;

void SetTargetLevel(RenderTarget& target, u32 level, s32* pWidth, s32* pHeight) {
    target.SetMipLevel(level);
    const s32 minHeight = target.GetImageDimension() == kTarget2DArray ? target.GetHeight() : 1;
    *pWidth = nn::util::Max(target.GetWidth() >> level, 1);
    *pHeight = nn::util::Max(target.GetHeight() >> level, minHeight);
}

}  // namespace

void RenderBuffer::SetMipLevel(u32 level) {
    s32 width = -1;
    s32 height = -1;
    if (m_pColorTargets[0] != nullptr) SetTargetLevel(*m_pColorTargets[0], level, &width, &height);
    if (m_pDepthTarget != nullptr) SetTargetLevel(*m_pDepthTarget, level, &width, &height);
    SetVirtualSize(static_cast<f32>(width), static_cast<f32>(height));
    SetPhysicalArea(static_cast<f32>(nn::util::Min(width, 0)), static_cast<f32>(nn::util::Min(height, 0)),
                    static_cast<f32>(nn::util::Max(width, 0)), static_cast<f32>(nn::util::Max(height, 0)));
}

}  // namespace agl
