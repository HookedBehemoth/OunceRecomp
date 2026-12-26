#pragma once

#include "engine/engine_Boundary.h"
#include "agl/agl_DrawHolder.h"
#include "gsys/gsys_Env.h"

namespace gsys {

/// The view's textures of the sky, when they are used and not drawn elsewhere (pass_sky_lut)
void DrawSkyTables(RmSkyGround& sky, agl::DrawHolder& holder, u32 viewSlot);

/// The sky's baked textures, when they are asked for and the view's fog is on, under the sky's lock
/// (sky_bake_on_demand_gate)
GUEST_REPLACE(sky_bake_on_demand_gate) void BakeSkyOnDemand(RmSkyGround& sky, agl::DrawHolder& holder, u32 viewSlot);
/// The sky's own textures baked again (Bruneton's precomputed scattering): the transmittance, then single scattering
/// and its irradiance in temporary textures, then each further order of scattering added; with Flag_FillTables the
/// scattering and the irradiance one colour after all (sky_bake_on_demand)
GUEST_REPLACE(sky_bake_on_demand) void BakeSky(RmSkyGround& sky, agl::DrawHolder& holder, u32 viewSlot);

/// The three tables from a file's parts, each in its texture's storage layout, written back from the CPU's cache; the
/// dimensions block written. False, and nothing done, when a part is not its texture's size (sky_lut_copy)
GUEST_REPLACE(sky_lut_copy) bool CopySkyTables(RmSkyGround& sky, const void* pPart238, u64 size238, const void* pPart330,
                                               u64 size330, const void* pPart428, u64 size428);

/// What draws a sky model: its program
struct SkyModelDraw {
    u8 reserved00[8] = {};
    const agl::ShaderProgram* pProgram = nullptr;   // +0x08
};
static_assert(NN_OFFSETOF(SkyModelDraw, pProgram) == 0x8);

/// A sky model's two colours and their intensity (the rest U)
struct SkyModel {
    u8 reserved000[0x128] = {};
    nn::util::Float4 colorA = {};   // +0x128
    u8 reserved138[0x150 - 0x138] = {};
    nn::util::Float4 colorB = {};   // +0x150
    u8 reserved160[0x178 - 0x160] = {};
    f32 intensity = 0.0f;           // +0x178
};
static_assert(NN_OFFSETOF(SkyModel, colorB) == 0x150);
static_assert(NN_OFFSETOF(SkyModel, intensity) == 0x178);

/// The sky as a model: the sphere around the camera, at 0.95 of the far distance turned inside out, in the colours times
/// their intensity; depth tested (less or equal) unless depthTestOff (sky_model_draw)
GUEST_REPLACE(sky_model_draw) void DrawSkyModel(const SkyModelDraw& draw, agl::DrawHolder& holder, const sead::Frustum& frustum,
                                                const SkyModel& model, u32 depthTestOff);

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
