#pragma once

namespace nn::vfx {
struct InitContext;
class RendererResource;
}  // namespace nn::vfx

namespace gsys {

/// gsys' volume renderer resource (from the host heap; gsys_VfxVolumeRenderer.cpp). Its renderers are the areas of the
/// fluid
nn::vfx::RendererResource* CreateVfxVolumeResource(nn::vfx::InitContext* pContext);

}  // namespace gsys
