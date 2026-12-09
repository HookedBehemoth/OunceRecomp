#pragma once

namespace nn::vfx {
struct InitContext;
class RendererResource;
}  // namespace nn::vfx

namespace gsys {

/// gsys' volume renderer resource (from the host heap; gsys_VfxVolumeRenderer.cpp). Its renderers are the areas of the
/// fluid (docs/graphics/fluid.md "Areas")
nn::vfx::RendererResource* CreateVfxVolumeResource(nn::vfx::InitContext* pContext);

}  // namespace gsys
