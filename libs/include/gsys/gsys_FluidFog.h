#pragma once

#include "agl/agl_DrawHolder.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_RenderPipeline.h"

// The fluid's fog, drawn as a volume of the fluid's grid

namespace gsys {

/// The depth of the fluid's volume, into a texture of the view (pass_fluid_depth)
void DrawFluidDepth(EnvFluid& fluid, agl::DrawHolder& holder, const RmViewRecord& view, u32 width, u32 height);

/// The fog, into the targets that are bound (pass_fluid_fog)
void DrawFluidFog(EnvFluid& fluid, agl::DrawHolder& holder, RmViewRecord& view);

/// The depth's texture is given back
void FreeFluidDepth(EnvFluid& fluid, u32 viewSlot);

}  // namespace gsys
