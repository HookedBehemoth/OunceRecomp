#pragma once

#include "engine/engine_Boundary.h"
#include "nn/vfx/vfx_Renderer.h"

namespace gsys {

/// The blocks and the named textures of the view that a camera block draws, bound for all its effects
GUEST_REPLACE() void BindVfxSystemResources(const nn::vfx::CameraBlock& camera);

/// After a renderer's own binds: two textures of the view, only from its table of handles; and the view's depth texture
void BindVfxTargetTextures(const nn::vfx::CameraBlock& camera);
void BindVfxDepthTexture(const nn::vfx::CameraBlock& camera);

}  // namespace gsys
