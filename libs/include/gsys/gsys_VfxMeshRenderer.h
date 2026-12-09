#pragma once

#include "nn/vfx/vfx_Renderer.h"

namespace nn::vfx {
class Primitive;
struct InitContext;
}

namespace gsys {

// gsys' two renderers of effects that draw a mesh for all particles. pOverride: a module's mesh, or null

/// The program, states, buffers and mesh of both (f_802fd370, f_802fd740)
void BindVfxMeshResource(const nn::vfx::RendererResource& resource, const nn::vfx::Primitive* pOverride,
                         nn::gfx::CommandBuffer* pCmd, nn::vfx::RenderInfo& info);
/// The radial blur's draw, after the binds (f_805e5bd0). The volumes' renderer only binds (vfx_volume_renderer_draw)
void DrawVfxRadialBlur(const nn::vfx::Renderer& renderer, nn::gfx::CommandBuffer* pCmd, nn::vfx::RenderInfo& info);
/// The radial blur's resource (RadialBlurRenderer; the engine's from the sets' heap), for VfxModuleFactory
nn::vfx::RendererResource* CreateVfxRadialBlurResource(nn::vfx::InitContext* pContext);

}  // namespace gsys
