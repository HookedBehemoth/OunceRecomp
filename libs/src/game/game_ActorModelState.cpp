#include "game/game_ActorModelState.h"

#include <cmath>
#include <cstring>

#include "agl/agl_Parameter.h"
#include "engine/engine_Calls.h"
#include "game/game_ActorModelCalc.h"
#include "game/game_ActorModelUnits.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_EnvViewBlocks.h"
#include "gsys/gsys_FrameTimer.h"
#include "gsys/gsys_LightProbePoints.h"
#include "gsys/gsys_LocalShadow.h"
#include "gsys/gsys_ModelGroup.h"
#include "gsys/gsys_View.h"
#include "nn/os/os_Atomic.h"
#include "nn/util/util_Hash.h"
#include "nn/util/util_Math.h"
#include "settings/SpecialFxParm.h"

namespace game {

namespace {

using nn::util::Float3;
using nn::util::Float4;
using nn::util::HasAny;
using nn::util::math::fma;
using Flag = ActorFadeModelFlag;
using State = ActorFadeModelState;
using Part = ActorModelPart;

constexpr f32 DefaultShownStep = 1.0f / 6.0f;

// The hashes of the controller's values the step looks at (their names are not known)
constexpr u32 BoolState24 = 0xbe91983c;
constexpr u32 IntProbePlace = 0x5e2cb54b;

constexpr u32 GetPartBit(Part part) { return 1u << static_cast<u32>(part); }

/// How ActorFadeModel::shownKindAlpha moves to its target, by the shown kind
enum class ShownKindMove : u32 {
    ByStep = 0,     // by the model's step
    ByHalf = 1,     // by half in a frame
    AtOnce = 2,
};
struct ShownKindRow {
    ShownKindMove move;
    f32 target;
};
constexpr ShownKindRow ShownKinds[] = {
    {ShownKindMove::ByStep, 1.0f},
    {ShownKindMove::ByStep, 0.2f},
    {ShownKindMove::AtOnce, 0.2f},
    {ShownKindMove::ByHalf, 1e-5f},
    {ShownKindMove::AtOnce, 1e-5f},
};
constexpr u8 FirstTranslucentKind = 3;   // it and the next are drawn as translucent

f32 Saturate(f32 value) {
    const f32 upper = value <= 1.0f ? value : 1.0f;
    return 0.0f <= value ? upper : 0.0f;
}

/// Toward the target by the step, and no further
f32 Approach(f32 value, f32 target, f32 step) {
    if (value < target) {
        const f32 next = step + value;
        return value <= next && next < target ? next : target;
    }
    if (value > target) {
        const f32 next = value - step;
        return next <= value && target < next ? next : target;
    }
    return target;
}

/// A new value, the flag set when it is another
template <typename T>
void Set(ActorFadeModel& model, T& value, const T& next, Flag flag) {
    if (value == next) return;
    value = next;
    model.flags |= flag;
}
void Set(ActorFadeModel& model, Float4& value, const Float4& next, Flag flag) {
    if (value.x == next.x && value.y == next.y && value.z == next.z && value.w == next.w) return;
    value = next;
    model.flags |= flag;
}

gsys::ModelGroup* GetOwnGroup(const ActorFadeModel& model) {
    const ActorFadeModelHolder* pHolder = model.pActor->pModelHolder;
    return pHolder != nullptr && pHolder->pModelSource != nullptr ? pHolder->pModelSource->GetGroup() : nullptr;
}

/// f(group) of the actor's own group and of those of its walk list
template <typename F>
void ForEachGroup(const ActorFadeModel& model, F f) {
    if (gsys::ModelGroup* pGroup = GetOwnGroup(model)) f(*pGroup);
    const ActorFadeModelHolder* pHolder = model.pActor->pModelHolder;
    const ActorWalkList* pWalkList = pHolder != nullptr ? pHolder->pWalkList : nullptr;
    if (pWalkList == nullptr || pWalkList->pEntries == nullptr) return;
    const s32 count = pWalkList->count;
    for (s32 i = 0; i < count; ++i) f(*pWalkList->pEntries[i].pGroup);
}

bool HasGroup(const ActorFadeModel& model) {
    if (GetOwnGroup(model) != nullptr) return true;
    const ActorWalkList* pWalkList = model.pActor->pModelHolder->pWalkList;
    if (pWalkList == nullptr || pWalkList->pEntries == nullptr) return false;
    for (s32 i = 0; i < pWalkList->count; ++i) {
        if (pWalkList->pEntries[i].pGroup != nullptr) return true;
    }
    return false;
}

/// The model of the link's actor, or null
ActorFadeModel* GetLinkedModel(const ProcLink& link) {
    const ProcHandle handle(link, engine::MakeTypeObject(pActorType, pActorTypeVtable));
    const auto* pActor = reinterpret_cast<const ActorFadeOwner*>(handle.GetProc());
    return pActor != nullptr && pActor->pModelHolder != nullptr ? pActor->pModelHolder->pModel : nullptr;
}

/// Whether the actor is awake with its models listed
bool IsWalkingAwake(const ActorFadeOwner& actor) { return (actor.request & 0x1fff000) == 0x1ff0000; }

gsys::LocalShadowManager& GetShadowManager(const ActorFadeModel& model, const gsys::RmScene& scene) {
    const ActorFadeModelHolder* pHolder = model.pActor->pModelHolder;
    const ActorLocalShadow* pShadow = pHolder != nullptr ? pHolder->pLocalShadow : nullptr;
    return pShadow != nullptr && pShadow->isSecond != 0 ? *scene.pSecondLocalShadow : *scene.pLocalShadow;
}

/// The light of the slot the model has in the local shadow, or null
gsys::LocalShadowLight* GetShadowLight(const ActorFadeModel& model, const gsys::LocalShadowManager& manager) {
    if (model.shadowLight == ActorFadeModel::NoIndex) return nullptr;
    const u32 slot = static_cast<u32>(model.shadowLight);
    return manager.pSlots[slot < manager.slotCount ? slot : 0].pLight;
}

// ---- The fade --------------------------------------------------------------------------------------------------------

/// Whether the parameters name the material
bool IsNamedMaterial(const ActiveCameraAlphaParam& param, const char* pName) {
    for (const agl::utl::ParamValues* pList = &param.MaterialName(); pList != nullptr; pList = pList->pParent) {
        const auto* ppNames = static_cast<const char* const*>(pList->pElements);
        for (s32 i = 0; i < pList->ownCount; ++i) {
            if (std::strcmp(ppNames[i], pName) == 0) return true;
        }
    }
    return false;
}

void SetUnitGroupId(const gsys::ModelUnit& unit, u16 groupId) {
    gsys::PassMaterialSet& set = *unit.pMaterialSet;
    for (u32 i = 0; i < set.materialCount; ++i) set.pMaterials[i].groupId = groupId;
}

sead::BufferedSafeString& GetEyeOuterName(gsys::ModelUnit& unit) {
    return static_cast<gsys::EyeOuterUnit&>(static_cast<gsys::ModelUnitBase&>(unit)).name;
}

/// The outer eye of the model while it fades, from the scene's pool
void FadeEyeOuter(ActorFadeModel& model, bool isFading, f32 alpha) {
    gsys::EyeOuterPool& pool = gsys::s_pEnvPlayer->pScene->eyeOuters;
    if (!(alpha < 1.0f)) {
        if (model.eyeOuter == gsys::EyeOuterPool::NoEntry) return;
        gsys::ModelUnit& unit = *pool.GetEntry(model.eyeOuter).pUnit;
        unit.viewMask = 0;
        SetUnitGroupId(unit, 0);
        GetEyeOuterName(unit).clear();
        unit.pSphere = unit.inlineSphere;
        pool.GiveBack(model.eyeOuter);
        model.eyeOuter = gsys::EyeOuterPool::NoEntry;
        return;
    }
    if (model.eyeOuter == gsys::EyeOuterPool::NoEntry) {
        model.eyeOuter = pool.Take();
        if (model.eyeOuter == gsys::EyeOuterPool::NoEntry) return;
        gsys::ModelUnit& unit = *pool.GetEntry(model.eyeOuter).pUnit;
        SetUnitGroupId(unit, model.materialGroupId);
        unit.viewMask = 0;
        GetEyeOuterName(unit).format("%s_EyeOuter", model.pActor->pName);
        const gsys::ModelGroup& group = *GetOwnGroup(model);
        if (const gsys::ModelUnit* pFirst = group.ppHeads[0]->pUnit) {
            unit.pSphere = pFirst->pSphere != nullptr ? pFirst->pSphere : unit.inlineSphere;
        }
        gsys::OrderEyeOuter(unit, group);
    }
    gsys::ModelUnit& unit = *pool.GetEntry(model.eyeOuter).pUnit;
    const s32 count = unit.GetMaterialCount();
    for (s32 i = 0; i < count; ++i) gsys::SetModelMaterialFade(unit, i, isFading, Saturate(alpha));
    unit.viewMask = ~0u;
}

/// All that fades the model
f32 GetAlpha(const ActorFadeModel& model) {
    return (model.shownMax * model.alphaScale) * (model.shownKindAlpha * model.alpha) * model.glassTruthRatio;
}

/// The model's alpha to its materials
void WriteFade(ActorFadeModel& model) {
    constexpr u8 NoActorFade = 1u << 3;   // ModelManager::flags198
    gsys::ModelManager& manager = *gsys::s_pEnvPlayer->pModelManager;
    const f32 baseAlpha = model.shownMax * model.alphaScale * model.shownKindAlpha;
    const f32 alpha = GetAlpha(model);
    const bool isFading = !HasAny(model.state, State::NoFade) && (HasAny(model.state, State::FadesWhole) || model.shownMax < 1.0f);

    const ActorFadeModelHolder* pHolder = model.pActor->pModelHolder;
    if (pHolder != nullptr && pHolder->pFade != nullptr) {
        const ActiveCameraAlphaParam& param = *GetActorModelFadeParam(*pHolder->pFade);
        if (param.IsMaterialSpecified()) {
            ForEachGroup(model, [&](gsys::ModelGroup& group) {
                group.ForEachHead([&](gsys::ModelUnit& unit) {
                    const s32 count = unit.GetMaterialCount();
                    for (s32 i = 0; i < count; ++i) {
                        const bool isNamed = IsNamedMaterial(param, unit.GetMaterialName(i));
                        gsys::SetModelMaterialFade(unit, i, false, isNamed ? alpha : baseAlpha);
                    }
                });
                group.SetMaterialGroupId(model.materialGroupId);
            });
            return;
        }
    }

    const bool isTranslucent = model.shownKind == FirstTranslucentKind || model.shownKind == FirstTranslucentKind + 1;
    ForEachGroup(model, [&](gsys::ModelGroup& group) {
        if ((manager.flags198 & NoActorFade) == 0) group.SetFade(isFading, Saturate(alpha));
        group.SetTranslucent(manager, isTranslucent);
        group.SetMaterialGroupId(model.materialGroupId);
    });
    if (HasAny(model.state, State::EyeOuter)) FadeEyeOuter(model, isFading, alpha);
}

// ---- The step --------------------------------------------------------------------------------------------------------

/// The LOD changes other parts of the game asked for
void TakePending(ActorFadeModel& model) {
    const auto take = [&](ActorFadeModelPending bit) {
        if (!HasAny(model.pending, bit)) return false;
        nn::os::AtomicRef<u32>(reinterpret_cast<u32&>(model.pending)).fetch_and(~nn::util::ToUnderlying(bit));
        return true;
    };
    if (take(ActorFadeModelPending::RaiseLod) && HasAny(model.state, State::RaisesLod)) {
        ForEachGroup(model, [](gsys::ModelGroup& group) { group.RaiseStartLod(0); });
    }
    if (take(ActorFadeModelPending::ForceLod)) {
        model.state |= State::ForcedLod;
        ForEachGroup(model, [&](gsys::ModelGroup& group) { group.SetForcedLod(model.forcedLod); });
    }
    if (take(ActorFadeModelPending::ResetLod)) {
        take(ActorFadeModelPending::RaiseLod);
        if (take(ActorFadeModelPending::ForceLod)) model.forcedLod = ActorFadeModel::NoForcedLod;
        if (HasAny(model.state, State::RaisesLod | State::ForcedLod)) {
            ForEachGroup(model, [&](gsys::ModelGroup& group) {
                if (HasAny(model.state, State::RaisesLod)) group.RaiseStartLod(1);
                group.SetForcedLod(ActorFadeModel::NoForcedLod);
            });
            model.state &= ~State::ForcedLod;
        }
    }
}

void SetTimeLights(ActorFadeModel& model, bool isOn) {
    if (HasAny(model.state, State::TimeLightsOff) != isOn) return;
    if (!isOn && !HasAny(model.state, State::TimeLights)) return;
    ForEachGroup(model, [&](gsys::ModelGroup& group) { group.SetTimeLights(isOn); });
    model.state = isOn ? model.state & ~State::TimeLightsOff : model.state | State::TimeLightsOff;
}

/// The means of the actor's bodies' wetness
void TakeWetness(ActorFadeModel& model, const ActorWetness& wetness) {
    constexpr s32 ParamSize = 4;
    constexpr s32 ValueCount = ParamSize * ActorFadeModel::WetParamCount;
    f32 rain = 0.0f;
    f32 water[ValueCount] = {};
    const ActorFadeModelHolder* pHolder = wetness.pActor->pModelHolder;
    if (pHolder != nullptr && pHolder->pPhysicsBodies != nullptr) {
        s32 count = 0;
        for (const ActorPhysicsBodies::Item* pItem : pHolder->pPhysicsBodies->items) {
            const ActorBodySet& set = *pItem->pBodies;
            if (!set.IsWet()) continue;
            const ActorBodySet::Wetness& values = set.GetWetness();
            rain = values.rain + rain;
            for (s32 i = 0; i < ValueCount; ++i) {
                water[i] = values.water[i < ActorBodySet::WaterCount ? i : ActorBodySet::WaterCount - 1] + water[i];
            }
            ++count;
        }
        if (count > 0) {
            rain /= static_cast<f32>(count);
            for (f32& value : water) value /= static_cast<f32>(count);
        }
    }
    Set(model, model.rainWetRatio, rain, Flag::RainWetChanged);
    for (s32 i = 0; i < ActorFadeModel::WetParamCount; ++i) {
        const f32* p = water + ParamSize * i;
        Set(model, model.waterWet[i], Float4{p[0], p[1], p[2], p[3]}, Flag::WaterWetChanged);
    }
}

/// The parts the model takes over from the linked actor's model: those that changed there, or all
void Inherit(ActorFadeModel& model, const ActorFadeModel& other) {
    const bool takesAll = HasAny(model.flags, Flag::TakesAll) || HasAny(model.state, State::TakesAll);
    if (other.written == 0 && !takesAll) return;
    const auto takes = [&](Part part) {
        return (model.inheritedParts & GetPartBit(part)) != 0 && (takesAll || (other.written & GetPartBit(part)) != 0);
    };
    if (takes(Part::Hidden)) Set(model, model.hiddenBits, other.hiddenBits, Flag::HiddenChanged);
    if (takes(Part::BlendColorA)) Set(model, model.blendColorA, other.blendColorA, Flag::BlendColorAChanged);
    if (takes(Part::Unk74)) Set(model, model.unk74, other.unk74, Flag::Unk74Changed);
    if (takes(Part::Casts)) Set(model, model.isCaster, other.isCaster, Flag::CastsChanged);
    if (takes(Part::BlendColorB)) Set(model, model.blendColorB, other.blendColorB, Flag::BlendColorBChanged);
    if (takes(Part::Alpha) || takes(Part::ShownMax) || takes(Part::ShownKind)) model.materialGroupId = other.materialGroupId;
    if (takes(Part::Alpha)) {
        Set(model, model.alphaScale, other.alphaScale, Flag::AlphaChanged);
        Set(model, model.alpha, other.alpha, Flag::AlphaChanged);
    }
    if (takes(Part::ShownKind)) {
        model.shownKind = other.shownKind;
        model.flags |= Flag::KindChanged;
    }
    if (takes(Part::ShownMax) && (HasAny(other.flags, Flag::ShownMaxOnly) || other.shownMax < 1.0f ||
                                  (!HasAny(model.state, State::NoShownStep) && HasAny(model.state, State::TakesAll)))) {
        Set(model, model.shownMax, other.shownMax, Flag::ShownMaxChanged);
        model.state &= ~State::NoShownStep;
    }
    if (takes(Part::FirstView)) Set(model, model.isInFirstView, other.isInFirstView, Flag::FirstViewChanged);
    if (takes(Part::Shown)) {
        Set(model, model.unk84, other.unk84, Flag::ShownChanged);
        SetActorModelShown(model, other.shown);
    }
    if (takes(Part::Damage)) {
        model.unk90 = other.unk90;
        model.damageRatio = other.damageRatio;
        model.flags |= Flag::DamageChanged;
    }
    if (takes(Part::Stun)) {
        model.unk94 = other.unk94;
        model.stunRatio = other.stunRatio;
        model.flags |= Flag::StunChanged;
    }
    if (takes(Part::ShadowLight) && !HasAny(model.state, State::OwnShadowLight)) {
        model.usesShadowLight = other.usesShadowLight;
        model.shadowLight = other.shadowLight;
        model.flags |= Flag::ShadowLightChanged;
    }
    if (takes(Part::SmallView)) {
        model.smallViewSubIndex = other.smallViewSubIndex;
        model.isInSmallView = other.isInSmallView;
        model.isInSmallViewOnly = other.isInSmallViewOnly;
        model.flags |= Flag::SmallViewChanged;
    }
    if (takes(Part::Petrified)) Set(model, model.petrifiedRatio, other.petrifiedRatio, Flag::PetrifiedChanged);
    if (takes(Part::Erosion)) Set(model, model.erosionRatio, other.erosionRatio, Flag::ErosionChanged);
    if (takes(Part::RainWet)) Set(model, model.rainWetRatio, other.rainWetRatio, Flag::RainWetChanged);
    if (takes(Part::RainWetMask)) Set(model, model.rainWetMaskRatio, other.rainWetMaskRatio, Flag::RainWetMaskChanged);
    if (takes(Part::WaterWet)) {
        for (s32 i = 0; i < ActorFadeModel::WetParamCount; ++i) Set(model, model.waterWet[i], other.waterWet[i], Flag::WaterWetChanged);
    }
    if (takes(Part::CharaLight)) Set(model, model.hasNoCharaLight, other.hasNoCharaLight, Flag::CharaLightChanged);
    if (takes(Part::Warp)) Set(model, model.warpRatio, other.warpRatio, Flag::WarpChanged);
    if (takes(Part::WarpKind)) Set(model, model.warpKind, other.warpKind, Flag::WarpKindChanged);
    if (takes(Part::StopEffect)) {
        Set(model, model.stopEffectRatio, other.stopEffectRatio, Flag::StopEffectChanged);
        Set(model, model.stopEffectColorScale, other.stopEffectColorScale, Flag::StopEffectChanged);
    }
    if (takes(Part::Caustics)) {
        Set(model, model.causticsRatio, other.causticsRatio, Flag::CausticsChanged);
        Set(model, model.causticsStartHeightRatio, other.causticsStartHeightRatio, Flag::CausticsChanged);
        Set(model, model.causticsEndHeightRatio, other.causticsEndHeightRatio, Flag::CausticsChanged);
    }
    if (takes(Part::Dirt)) Set(model, model.dirtRatio, other.dirtRatio, Flag::DirtChanged);
    model.flags &= ~Flag::TakesAll;
    model.state &= ~State::TakesAll;
}

/// shownMax toward 1 or 0 while the state asks for it, shownKindAlpha toward its kind's, and the body's request that waits
/// for the model
void StepShown(ActorFadeModel& model, f32 rate) {
    const ActorFadeModelHolder& holder = *model.pActor->pModelHolder;
    ActorCalcRequestFlag& request = holder.pBody->requestFlags;
    if (HasAny(request, ActorCalcRequestFlag::Deferred)) {
        const bool hasInstances = holder.pComponent2f0 != nullptr && (holder.pComponent2f0->flags >> 3 & 1) != 0;
        if (hasInstances || HasGroup(model)) model.state = (model.state & ~(State::NoShownStep | State::WaitsForFade)) | State::Falls;
        model.state |= State::WaitsForFade;
        request &= ~ActorCalcRequestFlag::Unk5;
        if (HasAny(request, ActorCalcRequestFlag::Defers)) request &= ~ActorCalcRequestFlag::Deferred;
    }

    const f32 step = rate * model.shownStep;
    const auto move = [&](f32 target, State followed) {
        model.shownMax = Approach(model.shownMax, target, step);
        if (HasAny(model.state, followed)) Set(model, model.unk84, model.shownMax, Flag::ShownChanged);
        model.flags |= Flag::ShownMaxChanged;
    };
    if (HasAny(model.state, State::Busy) && model.shownMax < 1.0f) {
        move(1.0f, State::ShadowRises);
    } else if (HasAny(model.state, State::Falls) && model.shownMax > 0.0f) {
        move(0.0f, State::ShownMax);
    } else {
        if (HasAny(model.state, State::Falls) || (HasAny(model.state, State::WaitsForFade) && model.shownMax == 0.0f)) {
            request |= ActorCalcRequestFlag::Unk4;
            model.state &= ~State::WaitsForFade;
        }
        if (HasAny(model.state, State::NoShownStep)) {
            model.state &= ~State::NoShownStep;
            model.shownStep = DefaultShownStep;
        }
    }
    if (HasAny(model.state, State::WaitsForFade) && !HasAny(model.state, State::Falls) &&
        (request & (ActorCalcRequestFlag::Defers | ActorCalcRequestFlag::Unk4)) == ActorCalcRequestFlag::Defers) {
        request |= ActorCalcRequestFlag::Unk5;
    }

    const ShownKindRow& kind = ShownKinds[model.shownKind];
    if (model.shownKind == 0 && model.shownKindAlpha == kind.target) return;
    switch (kind.move) {
    case ShownKindMove::ByStep: model.shownKindAlpha = Approach(model.shownKindAlpha, kind.target, model.shownStep * rate); break;
    case ShownKindMove::ByHalf: model.shownKindAlpha = Approach(model.shownKindAlpha, kind.target, rate * 0.5f); break;
    case ShownKindMove::AtOnce: model.shownKindAlpha = kind.target; break;
    }
    model.flags |= Flag::AlphaChanged;
}

/// The state's values of the frame that other components give
void TakeComponents(ActorFadeModel& model) {
    const ActorFadeModelHolder& holder = *model.pActor->pModelHolder;
    if (holder.pLinkedLight != nullptr && !model.link.IsAlive()) {
        Set(model, model.hasNoCharaLight, static_cast<u8>(holder.pLinkedLight->flags & 1), Flag::CharaLightChanged);
    }
    const ActorModelUnitA* pUnit = holder.pUnitA;
    constexpr u8 NearestLodClass = 5;
    const bool hasState24 = HasAny(model.state, State::GlassTruth) ||
                            (pUnit != nullptr && holder.pTerrain == nullptr && (pUnit->lodClass == NearestLodClass || pUnit->lodClass == 0));
    if (model.hasState24 != static_cast<u8>(hasState24)) {
        model.hasState24 = hasState24;
        model.flags |= Flag::State24Changed;
        const ActorControllerParam* pParam = holder.pController != nullptr ? holder.pController->GetParam() : nullptr;
        const u8* pIsOn = pParam != nullptr ? pParam->bools.Find(BoolState24) : nullptr;
        if (pIsOn != nullptr && (*pIsOn & 1) == 0) model.hasState24 = 0;
    }
    if (!model.link.IsAlive()) {
        if (holder.pWetness != nullptr) TakeWetness(model, *holder.pWetness);
    } else if (const ActorFadeModel* pOther = GetLinkedModel(model.link)) {
        Inherit(model, *pOther);
    }
}

// ---- What changed, to the materials ----------------------------------------------------------------------------------

/// p_model_blend_color: the two colours by their weights
Float4 GetBlendColor(const ActorFadeModel& model) {
    const Float4& a = model.blendColorA;
    const Float4& b = model.blendColorB;
    const f32 sum = b.w + a.w;
    const f32 t = Saturate(sum > 0.0f ? a.w / sum : 1.0f);
    return {fma(a.x - b.x, t, b.x), fma(a.y - b.y, t, b.y), fma(a.z - b.z, t, b.z), Saturate(fma(a.w - b.w, t, b.w))};
}

/// The shadow's strength: of the model's own light, or as the alpha of the shadow its materials cast
void WriteShadowAlpha(ActorFadeModel& model, const gsys::LocalShadowManager& shadows, f32 lightIntensity, f32 alpha) {
    if (model.usesShadowLight != 1) {
        ForEachGroup(model, [&](gsys::ModelGroup& group) { group.SetMaterialParams("p_shadow_alpha", alpha * alpha * alpha); });
    } else if (HasAny(model.state, State::OwnShadowLight)) {
        if (gsys::LocalShadowLight* pLight = GetShadowLight(model, shadows)) pLight->intensity = lightIntensity;
    }
}

void WriteHidden(ActorFadeModel& model) {
    nn::os::AtomicRef<u32> request(model.pActor->request);
    constexpr u32 ShownBit = nn::util::ToUnderlying(ActorRequestBit::Shown);
    if (model.hiddenBits == 0) {
        request.fetch_or(ShownBit);
    } else {
        request.fetch_and(~ShownBit);
    }
    SetTimeLights(model, model.hiddenBits == 0);
}

void WriteChanges(ActorFadeModel& model, gsys::RmScene& scene, const gsys::LocalShadowManager& shadows) {
    gsys::ModelManager& manager = *gsys::s_pEnvPlayer->pModelManager;
    const auto done = [&](Flag flag, auto... parts) {
        model.flags &= ~flag;
        model.written |= (0u | ... | GetPartBit(parts));
    };
    // (a parameter of every material, when it changed)
    const auto writeParam = [&](Flag flag, const char* pName, f32 value, auto... parts) {
        if (!HasAny(model.flags, flag)) return;
        ForEachGroup(model, [&](gsys::ModelGroup& group) { group.SetMaterialParams(pName, value); });
        done(flag, parts...);
    };

    if (HasAny(model.flags, Flag::FadeStateChanged)) {
        const bool isOn = (model.state & (State::FadesWhole | State::NoFade)) == State::FadesWhole;
        ForEachGroup(model, [&](gsys::ModelGroup& group) { group.SetFadeState(isOn); });
        done(Flag::FadeStateChanged);
    }
    if (HasAny(model.flags, Flag::AlphaChanged)) {
        WriteFade(model);
        if (model.shownKindAlpha < 1.0f) {
            const s32 at = nn::os::AtomicRef<s32>(scene.lightActorCount).fetch_add(1);
            if (at < scene.lightActorCapacity) scene.ppLightActors[at] = &model;
        }
        done(Flag::AlphaChanged, Part::Alpha, Part::ShownMax, Part::ShownKind);
    }
    if (HasAny(model.flags, Flag::BlendColorAChanged | Flag::BlendColorBChanged)) {
        const Float4 color = GetBlendColor(model);
        ForEachGroup(model, [&](gsys::ModelGroup& group) { group.SetMaterialColors("p_model_blend_color", color); });
        done(Flag::BlendColorAChanged | Flag::BlendColorBChanged, Part::BlendColorA, Part::BlendColorB);
    }
    if (HasAny(model.flags, Flag::ShownChanged)) {
        const f32 shown = model.unk84 * model.shown;
        WriteShadowAlpha(model, shadows, shown, shown * model.glassTruthRatio);
        done(Flag::ShownChanged, Part::Shown);
    }
    if (HasAny(model.flags, Flag::Unk74Changed)) done(Flag::Unk74Changed, Part::Unk74);
    writeParam(Flag::PetrifiedChanged, "p_death_petrified_ratio", model.petrifiedRatio, Part::Petrified);
    if (HasAny(model.flags, Flag::ErosionChanged)) {
        const f32 left = fma(-model.erosionRatio, model.erosionRatio, 1.0f);
        writeParam(Flag::ErosionChanged, "p_death_erosion_ratio", model.erosionRatio, Part::Erosion);
        WriteShadowAlpha(model, shadows, left, left);
    }
    if (HasAny(model.flags, Flag::HiddenChanged)) {
        WriteHidden(model);
        done(Flag::HiddenChanged, Part::Hidden);
    }
    if (HasAny(model.flags, Flag::FirstViewChanged)) {
        ForEachGroup(model, [&](gsys::ModelGroup& group) { group.SetInFirstView((model.isInFirstView & 1) != 0); });
        done(Flag::FirstViewChanged, Part::FirstView);
    }
    if (HasAny(model.flags, Flag::CastsChanged)) {
        ForEachGroup(model, [&](gsys::ModelGroup& group) { group.SetVariantFlag(gsys::ViewEntryFlag::FarCast, (model.isCaster & 1) != 0); });
        done(Flag::CastsChanged, Part::Casts);
    }
    writeParam(Flag::FrameCountChanged, "p_frame_count_coef", model.frameCount);
    writeParam(Flag::DamageChanged, "p_damage_ratio", model.damageRatio, Part::Damage);
    if (HasAny(model.flags, Flag::StunChanged)) {
        ForEachGroup(model, [&](gsys::ModelGroup& group) { group.SetStunRatio(model.stunRatio); });
        done(Flag::StunChanged, Part::Stun);
    }
    if (HasAny(model.flags, Flag::ShadowLightChanged) && model.shadowLight != ActorFadeModel::NoIndex) {
        const gsys::LocalShadowLight* pLight = GetShadowLight(model, shadows);
        const bool isOn = pLight != nullptr && (model.usesShadowLight & 1) != 0;
        ForEachGroup(model, [&](gsys::ModelGroup& group) {
            if (isOn) {
                group.SetLocalShadowLight(*pLight);
            } else {
                group.ClearLocalShadowLight();
            }
        });
        done(Flag::ShadowLightChanged, Part::ShadowLight);
    }
    if (HasAny(model.flags, Flag::GlassTruthChanged)) {
        if (!HasAny(model.state, State::GlassTruth)) {
            ForEachGroup(model, [](gsys::ModelGroup& group) { group.SetMaterialParams("p_glass_truth_alpha", 0.0f); });
        }
        done(Flag::GlassTruthChanged);
    }
    if (HasAny(model.flags, Flag::SmallViewChanged)) {
        ForEachGroup(model, [&](gsys::ModelGroup& group) {
            group.SetSmallViewList(manager, model.smallViewSubIndex, (model.isInSmallView & 1) != 0, (model.isInSmallViewOnly & 1) != 0);
        });
        done(Flag::SmallViewChanged, Part::SmallView);
    }
    writeParam(Flag::RainWetChanged, "p_local_rain_wet_ratio", model.rainWetRatio, Part::RainWet);
    writeParam(Flag::RainWetMaskChanged, "p_local_rain_wet_mask_ratio", model.rainWetMaskRatio, Part::RainWetMask);
    if (HasAny(model.flags, Flag::WaterWetChanged)) {
        static constexpr const char* Names[] = {"p_local_water_wet_param0", "p_local_water_wet_param1", "p_local_water_wet_param2"};
        ForEachGroup(model, [&](gsys::ModelGroup& group) {
            for (s32 i = 0; i < ActorFadeModel::WetParamCount; ++i) group.SetMaterialParams(Names[i], model.waterWet[i]);
        });
        done(Flag::WaterWetChanged, Part::WaterWet);
    }
    writeParam(Flag::GhostChanged, "p_gohst_efficiency_ratio", model.ghostRatio);
    writeParam(Flag::CharaLightChanged, "p_chara_light_mask_valid_ratio", model.hasNoCharaLight == 0 ? 1.0f : 0.0f, Part::CharaLight);
    if (HasAny(model.flags, Flag::State24Changed)) {
        ForEachGroup(model, [&](gsys::ModelGroup& group) { group.SetMaterialState24((model.hasState24 & 1) != 0); });
        done(Flag::State24Changed);
    }
    if (HasAny(model.flags, Flag::WarpChanged)) {
        const gfx::WarpParam& param = *scene.pSpecialFxParamResource->pParam->WarpParam();
        ForEachGroup(model, [&](gsys::ModelGroup& group) { group.SetWarp(param, model.warpKind, model.warpRatio); });
        done(Flag::WarpChanged, Part::Warp);
    }
    if (HasAny(model.flags, Flag::WarpKindChanged)) done(Flag::WarpKindChanged, Part::WarpKind);   // (seen with the next ratio)
    if (HasAny(model.flags, Flag::StopEffectChanged)) {
        ForEachGroup(model, [&](gsys::ModelGroup& group) {
            group.SetMaterialParams("p_stop_effect_ratio", model.stopEffectRatio);
            group.SetMaterialParams("p_stop_effect_color_scale", model.stopEffectColorScale);
        });
        done(Flag::StopEffectChanged, Part::StopEffect);
    }
    writeParam(Flag::DirtChanged, "p_dirt_effect_ratio", model.dirtRatio, Part::Dirt);
    if (HasAny(model.flags, Flag::CausticsChanged)) {
        ForEachGroup(model, [&](gsys::ModelGroup& group) {
            group.SetMaterialParams("p_chara_reflection_caustics_ratio", model.causticsRatio);
            group.SetMaterialParams("p_chara_reflection_caustics_start_height_ratio", model.causticsStartHeightRatio);
            group.SetMaterialParams("p_chara_reflection_caustics_end_height_ratio", model.causticsEndHeightRatio);
        });
        done(Flag::CausticsChanged, Part::Caustics);
    }
}

// ---- The models' place -----------------------------------------------------------------------------------------------

struct Place {
    Float3 position;
    sead::BoundBox3f bounds;   // from the position
};

/// Whether the demo that plays now moves the models themselves
bool IsModelDemoPlaying() {
    constexpr s32 KindWithSequence = 1;
    const gsys::PlayingEvent* pPlaying = gsys::s_pEventManager->pPlaying;
    if (pPlaying == nullptr || pPlaying->ppDemos == nullptr || pPlaying->demoCount < 1) return false;
    if (pPlaying->current >= static_cast<u32>(pPlaying->demoCount)) return false;
    const gsys::EventDemo* pDemo = pPlaying->ppDemos[pPlaying->current];
    return pDemo != nullptr && pDemo->kind == KindWithSequence;
}

/// The box around the bodies' shapes in the world
sead::BoundBox3f GetBodiesBounds(const ActorPhysicsBodies& bodies) {
    sead::BoundBox3f all;
    all.SetUndef();
    for (const ActorPhysicsBodies::Item* pItem : bodies.items) {
        for (const ActorBodySet::Item* pBodyItem : pItem->pBodies->bodies) {
            ActorBody& body = *pBodyItem->pBody;
            nn::os::LockMutex(&body.mutex);
            const ActorCollisionShape* pShape = body.pCollisionShape;
            nn::os::UnlockMutex(&body.mutex);
            if (pShape == nullptr) continue;
            sead::BoundBox3f box;
            box.SetUndef();
            pShape->GetBounds(&box, body.transform);
            if (box.min.x < all.min.x) all.min.x = box.min.x;
            if (box.min.y < all.min.y) all.min.y = box.min.y;
            if (box.min.z < all.min.z) all.min.z = box.min.z;
            if (all.max.x < box.max.x) all.max.x = box.max.x;
            if (all.max.y < box.max.y) all.max.y = box.max.y;
            if (all.max.z < box.max.z) all.max.z = box.max.z;
        }
    }
    return all;
}

/// The middle of the models' sphere at the foot of the actor's box
Float3 GetModelsPosition(const ActorFadeOwner& actor, const gsys::ModelGroup& group) {
    const Float4 sphere = group.GetSphere();
    return {sphere.x, fma(actor.boundsMin.y - actor.boundsMax.y, 0.5f, sphere.y), sphere.z};
}

/// The model state at the end of the links from this one, at most 5
const ActorFadeModel* GetLastLinkedModel(const ActorFadeModel& model) {
    constexpr s32 MaxLinks = 5;
    const ProcLink* pLink = &model.link;
    for (s32 i = 0; i < MaxLinks; ++i) {
        const ActorFadeModel* pNext = GetLinkedModel(*pLink);
        if (pNext == nullptr || !pNext->link.IsAlive()) break;
        pLink = &pNext->link;
    }
    return GetLinkedModel(*pLink);
}

Place GetPlace(const ActorFadeModel& model) {
    if (model.link.IsAlive()) {
        const ActorFadeModel& last = *GetLastLinkedModel(model);
        return {last.position, last.bounds};
    }
    const ActorFadeOwner& actor = *model.pActor;
    if (const ActorPhysicsBodies* pBodies = actor.pModelHolder->pPhysicsBodies) {
        const sead::BoundBox3f box = GetBodiesBounds(*pBodies);
        const Float3 position = {(box.max.x + box.min.x) * 0.5f, box.min.y, (box.max.z + box.min.z) * 0.5f};
        return {position,
                {{box.min.x - position.x, box.min.y - position.y, box.min.z - position.z},
                 {box.max.x - position.x, box.max.y - position.y, box.max.z - position.z}}};
    }
    Place place = {actor.position, {actor.boundsMin, actor.boundsMax}};
    if (IsModelDemoPlaying()) {
        if (const gsys::ModelGroup* pGroup = GetOwnGroup(model)) place.position = GetModelsPosition(actor, *pGroup);
    }
    return place;
}

/// The place and the scales, to the models' shape blocks where they changed
void WritePlace(ActorFadeModel& model, const Place& place) {
    u32 crc = nn::util::Crc32InitialValue;
    ForEachGroup(model, [&](const gsys::ModelGroup& group) { crc = nn::util::UpdateCrc32(crc, group.scales[0], sizeof(group.scales[0])); });
    const u32 scaleHash = ~crc;
    const auto isSame = [](const Float3& a, const Float3& b) { return a.x == b.x && a.y == b.y && a.z == b.z; };
    const bool isScaled = model.scaleHash != scaleHash;
    const bool isMoved = !isSame(model.position, place.position);
    const bool isResized = !isSame(model.bounds.min, place.bounds.min) || !isSame(model.bounds.max, place.bounds.max);
    if (isScaled || isMoved || isResized) {
        ForEachGroup(model, [&](gsys::ModelGroup& group) {
            if (isScaled) group.WriteScale();
            if (isMoved) group.WritePosition(place.position);
            if (isResized) group.WriteBounds(place.bounds);
        });
    }
    model.position = place.position;
    model.bounds = place.bounds;
    model.scaleHash = scaleHash;
}

/// Where the models take the light of the probes
enum class ProbePlace : s32 {
    ActorBox = 0,
    ModelBox = 1,
    ModelSphere = 2,
};

Float3 GetProbePosition(const ActorFadeModel& model) {
    const ActorFadeOwner& actor = *model.pActor;
    const ActorFadeModelHolder& holder = *actor.pModelHolder;
    const ActorControllerParam* pParam = holder.pController != nullptr ? holder.pController->GetParam() : nullptr;
    const s32* pPlace = pParam != nullptr ? pParam->ints.Find(IntProbePlace) : nullptr;
    const ProbePlace probePlace = holder.pComponent3b0 != nullptr ? ProbePlace::ModelSphere
                                  : pPlace != nullptr             ? static_cast<ProbePlace>(*pPlace)
                                                                  : ProbePlace::ActorBox;
    switch (probePlace) {
    case ProbePlace::ModelSphere: {
        gsys::ModelGroup* pGroup = GetOwnGroup(model);
        if (pGroup == nullptr) return {};
        pGroup->PrepareSphere();
        const Float4 sphere = pGroup->GetSphere();
        return {sphere.x, sphere.y, sphere.z};
    }
    case ProbePlace::ModelBox: {
        const Float3& min = model.bounds.min;
        const Float3& max = model.bounds.max;
        return {fma(max.x + min.x, 0.5f, model.position.x), fma(max.y + min.y, 0.5f, model.position.y),
                fma(max.z + min.z, 0.5f, model.position.z)};
    }
    case ProbePlace::ActorBox: break;
    }
    const Float3 middle = {(actor.boundsMax.x + actor.boundsMin.x) * 0.5f, (actor.boundsMax.y + actor.boundsMin.y) * 0.5f,
                           (actor.boundsMax.z + actor.boundsMin.z) * 0.5f};
    const auto place = [&](const Float3& row, f32 origin) {
        return fma(row.z, middle.z, fma(row.y, middle.y, fma(row.x, middle.x, origin)));
    };
    return {place(actor.rotation[0], actor.position.x), place(actor.rotation[1], actor.position.y),
            place(actor.rotation[2], actor.position.z)};
}

/// The actor's place to its own light in the local shadow
void PlaceShadowLight(const ActorFadeModel& model, gsys::LocalShadowLight& light) {
    constexpr f32 CellsPerUnit = 10.0f / 3.0f;
    const ActorFadeOwner& actor = *model.pActor;
    const gsys::ModelGroup* pGroup = GetOwnGroup(model);
    light.spherePosition = pGroup != nullptr ? GetModelsPosition(actor, *pGroup) : actor.position;
    for (s32 i = 0; i < 3; ++i) light.actorRotation[i] = actor.rotation[i];
    light.ResetCasterBounds();
    if ((light.flags & gsys::LocalLightFlag::kBox14) != 0) {
        light.visibilityCells = static_cast<u32>(static_cast<s32>(std::ceil((actor.boundsMax.y - actor.boundsMin.y) * CellsPerUnit)));
        const f32 halfX = (actor.boundsMax.x - actor.boundsMin.x) * 0.5f;
        const f32 halfZ = (actor.boundsMax.z - actor.boundsMin.z) * 0.5f;
        const f32 radius = std::sqrt(fma(halfX, halfX, halfZ * halfZ));
        light.unk7f4 = radius + radius;
    }
    if (const ActorLocalShadow* pShadow = actor.pModelHolder != nullptr ? actor.pModelHolder->pLocalShadow : nullptr) {
        const component::LocalDepthShadowParam& param = *pShadow->pResource->pParam;
        if (param.IsDirBelow() && param.IsCalcBelowLengthWIthRayCast()) {
            CalcShadowLengthBelow(light, actor.position, actor.boundsMin);
        } else if (param.IsCalcRayCastInDungeon()) {
            CalcShadowLengthInDungeon(light, actor.position, actor.boundsMin);
        }
    }
    light.flags = model.hasNoCharaLight == 1 ? light.flags | gsys::LocalLightFlag::kTakesOverrides
                                             : light.flags & ~gsys::LocalLightFlag::kTakesOverrides;
}

/// The models' casters' bounds into the light they cast in
void UpdateShadowLight(const ActorFadeModel& model, const gsys::LocalShadowManager& shadows) {
    constexpr u32 NoShadow = 1u << 5;   // ActorFadeOwner::flags464
    ActorFadeOwner& actor = *model.pActor;
    if (!IsWalkingAwake(actor) || !actor.IsAwake() || actor.state != ActorState::Active || (actor.flags464 & NoShadow) != 0 ||
        (model.usesShadowLight & 1) == 0) {
        return;
    }
    gsys::LocalShadowLight* pLight = GetShadowLight(model, shadows);
    if (pLight == nullptr) return;
    if (HasAny(model.state, State::OwnShadowLight)) PlaceShadowLight(model, *pLight);
    ForEachGroup(model, [&](const gsys::ModelGroup& group) { pLight->AddCasterBounds(group); });
}

/// The replaced texture where the small view that drew it saw it
void WritePictureProjection(const ActorFadeModel& model, const ActorReplacedTexture& texture, const gsys::RmScene& scene) {
    if (texture.isReplaced != 1 || !texture.pResource->pParam->IsFollowRenderingCamera()) return;
    gsys::EnvViewBlocks& views = *scene.pViewBlocks;
    auto* pMutex = reinterpret_cast<nn::os::MutexType*>(&views.mutex);
    nn::os::LockMutex(pMutex);
    const u32 index = static_cast<u32>(texture.smallView);
    gsys::EnvSmallViewBlock& view = views.pSmallViews[index < views.smallViewCount ? index : 0];
    const nn::util::MatrixRowMajor4x4f viewProjection = gsys::CalcViewProjection(
        view.camera.getViewMatrix(), reinterpret_cast<sead::ProjectionRoot&>(view.projection).GetProjectionMatrix());
    nn::os::UnlockMutex(pMutex);
    GetOwnGroup(model)->WritePictureProjection(viewProjection);
}

/// The alpha of a component's model instances, and of their models
void WriteInstancesAlpha(const ActorComponent2f0& component, f32 alpha) {
    for (s32 i = 0; i < component.modelCount; ++i) {
        const uptr model = component.pModels[i];
        if ((model & ~uptr(1)) == 0) continue;
        if ((model & 1) == 0) {
            reinterpret_cast<gsys::ModelInstance*>(model)->SetOpacity(alpha);
            continue;
        }
        component.pInstances[static_cast<u32>(i) < component.instanceCount ? i : 0].SetOpacity(alpha);
        auto* pUnit = reinterpret_cast<gsys::ModelUnit*>(model & ~uptr(1));
        const s32 count = pUnit->GetMaterialCount();
        for (s32 k = 0; k < count; ++k) gsys::SetModelViewAlpha(pUnit->pMaterialSet, pUnit, k, gsys::AllViews, alpha);
    }
}

}  // namespace

void RestartActorModelFade(ActorFadeModel& model) {
    if (!HasAny(model.flags, Flag::KindChanged)) model.shownKind = 0;
    if (model.link.IsAlive()) {
        const ActorFadeModel* pOther = GetLinkedModel(model.link);
        if (pOther != nullptr && (model.inheritedParts & GetPartBit(Part::ShownKind)) != 0) model.shownKind = pOther->shownKind;
    }
    model.shownKindAlpha = ShownKinds[model.shownKind].target;
    WriteFade(model);
}

void UpdateActorModelState(ActorFadeModel& model) {
    const ActorFadeModelHolder& holder = *model.pActor->pModelHolder;
    gsys::RmScene& scene = *gsys::s_pEnvPlayer->pScene;
    const f32 rate = gsys::s_pFrameTimer->stepRatio;
    if (holder.pComponent2f0 != nullptr && (holder.pComponent2f0->flags >> 3 & 1) != 0) {
        StepShown(model, rate);
        if (!HasAny(model.flags, Flag::AlphaChanged)) return;
        WriteInstancesAlpha(*holder.pComponent2f0, GetAlpha(model));
        model.written |= GetPartBit(Part::Alpha);
        model.flags &= ~Flag::AlphaChanged;
        return;
    }
    if (!HasGroup(model)) {   // nothing to fade: the body's request need not wait
        ActorCalcRequestFlag& request = holder.pBody->requestFlags;
        if (!HasAny(request, ActorCalcRequestFlag::Deferred)) return;
        if (HasAny(request, ActorCalcRequestFlag::Defers)) request &= ~ActorCalcRequestFlag::Deferred;
        request |= ActorCalcRequestFlag::Unk4;
        return;
    }

    model.flags &= ~Flag::ShownMaxOnly;
    if (model.showsTimeLights == 1) {
        SetTimeLights(model, true);
        model.showsTimeLights = 0;
    }
    TakePending(model);
    TakeComponents(model);
    if ((!model.link.IsAlive() || HasAny(model.pending, ActorFadeModelPending::LeavesShadowLight)) &&
        !HasAny(model.state, State::OwnShadowLight) && model.usesShadowLight == 1) {
        model.usesShadowLight = 0;
        model.flags |= Flag::ShadowLightChanged;
    }
    StepShown(model, rate);
    if (HasAny(model.state, State::GlassTruth)) {
        const bool isHidden = scene.pB90->unk10 <= 0.0f && HasAny(model.state, State::HiddenWithoutTruth);
        Set(model, model.glassTruthRatio, isHidden ? 0.0f : 1.0f, Flag::AlphaChanged | Flag::ShownChanged | Flag::GlassTruthChanged);
    }
    if (const ActorLocalShadow* pShadow = holder.pLocalShadow) {
        Set(model, model.rainWetMaskRatio, static_cast<s32>(pShadow->pResource->pParam->Type()) == 0 ? 1.0f : 0.0f, Flag::RainWetMaskChanged);
    }
    const gsys::LocalShadowManager& shadows = GetShadowManager(model, scene);
    WriteChanges(model, scene, shadows);
    model.unk134 = 0;

    const Place place = GetPlace(model);
    if (IsWalkingAwake(*model.pActor)) WritePlace(model, place);
    scene.pLightProbePoints->SetPoint(model.probePoint, GetProbePosition(model));
    UpdateShadowLight(model, shadows);
    if (holder.pReplacedTexture != nullptr) WritePictureProjection(model, *holder.pReplacedTexture, scene);
    if (HasAny(model.state, State::CastsInC)) ForEachGroup(model, [](gsys::ModelGroup& group) { group.AddToCastersC(); });
}

}  // namespace game
