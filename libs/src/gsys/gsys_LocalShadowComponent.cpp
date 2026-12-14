// The local depth shadow component: its parameters and their way into the light.
#include "gsys/gsys_LocalShadowComponent.h"

#include "sead/sead_Vector.h"

namespace gsys {

const agl::utl::ParameterTypeId LocalDepthShadowParamTypeId{};
const agl::utl::ParameterTypeId LocalShadowBiasParamTypeId{};

namespace {

constexpr s32 kSecondManagerType = 0xd;   // the light type of the second manager
constexpr f32 kDirBelowLength = 100.0f;

void SetFlag(LocalShadowLight& light, u32 flag, bool on) {
    if (on) {
        light.flags |= flag;
    } else {
        light.flags &= ~flag;
    }
}

}  // namespace

LocalShadowManager& LocalDepthShadowComponent::GetManager() const {
    return GetManager(managerIndex);
}

LocalShadowLight* LocalDepthShadowComponent::GetLight() const {
    const LocalShadowManager& manager = GetManager();
    return manager.pSlots[static_cast<u32>(lightIndex) < manager.slotCount ? lightIndex : 0].pLight;
}

void LocalDepthShadowComponent::SetResource(LocalShadowParamResource* pNew) {
    if (pNew != nullptr) pNew->refCount += 1;
    LocalShadowParamResource* pOld = pResource;
    pResource = pNew;
    if (pOld == nullptr) return;
    if (pOld->refCount == 1) pOld->OnReleased();
    pOld->refCount -= 1;
}

bool LocalDepthShadowComponent::Setup(const LocalDepthShadowSetupArg& arg) {
    if (pActor == nullptr) {
        pActor = arg.pActor;
        if (pActor == nullptr) return false;
    }
    if (pModelPart == nullptr || pModelPart->unk150 == nullptr) return false;

    arg.pParam->Resolve();
    LocalShadowParamResource* pNew = arg.pParam->pResource;
    const bool hasParam = pNew != nullptr && pNew->pParam != nullptr &&
                          agl::utl::CastParameterObject(pNew->pParam, LocalDepthShadowParamTypeId) != nullptr;
    SetResource(hasParam ? pNew : nullptr);
    if (pResource == nullptr || pResource->pParam == nullptr) {
        ReportMissingParam();
        return false;
    }

    managerIndex = GetParam().Inherited<&LocalDepthShadowParam::type>() == kSecondManagerType ? 1 : 0;
    if (GetParam().Inherited<&LocalDepthShadowParam::isEnabled>() != 1) return true;
    lightIndex = GetManager().CreateLight(arg.unk08, 1, GetParam().Inherited<&LocalDepthShadowParam::type>(), arg.pActor->unk260);
    if (lightIndex == NoLight) return true;
    OnLightCreated();
    if (lightIndex == NoLight) return true;
    if (LocalShadowLight* pLight = GetLight()) ApplyParam(*pLight);
    return true;
}

void LocalDepthShadowComponent::ApplyParam(LocalShadowLight& light) const {
    const LocalDepthShadowParam& param = GetParam();
    const LocalShadowBiasParam* pBias = param.Inherited<&LocalDepthShadowParam::pOwnBias>();
    SetFlag(light, LocalLightFlag::kOwnBias, param.Inherited<&LocalDepthShadowParam::isOwnBias>() == 1);
    light.ownBias.x = pBias->Inherited<&LocalShadowBiasParam::biasX>();
    light.ownBias.y = pBias->Inherited<&LocalShadowBiasParam::biasY>();

    light.length = param.Inherited<&LocalDepthShadowParam::length>();
    SetFlag(light, LocalLightFlag::kLengthInDungeon, param.Inherited<&LocalDepthShadowParam::isSetLengthInDungeon>() == 1);
    light.lengthInDungeon = param.Inherited<&LocalDepthShadowParam::lengthInDungeon>();
    light.boxPad = param.Inherited<&LocalDepthShadowParam::boxPad>();
    light.alphaScale = param.Inherited<&LocalDepthShadowParam::alphaScale>();
    light.aoAlphaScale = param.Inherited<&LocalDepthShadowParam::isSetAoAlphaScale>() == 1 ? param.Inherited<&LocalDepthShadowParam::aoAlphaScale>() : 1.0f;
    light.minDistResScale = param.Inherited<&LocalDepthShadowParam::minDistResScale>();
    light.maxDistResScale = param.Inherited<&LocalDepthShadowParam::maxDistResScale>();

    // The direction's flags
    SetFlag(light, LocalLightFlag::kEnabled, param.Inherited<&LocalDepthShadowParam::isEnabled>() == 1);
    SetFlag(light, LocalLightFlag::kDirLocalY,
            param.Inherited<&LocalDepthShadowParam::isDirLocalYInDungeon>() == 1 && (param.Inherited<&LocalDepthShadowParam::isDirBelow>() & 1) == 0);
    SetFlag(light, LocalLightFlag::kDirBelow, param.Inherited<&LocalDepthShadowParam::isDirBelow>() == 1);
    SetFlag(light, LocalLightFlag::kSharpInDungeon, param.Inherited<&LocalDepthShadowParam::isDirBelow>() == 1 && param.Inherited<&LocalDepthShadowParam::isSharpInDungeon>() == 1);
    if (param.Inherited<&LocalDepthShadowParam::isDirBelow>() == 1) light.length = kDirBelowLength;

    light.resolutionMagInDungeon = param.Inherited<&LocalDepthShadowParam::resolutionMagInDungeon>();
    light.heightDampEnd = param.Inherited<&LocalDepthShadowParam::localHeightDampStart>();
    light.heightDampStart = param.Inherited<&LocalDepthShadowParam::localHeightDampEnd>();
    SetFlag(light, LocalLightFlag::kEnableUpperDmap, param.Inherited<&LocalDepthShadowParam::enableUpperDmap>() == 1);
    SetFlag(light, LocalLightFlag::kEnableUpperDmapForce, param.Inherited<&LocalDepthShadowParam::enableUpperDmapForce>() == 1);
    SetFlag(light, LocalLightFlag::kOverwriteUpperDamp, param.Inherited<&LocalDepthShadowParam::enableOverwriteUpperDampParam>() == 1);
    light.upperDampStart = param.Inherited<&LocalDepthShadowParam::upperDampParamStart>();
    light.upperDampEnd = param.Inherited<&LocalDepthShadowParam::upperDampParamEnd>();

    // Types 2 and 4 only: the other types keep the flag
    if (param.Inherited<&LocalDepthShadowParam::type>() == LocalLightType::kAoFadeA || param.Inherited<&LocalDepthShadowParam::type>() == LocalLightType::kAoFadeB) {
        SetFlag(light, LocalLightFlag::kAoFadeAboveCamera, param.Inherited<&LocalDepthShadowParam::isAoFadeAboveCamera>() == 1);
    }
    SetFlag(light, LocalLightFlag::kForceDistanceFade, param.Inherited<&LocalDepthShadowParam::isForceDistanceFade>() == 1);
    light.distanceFadeStart = param.Inherited<&LocalDepthShadowParam::distanceFadeStart>();
    light.distanceFadeEnd = param.Inherited<&LocalDepthShadowParam::distanceFadeEnd>();
}

void LocalDepthShadowComponent::SetDirection(const nn::util::Float3& direction) {
    if (lightIndex == NoLight) return;
    if (LocalShadowLight* pLight = GetLight()) pLight->directionSet = sead::NormalizeVector(direction);
}

void LocalDepthShadowComponent::SetBoxPad(f32 x, f32 y, f32 z) {
    if (lightIndex == NoLight) return;
    if (LocalShadowLight* pLight = GetLight()) pLight->boxPad = {x, y, z};
}

}  // namespace gsys
