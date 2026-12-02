// The depth of field the world gives the scene.
#include <algorithm>

#include "gsys/gsys_WorldEnv.h"

namespace gsys {

const agl::utl::ParameterTypeId DofLensParamTypeId{&DofLensParamTypeId};

namespace {

constexpr u32 LensSlot = 1;
constexpr u32 CameraSlot = 4;

f32 CalcStep(s32 frames) {
    return frames == 0 ? 1.0f : 1.0f / static_cast<f32>(frames);
}

f32 Lerp(f32 from, f32 to, f32 t) {
    return from + t * (to - from);
}

nn::util::Float2 Lerp(const nn::util::Float2& from, const nn::util::Float2& to, f32 t) {
    return {Lerp(from.x, to.x, t), Lerp(from.y, to.y, t)};
}

nn::util::Float4 Lerp(const nn::util::Float4& from, const nn::util::Float4& to, f32 t) {
    return {Lerp(from.x, to.x, t), Lerp(from.y, to.y, t), Lerp(from.z, to.z, t), Lerp(from.w, to.w, t)};
}

}  // namespace

/// What the scene has now, to come back from
void WorldEnv::KeepDof(const DofSettings& settings, const WorldEnvOverride& override) {
    const DofSettings::View& view = settings.pViews[0];
    const u32 slot = std::max<u32>(view.focusSlot, LensSlot);
    if (override.flags & WorldEnvOverride::Flag_FocusReturns) {
        const DofFocus& focus = view.focuses[slot < DofSettings::SlotCount ? slot : 0];
        if (focus.type == DofFocus::Type_Lens) {
            dofKeptLens = focus.lens;
            dofLensBlend = 0.0f;
            dofLensStep = CalcStep(override.focusFrames);
        }
    }
    if ((override.flags & WorldEnvOverride::Flag_VignettingReturns) && (hasDofVignetting & 1)) {
        dofKeptVignetting = view.settings[slot < DofSettings::SlotCount ? slot : 0];
        dofVignettingBlend = 0.0f;
        dofVignettingStep = CalcStep(override.vignettingFrames);
    }
}

void WorldEnv::SetDofIndirect(bool isStill) {
    dofIndirect.weight = 0.0f;
    dofIndirect.level = 0.7f;
    dofIndirect.scale = 0.002f;
    dofIndirect.texScale = {8.0f, 8.0f};
    dofIndirect.texTranslation = {0.0f, isStill ? 0.0f : dofHeat};
    dofIndirect.start = 15.0f;
    dofIndirect.end = 300.0f;
}

void WorldEnv::SetDofFocus(const WorldEnvOverride::Focus& focus) {
    dofFocus = focus.lens;
    dofSlot = focus.slot;
    SetDofIndirect(focus.isStill == 1);
}

bool WorldEnv::UpdateDofFocus(const WorldManager& manager, const WorldEnvOverride& override) {
    if (override.flags & WorldEnvOverride::Flag_ActorFocus) {
        SetDofFocus(override.actorFocus);
        return true;
    }
    if (override.flags & WorldEnvOverride::Flag_Focus) {
        SetDofFocus(override.focus);
        return true;
    }
    if (manager.pLensParam == nullptr || manager.pLensParam->pParam == nullptr) return false;
    const DofLensParam* pParam = manager.pLensParam->pParam;
    const auto get = [pParam](auto DofLensParam::*pValue, u8 DofLensParam::*pOwn) {
        return agl::utl::GetInheritedValue(pParam, pValue, pOwn, DofLensParamTypeId);
    };
    const f32 blend = dofLensBlend;
    DofFocus::Lens& lens = dofFocus;
    lens.fNumber = Lerp(dofKeptLens.fNumber, get(&DofLensParam::fNumber, &DofLensParam::ownFNumber), blend);
    lens.distance = Lerp(dofKeptLens.distance, get(&DofLensParam::distance, &DofLensParam::ownDistance), blend);
    lens.level = Lerp(dofKeptLens.level, get(&DofLensParam::level, &DofLensParam::ownLevel), blend);
    lens.minDistance = dofKeptLens.minDistance - blend * dofKeptLens.minDistance;
    lens.useNearest = 0;
    lens.nearOn = 0;
    lens.reserved17 = 0;
    lens.useFarMax = get(&DofLensParam::useFarMax, &DofLensParam::ownUseFarMax);
    dofSlot = LensSlot;
    SetDofIndirect(false);
    return true;
}

void WorldEnv::UpdateDofVignetting(const DofSettings* pSettings, const WorldEnvOverride& override) {
    const bool isActors = (override.flags & WorldEnvOverride::Flag_ActorVignetting) != 0;
    if (isActors || (override.flags & WorldEnvOverride::Flag_Vignetting)) {
        dofVignetting = isActors ? override.actorVignetting : override.vignetting;
        hasDofVignetting = 1;
        dofVignettingBlend = 1.0f;
        return;
    }
    hasDofVignetting = dofVignettingBlend < 1.0f;
    if (!hasDofVignetting || pSettings == nullptr) return;
    const DofVignetting& from = dofKeptVignetting;
    const DofVignetting& to = pSettings->pViews[0].settings[LensSlot];
    const f32 blend = dofVignettingBlend;
    dofVignetting.color = Lerp(from.color, to.color, std::clamp(blend, 0.0f, 1.0f));
    dofVignetting.shapeParam58 = Lerp(from.shapeParam58, to.shapeParam58, blend);
    dofVignetting.shapeParam78 = Lerp(from.shapeParam78, to.shapeParam78, blend);
    dofVignetting.shapeParam38 = Lerp(from.shapeParam38, to.shapeParam38, blend);
    dofVignetting.blur = Lerp(from.blur, to.blur, blend);
}

void WorldEnv::SetOwnDofFocus() {
    DofFocus::Lens& lens = dofFocus;
    lens = {};
    lens.fNumber = ownFocusFNumber;
    lens.distance = ownFocusDistance;
    lens.level = ownFocusLevel;
    lens.depthBlur = 3.0f;
    lens.depthBlurOn = 1;
    lens.useFarMax = 1;
    dofSlot = CameraSlot;
}

void WorldEnv::UpdateDof(const WorldEnvUpdateGlobals& globals, const WorldEnvOverride& override) {
    const RmScene* pScene = globals.pPlayer->pScene;
    const DofSettings* pSettings = pScene != nullptr ? pScene->pDofSettings : nullptr;
    if (pSettings != nullptr) KeepDof(*pSettings, override);
    const f32 frames = state.frame.frames;
    dofLensBlend = StepTowards(dofLensBlend, 1.0f, frames * dofLensStep);
    dofVignettingBlend = StepTowards(dofVignettingBlend, 1.0f, frames * dofVignettingStep);
    if (!UpdateDofFocus(*globals.pManager, override)) return;
    UpdateDofVignetting(pSettings, override);
    if (flagsCf8 & Flag_OwnFocus) SetOwnDofFocus();
}

}  // namespace gsys
