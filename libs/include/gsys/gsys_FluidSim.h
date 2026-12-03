#pragma once

#include "agl/agl_DrawHolder.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_RenderPipeline.h"

namespace gsys {

/// One step of the fluid of a view: its velocity, its pressure and what is drawn of it (pass_fluid_sim)
void SimulateFluid(EnvFluid& fluid, agl::DrawHolder& holder, const RmViewRecord& view);

}  // namespace gsys
