#include "gsys/gsys_ModelComponent.h"
#include "gsys/gsys_Water.h"

namespace gsys {

namespace {

void SetFlag(u16& flags, u16 flag, bool on) { flags = static_cast<u16>(on ? flags | flag : flags & ~flag); }

void SetFromModel(WaterVolumeItem& item, const ModelControllerParams& params) {
    item.fogType = params.ints.Get(ControllerKey::WaterFogType, item.fogType);
    item.causticsRatio = params.floats.Get(ControllerKey::CausticsRatio, item.causticsRatio);
    if (const u8* pMain = params.bools.Find(ControllerKey::IsMainVolume)) SetFlag(item.flags, WaterVolumeItem::Flag_MainVolume, (*pMain & 1u) != 0);
    if (const u8* pFollow = params.bools.Find(ControllerKey::IsFollowMainVolumeHeight)) SetFlag(item.flags, WaterVolumeItem::Flag_FollowMainHeight, (*pFollow & 1u) != 0);
}

void SetFromActor(WaterVolumeItem& item, const agl::utl::BymlIter& params) {
    using agl::utl::BymlDict;
    BymlDict::TryGetInt(params, &item.fogType, "WaterFogType");
    BymlDict::TryGetFloat(params, &item.causticsRatio, "CausticsRatio");
    bool on = false;
    if (BymlDict::TryGetBool(params, &on, "IsMainVolume")) SetFlag(item.flags, WaterVolumeItem::Flag_MainVolume, on);
    if (BymlDict::TryGetBool(params, &on, "IsFollowMainVolumeHeight")) SetFlag(item.flags, WaterVolumeItem::Flag_FollowMainHeight, on);
}

void SetFogType(WaterVolumeItem& item, const ActorInfoSwitches& switches) {
    if (switches.waterFogType1 & 1u) {
        item.fogType = 1;
    } else if (switches.waterFogType4 & 1u) {
        item.fogType = 4;
    } else if (switches.waterFogType2 & 1u) {
        item.fogType = 2;
    } else if (switches.waterFogType3 == 1) {
        item.fogType = 3;
    }
}

}  // namespace

const ModelControllerParams& GetDefaultControllerParams() {
    static const ModelControllerParams s_Params;
    return s_Params;
}

void ResetWaterVolumeItem(WaterVolumeItem& item, s32 unk) {}
void FreeWaterVolumeItem(WaterVolumeItem& item) {}

void SetWaterVolumeItemParams(WaterVolumeItem& item) {
    item.fogType = 0;
    item.causticsRatio = 1.0f;
    item.flags &= static_cast<u16>(~(WaterVolumeItem::Flag_MainVolume | WaterVolumeItem::Flag_FollowMainHeight));

    const ActorInfoSwitches* pSwitches = nullptr;
    if (const ModelActor* pActor = static_cast<const ModelActor*>(item.pModelUnit)) {
        pSwitches = pActor->pResource->pRow;
        if (pActor->pModel && pActor->pModel->hasResource) {
            const ModelControllerParams* pParams = pActor->pModel->pController;
            SetFromModel(item, pParams ? *pParams : GetDefaultControllerParams());
        }
    } else {
        pSwitches = item.pSource->pInfo->pSwitches;
        SetFromActor(item, item.pSource->params);
    }
    if (pSwitches) SetFogType(item, *pSwitches);
}

}  // namespace gsys
