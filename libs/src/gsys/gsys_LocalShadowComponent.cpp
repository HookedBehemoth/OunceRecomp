// The local depth shadow component: its parameters and their way into the light.
#include "gsys/gsys_LocalShadowComponent.h"

#include "sead/sead_Vector.h"

namespace gsys {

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
                          agl::utl::CastParameterObject(pNew->pParam, LocalDepthShadowParam::GetType()) != nullptr;
    SetResource(hasParam ? pNew : nullptr);
    if (pResource == nullptr || pResource->pParam == nullptr) {
        ReportMissingParam();
        return false;
    }

    managerIndex = GetParam().Type() == kSecondManagerType ? 1 : 0;
    if (GetParam().IsEnable() != 1) return true;
    lightIndex = GetManager().CreateLight(arg.unk08, 1, GetParam().Type(), arg.pActor->unk260);
    if (lightIndex == NoLight) return true;
    OnLightCreated();
    if (lightIndex == NoLight) return true;
    if (LocalShadowLight* pLight = GetLight()) ApplyParam(*pLight);
    return true;
}

void LocalDepthShadowComponent::ApplyParam(LocalShadowLight& light) const {
    const LocalDepthShadowParam& param = GetParam();
    const PolygonOffset* pBias = param.PolygonOffset();
    SetFlag(light, LocalLightFlag::kOwnBias, param.IsOverwritePolygonOffset() == 1);
    light.ownBias.x = pBias->Offset();
    light.ownBias.y = pBias->Scale();

    light.length = param.Length();
    SetFlag(light, LocalLightFlag::kLengthInDungeon, param.IsSetLengthInDungeon() == 1);
    light.lengthInDungeon = param.LengthInDungeon();
    light.boxPad = param.AabbSizeOffset();
    light.alphaScale = param.AlphaScale();
    light.aoAlphaScale = param.IsSetAoAlphaScale() == 1 ? param.AoAlphaScale() : 1.0f;
    light.minDistResScale = param.MinDistResScale();
    light.maxDistResScale = param.MaxDistResScale();

    // The direction's flags
    SetFlag(light, LocalLightFlag::kEnabled, param.IsEnable() == 1);
    SetFlag(light, LocalLightFlag::kDirLocalY,
            param.IsDirLocalYInDungeon() == 1 && (param.IsDirBelow() & 1) == 0);
    SetFlag(light, LocalLightFlag::kDirBelow, param.IsDirBelow() == 1);
    SetFlag(light, LocalLightFlag::kSharpInDungeon, param.IsDirBelow() == 1 && param.IsSharpInDungeon() == 1);
    if (param.IsDirBelow() == 1) light.length = kDirBelowLength;

    light.resolutionMagInDungeon = param.ResolustionMagInDungeon();
    light.heightDampEnd = param.LocalHeightDampStart();
    light.heightDampStart = param.LocalHeightDampEnd();
    SetFlag(light, LocalLightFlag::kEnableUpperDmap, param.EnableUpperDmap() == 1);
    SetFlag(light, LocalLightFlag::kEnableUpperDmapForce, param.EnableUpperDmapForce() == 1);
    SetFlag(light, LocalLightFlag::kOverwriteUpperDamp, param.EnableOverwriteUpperDampParam() == 1);
    light.upperDampStart = param.UpperDampParamStart();
    light.upperDampEnd = param.UpperDampParamEnd();

    // Types 2 and 4 only: the other types keep the flag
    if (param.Type() == LocalLightType::kAoFadeA || param.Type() == LocalLightType::kAoFadeB) {
        SetFlag(light, LocalLightFlag::kAoFadeAboveCamera, param.EnabeAoFadeAboveCamera() == 1);
    }
    SetFlag(light, LocalLightFlag::kForceDistanceFade, param.IsForceEnableDistanceFade() == 1);
    light.distanceFadeStart = param.DistanceFadeStart();
    light.distanceFadeEnd = param.DistanceFadeEnd();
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
