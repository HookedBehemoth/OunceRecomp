#include "gsys/gsys_ModelComponent.h"
#include "nn/util/util_Math.h"

#include <bit>
#include <cstring>
#include <limits>

#include "nn/util/util_Hash.h"

namespace gsys {

namespace {

constexpr s32 UserParamProbeSlot = 6;
constexpr s32 UserParamInstance = 7;
constexpr u16 MaterialSetPassBit2 = 1u << 2;
constexpr f32 WindEpsilon = 0x1p-23f;

/// Runs f on the actor's own model list, then on its children's
template <typename F>
void ForEachList(const ModelActor& actor, F f) {
    const ActorModel* pModel = actor.pModel;
    if (pModel == nullptr) return;
    if (ModelList* pList = pModel->GetList()) f(*pList, true);
    const ChildModelList* pChildren = pModel->pChildren;
    if (pChildren == nullptr || pChildren->ppLists == nullptr) return;
    for (s32 i = 0; i < pChildren->count; ++i) f(*pChildren->ppLists[i], false);
}

void SetUserParam(const ModelList& list, s32 index, const u32 (&words)[4], const ModelComponentEnv& env) {
    for (s32 i = 0; i < list.count; ++i) {
        SetupUnit* pUnit = list.pUnits[i].pSetup;
        if (pUnit == nullptr) continue;
        if (pUnit->AsModelUnit()) WriteShapeUserParam(list.pUnits[i], index, words, *env.pShapeMembers);
    }
}

void SetupLightTimeTable(ModelComponent& component) {
    u32 hash = 0;
    const u32* pHash = nullptr;
    const ActorModel* pModel = component.pActor->pModel;
    if (pModel && pModel->hasResource) {
        if (const char* const* ppKey = pModel->pController->strings.Find(ControllerKey::LightTimeTableParamKey)) {
            hash = nn::util::CalculateMurmur3Hash32(*ppKey, std::strlen(*ppKey), 0);
            pHash = &hash;
        }
    }
    ForEachList(*component.pActor, [&](ModelList& list, bool) { ApplyLightTimeTable(component, pHash, list); });
}

void SetupEnvRecord(ModelComponent& component, const ModelEnvBlock& block, const ModelComponentEnv& env) {
    if (block.record == ModelEnvBlock::NoRecord) return;
    const ModelEnvTable& table = *env.pTables[block.table == 0 ? 0 : 1];
    const u32 index = static_cast<u32>(block.record);
    ModelEnvRecord* pRecord = table.ppRecords[index < table.count ? index : 0];
    if (pRecord == nullptr) return;
    component.flags |= ModelComponentFlag::EnvRecord;
    component.envRecordSet = 1;
    component.flags120 |= ModelComponent::EnvChanged;
    component.envRecord = block.record;
    ForEachList(*component.pActor, [&](ModelList& list, bool own) {
        if (!own) return ApplyEnvRecord(*pRecord, list, env.pSetup);
        for (s32 i = 0; i < list.count; ++i) ApplyEnvRecord(*pRecord, *list.pUnits[i].pPass, env.pSetup);
    });
}

void SetupEnvBlock(ModelComponent& component, const ModelEnvBlock& block, const ModelComponentEnv& env) {
    SetupEnvRecord(component, block, env);
    const s32 lodMode = agl::utl::GetInheritedValue(block.pParam, &EnvBlockParam::lodMode, &EnvBlockParam::ownLodMode,
                                                    env.envParamType);
    const bool reset = IsEnvBlockMaterialReset(block, env.envParamType);
    ForEachList(*component.pActor, [&](ModelList& list, bool) {
        for (s32 i = 0; i < list.count; ++i) {
            SetupUnit& unit = *list.pUnits[i].pSetup;
            if (unit.pParams && unit.pParams->pInfo) unit.pParams->pInfo->envLodMode = lodMode;
            if (reset) SetModelVariantFlagAll(*unit.pMaterialSet, 0, 0, AllViews);
        }
    });
}

void SetupMaterialSwitch(const ModelComponent& component, const ModelControllerParams& params, const ModelComponentEnv& env) {
    const u8* pSwitch = params.bools.Find(ControllerKey::MaterialSwitch);
    if (pSwitch == nullptr) return;
    ForEachList(*component.pActor, [&](ModelList& list, bool own) {
        if (!own) return SetModelListSwitch(list, env.pSwitchParam, *pSwitch);
        for (s32 i = 0; i < list.count; ++i) {
            ModelUnit& unit = *list.pUnits[i].pModel;
            SetModelUnitMaterialParamByName(unit, unit.materialCount, *pSwitch ? 1.0f : 0.0f, env.pSwitchParam);
        }
    });
}

/// The controller's instance parameters and LOD coefficients, 1 without a controller
void SetupInstanceParams(ModelComponent& component, const ModelControllerParams* pParams, const ModelComponentEnv& env) {
    const auto get = [&](u32 key) { return pParams ? pParams->floats.Get(key, 1.0f) : 1.0f; };
    u32 words[4];
    for (s32 i = 0; i < 4; ++i) words[i] = std::bit_cast<u32>(get(ControllerKey::GeneralInstanceParam[i]));
    const f32 startCoefficient = get(ControllerKey::LodStartDistCoef);
    const f32 maxLevelScale = get(ControllerKey::LodMaxLevelDistScale);
    ForEachList(*component.pActor, [&](ModelList& list, bool) {
        SetUserParam(list, UserParamInstance, words, env);
        for (s32 i = 0; i < list.count; ++i) {
            SetupUnit& unit = *list.pUnits[i].pSetup;
            if (unit.pParams && unit.pParams->pInfo) {
                ModelInfo& info = *unit.pParams->pInfo;
                info.startCoefficient = startCoefficient;
                info.maxLevelScale = maxLevelScale;
                info.flags |= ModelInfoFlag::ControllerCoefficients;
            }
            if (unit.pMaterialSet->passFlagsAny & MaterialSetPassBit2) component.flags |= ModelComponentFlag::MaterialSetBit2;
            WriteModelLodTables(*env.pManager, unit);
        }
    });
}

void SetupProbePoint(ModelComponent& component, const ModelComponentEnv& env) {
    if (component.probeSlot != ModelComponent::NoProbeSlot) return;
    component.probeSlot = env.pProbePoints->AllocPoint();
    const u32 words[4] = {static_cast<u32>(component.probeSlot), 0, 0, 0};
    ForEachList(*component.pActor, [&](ModelList& list, bool) { SetUserParam(list, UserParamProbeSlot, words, env); });

    f32 point[4] = {};
    const ActorModel& model = *component.pActor->pModel;
    if (IsProbePointFromModel() || model.probePointFromModel) {
        if (ModelList* pList = model.GetList()) {
            PrepareModelPoint(*pList);
            if (pList->pPoint) {
                for (s32 i = 0; i < 3; ++i) point[i] = pList->pPoint[i];
            } else {
                CalcModelPoint(*pList, point);
            }
        }
    } else {
        component.pActor->CalcBoxCenter(point);
    }
    env.pProbePoints->SetPoint(component.probeSlot, point);
}

}  // namespace

void ModelActor::CalcBoxCenter(f32 out[3]) const {
    f32 center[3];
    for (s32 i = 0; i < 3; ++i) center[i] = (boxMax[i] + boxMin[i]) * 0.5f;
    for (s32 i = 0; i < 3; ++i) {
        out[i] = translation[i] + rows[i][0] * center[0] + rows[i][1] * center[1] + rows[i][2] * center[2];
    }
}

void UpdateModelComponent(ModelComponent& component, const ModelComponentEnv& env) {
    ModelActor& actor = *component.pActor;
    SetupLightTimeTable(component);
    if (component.flags & ModelComponentFlag::WaterVolume0) RegisterWaterVolumeModel(*env.pWaterVolumes, actor, 0);
    if (component.flags & ModelComponentFlag::WaterVolume1) RegisterWaterVolumeModel(*env.pWaterVolumes, actor, 1);
    if (actor.pModel && actor.pModel->pEnv) SetupEnvBlock(component, *actor.pModel->pEnv, env);

    const ModelControllerParams* pParams = actor.pModel && actor.pModel->hasResource ? actor.pModel->pController : nullptr;
    if (pParams) SetupMaterialSwitch(component, *pParams, env);
    SetupInstanceParams(component, pParams, env);
    SetupProbePoint(component, env);

    static constexpr f32 Zero[3] = {0.0f, 0.0f, 0.0f};
    static constexpr f32 UnitBox[6] = {-1.0f, -1.0f, -1.0f, 1.0f, 1.0f, 1.0f};
    ForEachList(actor, [&](ModelList& list, bool) {
        WriteModelListScale(list, *env.pShapeMembers);
        WriteModelListParams(list, Zero, 0.0f, *env.pShapeMembers);
        WriteModelListBounds(list, UnitBox, Zero, *env.pShapeMembers);
    });
}

WindVector WindVector::None() { return {std::numeric_limits<f32>::quiet_NaN(), 0.0f, 0.0f}; }

bool WindVector::IsNone() const { return nn::util::math::isnan(x); }

f32 WindVector::CalcLength() const { return IsNone() ? 0.0f : nn::util::math::sqrt(x * x + y * y + z * z); }

void WindVector::Add(const WindVector& wind) {
    if (IsNone()) {
        *this = wind.IsNone() ? WindVector{0.0f, 0.0f, 0.0f} : wind;
        return;
    }
    x += (wind.x - x) * 0.5f;
    y += (wind.y - y) * 0.5f;
    z += (wind.z - z) * 0.5f;
}

void UpdateModelWind(const ModelWindInput& input, const WindVector& wind, ModelWindState& state) {
    if (input.pList == nullptr) return;
    f32 ratio = agl::utl::GetInheritedValue(input.pParam, &ChemicalParam::globalWindAffectRatio,
                                            &ChemicalParam::ownGlobalWindAffectRatio, input.paramType) *
                input.ratioScale;
    f32 strength = wind.CalcLength();
    if (input.noWind) ratio = strength = 0.0f;

    const auto update = [&](f32& current, f32 value, const char* pParam) {
        if (!nn::util::math::isnan(current) && nn::util::math::fabs(current - value) <= WindEpsilon) return;
        for (s32 i = 0; i < input.pList->count; ++i) {
            ModelUnit& unit = *input.pList->pUnits[i].pModel;
            SetModelUnitMaterialParamByName(unit, unit.materialCount, value, pParam);
        }
        current = value;
    };
    update(state.ratio, ratio, input.pRatioParam);
    update(state.strength, strength, input.pStrengthParam);
}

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
