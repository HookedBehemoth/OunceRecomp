#include "gsys/gsys_EnvObjects.h"
#include "nn/util/util_Math.h"

#include <limits>

namespace gsys {

namespace {

constexpr f32 kMinLength = 9.094947e-14f;
constexpr nn::util::Float4 kUp = {0.0f, 1.0f, 0.0f, 0.0f};

/// log2(0.18)
constexpr f32 kMiddleGreyLog2 = -2.4739311f;
constexpr f32 kToneCurveMargin = 0.8f;

/// A light's words: off, no colour and up
EnvItemLight GetItemLight(const EnvLight* pLight, u32 viewIndex) {
    EnvItemLight out;
    out.direction = kUp;
    if (pLight == nullptr || pLight->enabled != 1) return out;
    out.color.x = pLight->color.x * pLight->intensity;
    out.color.y = pLight->color.y * pLight->intensity;
    out.color.z = pLight->color.z * pLight->intensity;
    out.color.w = pLight->colorW * pLight->intensity;
    const nn::util::Float3& direction = pLight->GetDirection(viewIndex);
    out.direction = {direction.x, direction.y, direction.z, 0.0f};
    return out;
}

f32 Length(const nn::util::Float4& v) {
    return nn::util::math::sqrt(v.x * v.x + v.y * v.y + v.z * v.z + v.w * v.w);
}

/// The vector with length 1, or 0 when it is too short (a length past the float range: scaled down first)
nn::util::Float4 Normalize(nn::util::Float4 v) {
    f32 length = Length(v);
    if (!(length > kMinLength)) return {0.0f, 0.0f, 0.0f, 0.0f};
    if (length == std::numeric_limits<f32>::infinity()) {
        constexpr f32 Scale = 2.7105054e-20f;
        v = {v.x * Scale, v.y * Scale, v.z * Scale, v.w};
        length = Length(v);
    }
    const f32 inverse = 1.0f / length;
    return {inverse * v.x, inverse * v.y, inverse * v.z, inverse * v.w};
}

f32 Lerp(f32 a, f32 b, f32 t) {
    return (b - a) * t + a;
}

}  // namespace

// ---- Phase 1 ----------------------------------------------------------------------------------------------------------

void UpdateProceduralLights(const RmScene* pScene, const EnvLights& lights, RmItem& item, u32 viewIndex,
                            const EnvPlayer* pGraphics) {
    item.lights[1] = GetItemLight(lights.pCharaSub, viewIndex);
    item.lights[0] = GetItemLight(lights.pCharaFieldObj, viewIndex);
    item.lights[2] = GetItemLight(lights.pCharaItem, viewIndex);
    item.lights[3] = GetItemLight(lights.pCharaItemSub, viewIndex);
    item.cloudProjectorLight = GetItemLight(lights.pCloudProjector, viewIndex);
    if (lights.pAddSpec == nullptr) return;

    EnvItemLight blended = GetItemLight(lights.pAddSpec, viewIndex);
    if (pScene->overrideLightDirection == 1) {
        const nn::util::Float3& direction = pScene->lightDirectionOverride;
        blended.direction = Normalize({direction.x, direction.y, direction.z, 0.0f});
    } else if (pGraphics->renderingMode != RenderingMode::Dungeon &&
               pGraphics->renderingMode != RenderingMode::Unnamed6) {
        const f32 blend = pScene->lightDirectionBlend;
        const nn::util::Float3& main = static_cast<const EnvLight*>(lights.pMain)->GetDirection(viewIndex);
        blended.direction = Normalize({Lerp(main.x, blended.direction.x, blend),
                                       Lerp(main.y, blended.direction.y, blend),
                                       Lerp(main.z, blended.direction.z, blend), blend * 0.0f});
    }
    item.blendedLight = blended;
}

void UpdateSceneEf8(EnvEf8* pEf8, RmModelScene*, EnvView* pView) {
    EnvEf8::Record& record = pEf8->pRecords[0];
    EnvEf8::View& view = record.pViews[pView->index < record.viewCount ? pView->index : 0];
    record.flags |= EnvEf8::Record::Flag_Set;
    view.pView = pView;
    view.flags |= EnvEf8::View::Flag_Set;
}

// ---- Phase 4 ----------------------------------------------------------------------------------------------------------

void EnvC10::Update(u32 viewIndex) {
    if (viewIndex != 0 || (modeNot1 & 1) == 0) return;
    EnvC10View& object = static_cast<EnvC10View&>(*this);
    object.block.FlipCopy();
    EnvC10Block block;
    block.entry = object.pEntries[entryIndex < entryCount ? entryIndex : 0];
    block.unk40 = unk2c;
    nn::util::CopyMemory(object.block.GetMemberAddress(0), &block, sizeof(block));
    object.block.FlushCurrentCopy();
}

// ---- Phase 0's end ----------------------------------------------------------------------------------------------------

void UpdateToneCurve(EnvCa8View& object, u32 viewIndex) {
    if (object.flags != EnvCa8View::Flags_On) return;
    auto* pRecords = reinterpret_cast<EnvCa8ViewRecord*>(object.pRecords);
    EnvCa8ViewRecord& record = pRecords[viewIndex < object.recordCount ? viewIndex : 0];

    const f32 exposure = nn::util::math::exp2(record.unk380);
    record.exposureBlock.FlipCopy();
    nn::util::CopyMemory(record.exposureBlock.GetMemberAddress(0), &exposure, sizeof(exposure));
    record.exposureBlock.FlushCurrentCopy();

    const f32 halfRange = object.bilateralEdgeKernel * static_cast<f32>(object.bilateralSlice) * 0.5f;
    EnvToneCurveBlock block;
    block.highlightsContrast = object.highlightsContrast;
    block.shadowContrast = object.shadowContrast;
    block.highlightsThreshold = object.highlightsThreshold;
    block.shadowThreshold = object.shadowThreshold;
    block.detailStrength = object.detailStrength;
    block.minLog2 = kMiddleGreyLog2 - halfRange;
    block.maxLog2 = kMiddleGreyLog2 + halfRange;
    block.rangeLog2 = block.maxLog2 - block.minLog2;
    block.inverseRangeLog2 = 1.0f / block.rangeLog2;
    block.middleGrayLog2 = object.middleGrayBiasExp + kMiddleGreyLog2;
    block.adaptationRangeMin = object.adaptationRangeMin;
    block.adaptationRangeMax = object.adaptationRangeMax;
    const f32 low = object.adaptationRangeMin + kToneCurveMargin;
    const f32 high = object.adaptationRangeMax - kToneCurveMargin;
    block.adaptationMarginMin = low > 0.0f ? 0.0f : low;
    block.adaptationMarginMax = high < 0.0f ? 0.0f : high;
    record.toneCurveBlock.FlipCopy();
    nn::util::CopyMemory(record.toneCurveBlock.GetMemberAddress(0), &block, sizeof(block));
    record.toneCurveBlock.FlushCurrentCopy();
}

}  // namespace gsys
