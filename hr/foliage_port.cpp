#include "engine/engine_Calls.h"
// The foliage dispatches through libs (foliage_port.h).
#include "foliage_port.h"
#include "stand_in.h"

#include <cstring>

#include "pass_draw_sink.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_Foliage.h"

namespace hr {

// libs' dispatches record into the game's command list (agl::record); hr has no list of its own for them
bool foliage_plan(const SceneInputs::FoliageStateInputs&, const Sharcb&, FoliagePlan& out, std::string& why) {
    out = {};
    why = "the foliage dispatches run in the game's frame only";
    return false;
}

}  // namespace hr

// The engine functions libs' foliage code calls (gsys_Foliage.h): the singletons, the binds into the plan's recorder
const gsys::FoliageSystem& gsys::GetFoliageSystem() {
    if (hr::t_translated_frame) return **static_cast<const gsys::FoliageSystem* const*>(engine::GetAddresses().pFoliageSystem);
    return *hr::g_foliage_singletons.system;
}
const gsys::FoliageFluidTexture& gsys::GetFoliageFluidTexture() { HR_STAND_IN(); return *hr::g_foliage_singletons.fluid; }
const gsys::FoliageDefaultTextures& gsys::GetFoliageDefaultTextures() { HR_STAND_IN(); return *hr::g_foliage_singletons.defaults; }
const gsys::SceneDepthResources& gsys::GetSceneDepthResources() { HR_STAND_IN(); return *hr::g_foliage_singletons.depth; }
const gsys::TiledCacheSettings& gsys::GetTiledCacheSettings() { HR_STAND_IN(); return *hr::g_foliage_singletons.tiled; }

void agl::ShaderProgram::BindTextureSampler(JobHolder&, s32 slot, const TextureSampler& sampler) const { HR_STAND_IN();
    if (hr::g_draw_sink) {
        const TextureData* pData = nullptr;   // (hr/pass_draw_sink.cpp's sampler: the texture data's address first)
        std::memcpy(&pData, &sampler, sizeof pData);
        return hr::g_draw_sink->texture_sampler(slot, pData);
    }
}
bool gsys::FoliageGatherQueryQueue::PushBack(FoliageGatherQuery* pQuery) {
    if (hr::t_translated_frame) return Push(pQuery);
    return true;   // (the readback of the queries is not run here)
}
gsys::FoliageGatherQuery* gsys::FoliageGatherQueryQueue::Pop() {
    if (hr::t_translated_frame) return TakeOldest();
    return nullptr;
}
