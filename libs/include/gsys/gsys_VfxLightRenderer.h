#pragma once

namespace nn::vfx {
struct InitContext;
class RendererResource;
}  // namespace nn::vfx

namespace gsys {

/// gsys' light renderer resource (vtable g_84b3cd80, from the host heap; gsys_VfxLightRenderer.cpp). Its renderers
/// make a light of the scene for each particle and move it with the particle
nn::vfx::RendererResource* CreateVfxLightResource(nn::vfx::InitContext* pContext);

}  // namespace gsys
