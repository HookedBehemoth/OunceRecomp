// The functions outside libs that its post effects and sky still call: the game's, and the host program's
#include "game_call.h"
#include "gsys/gsys_ColorCopy.h"
#include "gsys/gsys_LensFlare.h"
#include "gsys/gsys_PostStage.h"
#include "gsys/gsys_ResolutionControl.h"
#include "gsys/gsys_SkyTables.h"
#include "gsys/gsys_Smaa.h"

using hrhost::CallGame;
using hrhost::CallVirtual;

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

void SmaaOutput::Draw(agl::DrawHolder& holder, SmaaInput& input) {
    constexpr usize kVirtual_Draw = 0;
    CallVirtual<void>("smaa_output_draw", kVirtual_Draw, this, &holder, &input);
}

void UpscaleNetwork::RunVariableLight(void* pCommands, const UpscaleArguments& arguments) {
    CALL_HOST(upscale, this, pCommands, &arguments);
}

void UpdateUpscaleSettings(RmScene& scene) { CallGame<void>(GAME_FUNCTION(ndsr_stage_settings), &scene); }

// ---- Bloom, depth of field and lens flares

bool BloomStage::IsWanted() { return CALL_HOST(is_bloom_wanted) != 0; }
bool DofStage::IsWanted() { return CALL_HOST(is_depth_of_field_wanted) != 0; }

void Bloom::DrawDebug(agl::DrawHolder& holder, u32 view, u32 kind, const agl::RenderBuffer& buffer) const {
    CallGame<void>(GAME_FUNCTION(bloom_debug_draw), this, &holder, view, kind, &buffer);
}

const LensFlare::Parameters& LensFlare::GetParameters() const {
    return *CallGame<const Parameters*>(GAME_FUNCTION(lens_flare_parameters), this);
}

// ---- Sky and fog

void ColorCopyPass::VolumeFog::Draw(agl::DrawHolder& holder, RmViewRecord& view, bool flag) {
    CallGame<void>(GAME_FUNCTION(volume_fog_draw), this, &holder, &view, flag ? 1u : 0u);
}

void DrawSkyModel(void* pDraw, agl::DrawHolder& holder, const void* pMatrix, void* pModel) {
    constexpr u32 kKind = 0;
    CallGame<void>(GAME_FUNCTION(sky_model_draw), pDraw, &holder, pMatrix, pModel, kKind);
}

void BakeSkyOnDemand(RmSkyGround& sky, agl::DrawHolder& holder, u32 viewSlot) {
    CallGame<void>(GAME_FUNCTION(sky_bake_on_demand_gate), &sky, &holder, viewSlot);
}

}  // namespace gsys
