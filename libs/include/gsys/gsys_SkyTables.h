#pragma once

#include "engine/engine_Boundary.h"
#include "agl/agl_DrawHolder.h"
#include "gsys/gsys_Env.h"

namespace gsys {

/// The view's textures of the sky, when they are used and not drawn elsewhere (pass_sky_lut)
void DrawSkyTables(RmSkyGround& sky, agl::DrawHolder& holder, u32 viewSlot);

/// The sky's baked textures, when they are asked for (sky_bake_on_demand_gate)
GUEST_CALL(sky_bake_on_demand_gate) void BakeSkyOnDemand(RmSkyGround& sky, agl::DrawHolder& holder, u32 viewSlot);

/// The sky as a model (sky_model_draw). pDraw: the object that draws it
void DrawSkyModel(void* pDraw, agl::DrawHolder& holder, const void* pMatrix, void* pModel);

/// What a sky is drawn for
struct SkyCamera {
    f32 nearDistance = 0.0f;
    f32 farDistance = 0.0f;
    const nn::util::MatrixRowMajor4x4f* pProjection = nullptr;
    const nn::util::MatrixRowMajor4x3f* pView = nullptr;
};

/// The sky on the whole screen, where the depth is the farthest when it is tested (sky_draw)
void DrawSky(RmSkyGround& sky, agl::DrawHolder& holder, u32 viewSlot, const SkyCamera& camera, f32 scale, bool testsDepth);

}  // namespace gsys
