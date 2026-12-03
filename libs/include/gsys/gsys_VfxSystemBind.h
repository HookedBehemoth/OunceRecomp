#pragma once

#include "nn/vfx/vfx_Renderer.h"

namespace gsys {

/// The blocks and the named textures of the view that a camera block draws, bound for all its effects (sysbind_system)
void BindVfxSystemResources(const nn::vfx::CameraBlock& camera);

}  // namespace gsys
