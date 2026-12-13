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

    managerIndex = GetParam().GetType() == kSecondManagerType ? 1 : 0;
    if (GetParam().GetIsEnabled() != 1) return true;
    lightIndex = GetManager().CreateLight(arg.unk08, 1, GetParam().GetType(), arg.pActor->unk260);
    if (lightIndex == NoLight) return true;
    OnLightCreated();
    if (lightIndex == NoLight) return true;
    if (LocalShadowLight* pLight = GetLight()) ApplyParam(*pLight);
    return true;
}

void LocalDepthShadowComponent::ApplyParam(LocalShadowLight& light) const {
    const LocalDepthShadowParam& param = GetParam();
    const LocalShadowBiasParam* pBias = param.GetOwnBias();
    SetFlag(light, LocalLightFlag::kOwnBias, param.GetIsOwnBias() == 1);
    light.ownBias.x = pBias->GetBiasX();
    light.ownBias.y = pBias->GetBiasY();

    light.length = param.GetLength();
    SetFlag(light, LocalLightFlag::kLengthInDungeon, param.GetIsSetLengthInDungeon() == 1);
    light.lengthInDungeon = param.GetLengthInDungeon();
    light.boxPad = param.GetBoxPad();
    light.alphaScale = param.GetAlphaScale();
    light.aoAlphaScale = param.GetIsSetAoAlphaScale() == 1 ? param.GetAoAlphaScale() : 1.0f;
    light.minDistResScale = param.GetMinDistResScale();
    light.maxDistResScale = param.GetMaxDistResScale();

    // The direction's flags
    SetFlag(light, LocalLightFlag::kEnabled, param.GetIsEnabled() == 1);
    SetFlag(light, LocalLightFlag::kDirLocalY,
            param.GetIsDirLocalYInDungeon() == 1 && (param.GetIsDirBelow() & 1) == 0);
    SetFlag(light, LocalLightFlag::kDirBelow, param.GetIsDirBelow() == 1);
    SetFlag(light, LocalLightFlag::kSharpInDungeon, param.GetIsDirBelow() == 1 && param.GetIsSharpInDungeon() == 1);
    if (param.GetIsDirBelow() == 1) light.length = kDirBelowLength;

    light.resolutionMagInDungeon = param.GetResolutionMagInDungeon();
    light.heightDampEnd = param.GetLocalHeightDampStart();
    light.heightDampStart = param.GetLocalHeightDampEnd();
    SetFlag(light, LocalLightFlag::kEnableUpperDmap, param.GetEnableUpperDmap() == 1);
    SetFlag(light, LocalLightFlag::kEnableUpperDmapForce, param.GetEnableUpperDmapForce() == 1);
    SetFlag(light, LocalLightFlag::kOverwriteUpperDamp, param.GetEnableOverwriteUpperDampParam() == 1);
    light.upperDampStart = param.GetUpperDampParamStart();
    light.upperDampEnd = param.GetUpperDampParamEnd();

    // Types 2 and 4 only: the other types keep the flag
    if (param.GetType() == LocalLightType::kAoFadeA || param.GetType() == LocalLightType::kAoFadeB) {
        SetFlag(light, LocalLightFlag::kAoFadeAboveCamera, param.GetIsAoFadeAboveCamera() == 1);
    }
    SetFlag(light, LocalLightFlag::kForceDistanceFade, param.GetIsForceDistanceFade() == 1);
    light.distanceFadeStart = param.GetDistanceFadeStart();
    light.distanceFadeEnd = param.GetDistanceFadeEnd();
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
