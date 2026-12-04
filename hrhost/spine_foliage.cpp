// The entries of the foliage (hr_host.h), and what its code asks of the game
#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "engine/engine_Virtual.h"
#include "gsys/gsys_EnvBlendType.h"
#include "gsys/gsys_Foliage.h"
#include "gsys/gsys_FrameTimer.h"
#include "gsys/gsys_ModelViews.h"
#include "hr_host.h"
#include "sead/sead_Random.h"

#define SPINE_ENTRY extern "C" __attribute__((visibility("default")))

namespace {
constexpr usize kVirtual_Update = 10;
constexpr usize kVirtual_Wind = 41;
}  // namespace

namespace gsys {

void FoliageCtxObject::Update(u32 viewIndex) {
    if (engine::IsCheckRepeat() == 0) engine::CallVirtual<void>("foliage_object_update", kVirtual_Update, this, viewIndex);
}
const nn::util::Float4& FoliageWindSource::GetWind(s32 index) const {
    return *static_cast<const nn::util::Float4*>(engine::CallVirtual<const void*>("wind_source_wind", kVirtual_Wind, this, index));
}
bool GetGameDataBool(const NamedFlagTable& table, bool* pOut, u32 hash) {
    u8 out = *pOut ? 1 : 0;
    const bool found = (engine::GetCalls().game_data_bool(&table, &out, hash) & 1) != 0;
    *pOut = out != 0;
    return found;
}
const f32* GetEnvValue(const void* pValue) {
    return &agl::utl::GetInheritedValue(static_cast<const WmGlobalParam*>(pValue), &WmGlobalParam::foliageValue,
                                        &WmGlobalParam::ownFoliageValue, WmGlobalParamTypeId);
}
u64 GetCurrentEnvValueKey() { return 0; }   // (the one name is the game's: FindEnvValue)
const void* FindEnvValue(const u64*) { return engine::GetCalls().wm_global_param(); }

}  // namespace gsys

SPINE_ENTRY void hr_host_spine_foliage_frame_begin(void* context, const void* views, int32_t count) {
    const engine::Addresses& addresses = engine::GetAddresses();
    static_cast<gsys::FoliageCullContext*>(context)->BeginFrame(
        **static_cast<const gsys::FoliageSystem* const*>(addresses.pFoliageSystem),
        **static_cast<const gsys::FrameTimer* const*>(addresses.pFrameTimer), **static_cast<sead::Random* const*>(addresses.pRandom),
        static_cast<const gsys::ModelView*>(views), count);
}
