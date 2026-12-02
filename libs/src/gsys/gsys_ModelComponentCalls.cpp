#include "gsys/gsys_ModelComponent.h"

namespace gsys {

namespace {

void SetEnvRatio(ModelComponent& component, f32 ratio, u32 flag) {
    component.flags |= ModelComponentFlag::EnvRatio | flag;
    if (component.envRatio == ratio) return;
    component.envRatio = ratio;
    component.flags120 |= ModelComponent::EnvRatioChanged;
}

}  // namespace

void ApplyLightTimeTable(ModelComponent& component, const u32* pKeyHash, ModelList& list) {
    for (s32 i = 0; i < list.count; ++i) {
        const ModelListUnit& unit = list.pUnits[i];
        const u32 flags = unit.pSetup->pParams->pInfo->flags;
        if (flags & ModelInfoFlag::LightTimeTable) {
            component.flags |= ModelComponentFlag::LightTimeTable;
            if (pKeyHash) {
                for (ModelListNode* pNode = unit.pNodes; pNode; pNode = pNode->pNext) pNode->lightTimeKey = *pKeyHash;
            }
        }
        if (flags & ModelInfoFlag::ShadowAlpha) SetEnvRatio(component, 0.0f, ModelComponentFlag::EnvRatioZero);
        if (flags & ModelInfoFlag::Actor14) SetEnvRatio(component, 1.0f, ModelComponentFlag::EnvRatioOne);
        if (flags & ModelInfoFlag::WaterBehave) component.flags |= ModelComponentFlag::WaterVolume0;
        if (flags & ModelInfoFlag::WaterVolume) component.flags |= ModelComponentFlag::WaterVolume1;
    }
}

bool IsEnvBlockMaterialReset(const ModelEnvBlock& env, const agl::utl::ParameterTypeId& type) {
    const u8 never = agl::utl::GetInheritedValue(env.pParam, &EnvBlockParam::noMaterialReset, &EnvBlockParam::ownNoMaterialReset, type);
    if (never & 1u) return false;
    return agl::utl::GetInheritedValue(env.pParam, &EnvBlockParam::materialReset, &EnvBlockParam::ownMaterialReset, type) & 1u;
}

bool IsProbePointFromModel() {
    const ProbePointSceneList* pList = GetProbePointSceneList();
    if (pList == nullptr || pList->ppScenes == nullptr || pList->count < 1) return false;
    if (pList->current >= static_cast<u32>(pList->count)) return false;
    const ProbePointScene* pScene = pList->ppScenes[pList->current];
    return pScene != nullptr && pScene->unk254 == 1;
}

}  // namespace gsys
