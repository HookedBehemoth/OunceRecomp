// A render buffer over a mip level of its targets.
#include "agl/agl_RenderTarget.h"
#include "nn/util/util_MinMax.h"

#include "agl/agl_DrawHolder.h"
#include "agl/agl_TextureRegistry.h"
#include "nn/gfx/gfx_ResourceBackend.h"
#include "nn/gfx/gfx_Texture.h"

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

namespace {

/// The target's NVN view: from its level, the levels given (0: all from it), and its layer
void MakeTargetView(RenderTarget& target, s32 levels) {
    NvnTextureViewObject* pView = target.GetNvnTextureView();
    nn::gfx::TextureView::SetDefaults(pView);
    nn::gfx::TextureView::SetLevels(pView, target.GetMipLevel(), levels);
    nn::gfx::TextureView::SetLayers(pView, target.GetLayer(), 1);
}

}  // namespace

// render_target_color_view_update
void RenderTargetColor::UpdateView() { MakeTargetView(*this, 1); }

// render_target_depth_view_update
void RenderTargetDepth::UpdateView() { MakeTargetView(*this, 0); }

// render_target_depth_texture_changed
void RenderTargetDepth::MeasureZcull() {
    constexpr u32 kDeviceInfo_ZcullStorageAlignment = 0x36;
    nn::gfx::ResourceBackend& gfx = nn::gfx::GetResourceBackend();
    s32 alignment;
    gfx.NvnDeviceGetInteger(GetGraphicsDevice().pNvnDevice, kDeviceInfo_ZcullStorageAlignment, &alignment);
    zcullAlignment = static_cast<u32>(alignment);
    NvnTextureBuilderObject builder;   // (the game inlines desc_texture_slot_c here)
    FillTextureBuilder(texture.shape, &builder);
    zcullSize = static_cast<u32>(gfx.TextureBuilderGetZCullStorageSize(&builder));
}

}  // namespace agl
