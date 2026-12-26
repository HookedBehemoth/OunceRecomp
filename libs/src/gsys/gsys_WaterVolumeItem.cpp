#include "gsys/gsys_ModelUnit.h"
#include "gsys/gsys_Water.h"

namespace gsys {

namespace {

void SetFlag(WaterVolumeItemFlag& flags, WaterVolumeItemFlag flag, bool on) { flags = on ? flags | flag : flags & ~flag; }

void SetFromActor(WaterVolumeItem& item, const agl::utl::BymlIter& params) {
    using agl::utl::BymlDict;
    BymlDict::TryGetInt(params, &item.fogType, "WaterFogType");
    BymlDict::TryGetFloat(params, &item.causticsRatio, "CausticsRatio");
    bool on = false;
    if (BymlDict::TryGetBool(params, &on, "IsMainVolume")) SetFlag(item.flags, WaterVolumeItemFlag::MainVolume, on);
    if (BymlDict::TryGetBool(params, &on, "IsFollowMainVolumeHeight")) SetFlag(item.flags, WaterVolumeItemFlag::FollowMainHeight, on);
}

void SetFogType(WaterVolumeItem& item, const ActorInfoSwitches& switches) {
    if (switches.isWaterFogTypeFairyFountain & 1u) {
        item.fogType = 1;
    } else if (switches.isWaterFogTypeFishing & 1u) {
        item.fogType = 4;
    } else if (switches.isWaterFogTypeMisc0 & 1u) {
        item.fogType = 2;
    } else if (switches.isWaterFogTypeMisc1 == 1) {
        item.fogType = 3;
    }
}

}  // namespace

void ResetWaterVolumeItem(WaterVolumeItem& item, s32 unk) {}
void FreeWaterVolumeItem(WaterVolumeItem& item) {}

void SetWaterVolumeItemParams(WaterVolumeItem& item) {
    item.fogType = 0;
    item.causticsRatio = 1.0f;
    item.flags = item.flags & ~(WaterVolumeItemFlag::MainVolume | WaterVolumeItemFlag::FollowMainHeight);

    SetFromActor(item, item.pSource->params);
    const ActorInfoSwitches* pSwitches = item.pSource->pInfo->pSwitches;
    if (pSwitches) SetFogType(item, *pSwitches);
}

}  // namespace gsys
