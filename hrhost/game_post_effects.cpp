// The functions outside libs that its post effects and sky still call: the game's, and the host program's
#include "game_call.h"
#include "game_functions.h"
#include "ounce/ounce_Upscale.h"
#include "gsys/gsys_PostStage.h"
#include "gsys/gsys_SkyTables.h"
#include "gsys/gsys_Smaa.h"

using hrhost::CallVirtual;

namespace gsys {

// ---- Anti-aliasing

void SmaaOutput::Draw(agl::DrawHolder& holder, SmaaInput& input) {
    constexpr usize kVirtual_Draw = 0;
    CallVirtual<void>("smaa_output_draw", kVirtual_Draw, this, &holder, &input);
}

void UpscaleNetwork::RunVariableLight(void* pCommands, const UpscaleArguments& arguments) {
    if (hos_upscaler_get() == HOS_UPSCALER_GAME) {
        hrhost::guest::RunUpscaleNetworkLight(this, pCommands, arguments);
    } else {
        ounce::UpscaleFromBlock(pCommands, &arguments);
    }
}

// ---- Bloom, depth of field and lens flares

bool BloomStage::IsWanted() { return CALL_HOST(is_bloom_wanted) != 0; }
bool DofStage::IsWanted() { return CALL_HOST(is_depth_of_field_wanted) != 0; }

// ---- Sky and fog

void DrawSkyModel(void* pDraw, agl::DrawHolder& holder, const void* pMatrix, void* pModel) {
    constexpr u32 kKind = 0;
    hrhost::guest::DrawSkyModel(pDraw, holder, pMatrix, pModel, kKind);
}

}  // namespace gsys
