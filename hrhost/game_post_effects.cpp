// The game's functions that libs' post effects and sky still call
#include "game_call.h"
#include "gsys/gsys_LensFlare.h"
#include "gsys/gsys_PostStage.h"
#include "gsys/gsys_SkyTables.h"
#include "gsys/gsys_Smaa.h"

using hrhost::CallGame;

namespace gsys {

// ---- Anti-aliasing

void SmaaNetwork::DrawGraphics(void* pCommands, const SmaaGraphicsArguments& arguments) {
    CallGame<void>(GAME_FUNCTION(smaa_graphics), this, pCommands, &arguments);
}

void UpscaleNetwork::RunFixed(void* pCommands, const UpscaleArguments& arguments) {
    CallGame<void>(GAME_FUNCTION(ndsr_network_run_kind1), this, pCommands, &arguments);
}

void UpscaleNetwork::RunVariable(void* pCommands, const UpscaleArguments& arguments) {
    CallGame<void>(GAME_FUNCTION(ndsr_network_run_kind2), this, pCommands, &arguments);
}

void SmaaSettings::Draw(agl::DrawHolder& holder, u32 viewSlot, agl::RenderBuffer& buffer, const agl::Viewport& viewport,
                        agl::TextureSamplerData& color) {
    CallGame<void>(GAME_FUNCTION(smaa_draw), this, &holder, viewSlot, &buffer, &viewport, &color);
}

// ---- Bloom and lens flares

void Bloom::DrawDebug(agl::DrawHolder& holder, u32 view, u32 kind, const agl::RenderBuffer& buffer) const {
    CallGame<void>(GAME_FUNCTION(bloom_debug_draw), this, &holder, view, kind, &buffer);
}

const LensFlare::Parameters& LensFlare::GetParameters() const {
    return *CallGame<const Parameters*>(GAME_FUNCTION(lens_flare_parameters), this);
}

// ---- Sky

void DrawSkyModel(void* pDraw, agl::DrawHolder& holder, const void* pMatrix, void* pModel) {
    constexpr u32 kKind = 0;
    CallGame<void>(GAME_FUNCTION(sky_model_draw), pDraw, &holder, pMatrix, pModel, kKind);
}

void BakeSkyOnDemand(RmSkyGround& sky, agl::DrawHolder& holder, u32 viewSlot) {
    CallGame<void>(GAME_FUNCTION(sky_bake_on_demand_gate), &sky, &holder, viewSlot);
}

}  // namespace gsys
