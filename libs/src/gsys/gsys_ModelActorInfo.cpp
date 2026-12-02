#include "gsys/gsys_ModelActorInfo.h"

#include <cmath>

namespace gsys {

void SetModelActorInfo(PassUnit& unit) {
    ModelInfo& info = *unit.pInfo;
    info.flags &= ~ModelInfoFlag::ActorFlags;
    const ActorInfoRecord* pRecord = unit.pActorInfo;
    if (pRecord == nullptr) {
        if (info.pActorName[0] == '\0') return;
        pRecord = FindActorInfo(info.pActorName);
        if (pRecord == nullptr) return;
    }
    if (info.pActorName[0] == '\0') info.pActorName = pRecord->name;

    const ActorInfoValues* pValues = pRecord->pValues;
    info.displayRadius = pValues ? pValues->displayRadius : -1.0f;
    if (pValues) {
        f32 lengthSquared = 0.0f;
        for (s32 i = 0; i < 3; ++i) {
            const f32 half = (pValues->boxMax[i] - pValues->boxMin[i]) * 0.5f;
            lengthSquared += half * half;
        }
        if (lengthSquared > 0.0f) info.halfDiagonal = std::sqrt(lengthSquared);
    }

    info.flags |= ModelInfoFlag::LodTables;
    if (const ActorInfoSwitches* pSwitches = pRecord->pSwitches) {
        if (pSwitches->flags71 & 1u) {
            info.flags |= ModelInfoFlag::Actor14 | ModelInfoFlag::MaterialState24;
        } else if (pSwitches->shadowAlpha == 1) {
            info.flags |= ModelInfoFlag::ShadowAlpha | ModelInfoFlag::MaterialState24;
        }
        if (pSwitches->bakeCaster == 1) info.flags |= ModelInfoFlag::BakeCaster;
        if (pSwitches->farActor == 1) info.flags |= ModelInfoFlag::FarActor;
        if (pSwitches->forceIndoor == 1) info.flags |= ModelInfoFlag::ForceIndoor;
        if (pSwitches->forceOutdoor == 1) info.flags |= ModelInfoFlag::ForceOutdoor;
        if (pSwitches->noLodTables == 1) info.flags |= ModelInfoFlag::NoLodTables;
        if (pSwitches->forceDepthShadow == 1) info.flags |= ModelInfoFlag::ForceDepthShadow;
    }
    info.flags |= ModelInfoFlag::HasActorSwitches;
}

}  // namespace gsys
