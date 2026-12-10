#include "gsys/gsys_DofSettings.h"

#include "gsys/gsys_PostStage.h"
#include "gsys/gsys_VfxCallback.h"
#include "nn/os/os_Atomic.h"
#include "nn/util/util_Math.h"

namespace gsys {
namespace {

/// The last slot of a mask (the mask is not 0)
u8 GetLastSlot(u32 mask) {
    constexpr f32 kLog2 = 1.44269502f;   // 1 / log 2
    return static_cast<u8>(static_cast<s32>(nn::util::math::floor(nn::util::math::log(static_cast<f32>(mask)) * kLog2)));
}

u32 TakeMask(u32& mask) { return nn::os::AtomicRef<u32>(mask).exchange(0); }

/// Sets a parameter that the context's programs depend on
template <class T>
void SetProgramParam(DofContext& context, T& value, const T& to) {
    if (value == to) return;
    value = to;
    context.UpdatePrograms();
}

f32 ClampLevel(f32 level) {
    constexpr f32 kMaxLevel = 15.0f;
    if (level < 0.0f) return 0.0f;
    return level > kMaxLevel ? kMaxLevel : level;
}

}  // namespace

bool DofContext::SetLens(const DofLens& lens) {
    constexpr f32 kMinTangent = 1.1920929e-7f;
    constexpr f32 kHalfSensor = 17.5f;       // the lengths are in millimeters
    constexpr f32 kMaxCircle = 0.026f;
    constexpr f32 kMillimeters = 1000.0f;
    constexpr f32 kPower = 1.4f;
    constexpr f32 kWeight = -0.1f;
    constexpr f32 kWeightScale = 0.9f;
    constexpr f32 kNoNear = 100000.0f;
    constexpr f32 kFarStartMax = 1000.0f;
    constexpr f32 kFarEndMax = 3000.0f;
    const auto getStart = [](f32 depth, f32 powered) { return depth + (powered - depth) * kWeight / kWeightScale; };

    const f32 tangent = nn::util::math::tan(lens.fovy * 0.5f);
    if (tangent <= kMinTangent) return false;
    const f32 focalLength = kHalfSensor / tangent;
    const f32 hyperfocal = focalLength + focalLength * focalLength / (lens.fNumber * kMaxCircle);
    const f32 unit = lens.unitMeters * kMillimeters;
    const f32 distance = lens.distance * unit;
    const f32 square = (distance - focalLength) * (distance - focalLength);

    const f32 nearDivisor = unit * (hyperfocal + distance + focalLength * -2.0f);
    const f32 nearDepth = nearDivisor > 0.0f ? square / nearDivisor : kNoNear;
    const f32 nearEnd = nn::util::math::pow(nearDepth, kPower);
    f32 nearStart = getStart(nearDepth, nearEnd);
    if (nearStart < 0.0f) nearStart = 0.0f;

    const f32 farDivisor = unit * (hyperfocal - distance);
    f32 farStartDepth = kFarStartMax;
    f32 farEndDepth = kFarEndMax;
    if (farDivisor > 0.0f) {
        const f32 farDepth = square / farDivisor;
        farEndDepth = nn::util::math::pow(farDepth, kPower);
        if (farEndDepth > kFarEndMax) farEndDepth = kFarEndMax;
        farStartDepth = getStart(farDepth, farEndDepth);
        if (farStartDepth < 0.0f) farStartDepth = 0.0f;
        if (farStartDepth > kFarStartMax) farStartDepth = kFarStartMax;
    }

    if ((nearEnable.ref() & 1) == 0) {
        nearEnable.ref() = 1;
        UpdatePrograms();
    }
    if ((farEnable.ref() & 1) == 0) {
        farEnable.ref() = 1;
        UpdatePrograms();
    }
    start.ref() = farStartDepth + lens.distance;
    end.ref() = farEndDepth + lens.distance;
    farStart.ref() = lens.distance - nearEnd;
    farEnd.ref() = lens.distance - nearStart;
    return true;
}

void DofSettings::View::ChooseSlots() {
    if (const u32 mask = TakeMask(focusMask)) focusSlot = GetLastSlot(mask);
    const u32 settingsWritten = TakeMask(settingsMask);
    settingsSlot = settingsWritten != 0 ? GetLastSlot(settingsWritten) : 0;
    if (const u32 mask = TakeMask(indirectMask)) indirectSlot = GetLastSlot(mask);
}

void DofSettings::ChooseType() {
    type = DofFocus::Type_Lens;
    const DofFocus* pFocus = nullptr;
    for (s32 i = 0; i < viewCount; i++) {
        pViews[i].ChooseSlots();
        const DofFocus& focus = pViews[i].GetFocus();
        if (pFocus == nullptr && focus.type == DofFocus::Type_Other) pFocus = &focus;
    }
    if (pFocus != nullptr) type = DofFocus::Type_Other;
    pStage->type = type;
    if (pFocus == nullptr) return;

    DofOther& other = pStage->other;
    DofOtherViewParam& param = other.pViewParams[0];
    param.fNumber.ref() = pFocus->other.fNumber;
    param.aperture.ref() = pFocus->other.aperture;
    param.focus.ref() = pFocus->other.focus;
    param.unk538.ref() = pFocus->other.unk0c;
    param.unk558.ref() = pFocus->other.unk10;
    if (other.quality == DofOther::Quality_Custom) {
        other.customBlurSize = pFocus->other.blurSize;
        other.customFillSize = pFocus->other.fillSize;
    }
    other.useNear = pFocus->other.useNear;
}

void DofSettings::Update(VfxGsysState& gsys) {
    ChooseType();
    if (unk24 == 1) {
        unk26 = 1;
        unk24 = 0;
    }
    if (unk25 == 1) {
        unk25 = 0;
        unk26 = 0;
    }
    gsys.dofRecordIndex = 1 - gsys.dofRecordIndex;
    gsys.dofRecords[gsys.dofRecordIndex < 2 ? gsys.dofRecordIndex : 0].enabled = 0;
}

void DofSettings::ApplyFocus(DofContext& context, const View& view, bool useBlurWeight, f32 fovy) {
    const DofFocus::Lens& focus = view.GetFocus().lens;
    const DofIndirect& indirect = view.GetIndirect();
    DofLens lens;
    lens.distance = focus.distance;
    if (focus.useNearest == 1) {
        lens.distance = view.nearestDistance > focus.minDistance ? view.nearestDistance : focus.minDistance;
    }
    lens.fovy = fovy;
    lens.fNumber = focus.fNumber;
    lens.unitMeters = 1.0f;
    context.SetLens(lens);

    SetProgramParam(context, context.nearEnable.ref(), focus.nearOn);
    const u8 depthBlur = (focus.nearOn & 1) != 0 && focus.depthBlurOn == 1 && focus.depthBlur != 0.0f;
    const f32 depthBlurAdd = ClampLevel(focus.depthBlur);
    if (context.depthBlur.ref() != depthBlur || context.depthBlurAdd.ref() != depthBlurAdd) {
        context.depthBlur.ref() = depthBlur;
        context.depthBlurAdd.ref() = depthBlurAdd;
        context.UpdatePrograms();
    }
    const bool isEvent = view.focusSlot >= FirstEventSlot && view.focusSlot < SlotCount;
    context.useBlurWeight = isEvent || useBlurWeight;
    SetProgramParam(context, context.level.ref(),
                    ClampLevel(focus.level + indirect.weight * (indirect.level - focus.level)));
    SetProgramParam(context, context.unk584, 2u);
    SetProgramParam(context, context.enableDofFarMax.ref(), focus.useFarMax);
}

void DofSettings::ApplyVignetting(DofContext& context, View& view) {
    DofVignettingShape& shape = context.vignettingShapes[0];
    DofVignetting& kept = view.keptVignetting;
    const DofVignetting* pFrom = &view.settings[view.settingsSlot < SlotCount ? view.settingsSlot : 0];
    if (view.settingsSlot != 0 && pFrom->isOn == 1) {
        if ((kept.isOn & 1) == 0) {
            kept.isOn = 1;
            kept.color = context.vignettingColor.ref();
            kept.shapeParam58 = shape.unk58;
            kept.shapeParam78 = shape.unk78;
            kept.shapeParam38 = shape.unk38;
            kept.blur = context.vignettingBlur.ref();
            kept.shapeType = shape.type;
            kept.blend = context.vignettingBlend.ref();
            kept.useColor = context.enableVignettingColor.ref();
            kept.useBlur = context.enableVignettingBlur.ref();
        }
    } else {
        if (kept.isOn != 1) return;
        kept.isOn = 0;
        pFrom = &kept;
    }

    nn::util::Float4& color = context.vignettingColor.ref();
    const nn::util::Float4& to = pFrom->color;
    if (!(color.x == to.x && color.y == to.y && color.z == to.z && color.w == to.w)) {
        color = to;
        context.UpdatePrograms();
    }
    shape.unk58 = pFrom->shapeParam58;
    shape.unk78 = pFrom->shapeParam78;
    shape.unk38 = pFrom->shapeParam38;
    SetProgramParam(context, context.vignettingBlur.ref(), pFrom->blur);
    shape.type = pFrom->shapeType;
    SetProgramParam(context, context.vignettingBlend.ref(), pFrom->blend);
    SetProgramParam(context, context.enableVignettingColor.ref(), pFrom->useColor);
    SetProgramParam(context, context.enableVignettingBlur.ref(), pFrom->useBlur);
}

void DofSettings::ApplyIndirect(DofContext& context, const DofIndirect& indirect) {
    const u8 isOn = indirect.weight > 0.0f;
    SetProgramParam(context, context.indirectEnable.ref(), isOn);
    if (isOn == 0) return;
    SetProgramParam(context, context.indirectDepthCancelEnable.ref(), static_cast<u8>(0));
    context.indirectScale.ref() = indirect.weight * indirect.scale;
    context.SetIndirectScale(indirect.texScale);
    context.SetIndirectTranslation(indirect.texTranslation);
    context.SetIndirectRotation(0.0f);
    const f32 start = context.start.ref();
    const f32 end = context.end.ref();
    context.start.ref() = start + indirect.weight * (indirect.start - start);
    context.end.ref() = end + indirect.weight * (indirect.end - end);
}

void DofSettings::UpdateView(u32 viewIndex, f32 fovy) {
    const u32 contextIndex = pStage->contextMask & viewIndex;
    DofContext* pContext = pStage->ppContexts[contextIndex < pStage->contextCount ? contextIndex : 0];
    if (pContext == nullptr || type != DofFocus::Type_Lens) return;
    View& view = pViews[viewIndex < static_cast<u32>(viewCount) ? viewIndex : 0];
    ApplyFocus(*pContext, view, (unk26 & 1) != 0, fovy);
    ApplyVignetting(*pContext, view);
    ApplyIndirect(*pContext, view.GetIndirect());
}

}  // namespace gsys
