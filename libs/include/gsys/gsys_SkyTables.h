#pragma once

#include "agl/agl_DrawHolder.h"
#include "gsys/gsys_Env.h"

namespace gsys {

/// The view's textures of the sky, when they are used and not drawn elsewhere (pass_sky_lut)
void DrawSkyTables(RmSkyGround& sky, agl::DrawHolder& holder, u32 viewSlot);

}  // namespace gsys
