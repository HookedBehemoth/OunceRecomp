#pragma once

namespace nn::vfx {
struct InitContext;
class RendererResource;
}  // namespace nn::vfx

namespace gsys {

/// gsys' custom renderer 4 (resource vtable g_84b3c458, from the host heap; gsys_VfxModelRenderer.cpp). Its renderers
/// draw nothing themselves: each particle gets a model of the scene's effect model pool, the broken grass piece, which
/// follows the particle. No effect file of the game has one
nn::vfx::RendererResource* CreateVfxModelResource(nn::vfx::InitContext* pContext);

}  // namespace gsys
