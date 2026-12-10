// The functions outside libs that its post effects and sky still call: the game's, and the host program's
#include "game_call.h"
#include "game_functions.h"
#include "game_ndsr.h"
#include "ounce/ounce_Upscale.h"
#include "gsys/gsys_PostStage.h"
#include "gsys/gsys_SkyTables.h"
#include "gsys/gsys_Smaa.h"

namespace gsys {

// ---- Anti-aliasing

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

// ---- the networks the game builds

extern "C" void hos_log(const char* fmt, ...);   // (runtime/hos.h)

gsys::UpscaleNetwork* hrhost::BuildUpscaleNetwork(
    NdsrRatios* pRatios, NdsrWord w1, NdsrWord w2, NdsrWord w3, NdsrWord w4, NdsrWord memory,
    engine::Original<gsys::UpscaleNetwork*(NdsrRatios*, NdsrWord, NdsrWord, NdsrWord, NdsrWord, NdsrWord)> original) {
    gsys::UpscaleNetwork* pNetwork = original(pRatios, w1, w2, w3, w4, memory);
    static int s_Count;
    const u32 index = pNetwork->kindBits >> 4;
    const u32 count = pRatios->count;
    const f32* r = pRatios->ratios;
    hos_log("ndsr: network %d (kind %u, byte %#x): %u ratios: %.3f %.3f %.3f %.3f %.3f %.3f", s_Count++,
            index < gsys::UpscaleNetwork::KindCount ? static_cast<u32>(pNetwork->GetKind()) : 99u, pNetwork->kindBits, count,
            r[0], count > 1 ? r[1] : 0.0f, count > 2 ? r[2] : 0.0f, count > 3 ? r[3] : 0.0f, count > 4 ? r[4] : 0.0f,
            count > 5 ? r[5] : 0.0f);
    return pNetwork;
}
