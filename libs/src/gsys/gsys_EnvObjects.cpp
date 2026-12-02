#include "gsys/gsys_EnvObjects.h"

#include <cmath>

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
    return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z + v.w * v.w);
}

/// The vector with length 1, or 0 when it is too short (a length past the float range: scaled down first)
nn::util::Float4 Normalize(nn::util::Float4 v) {
    f32 length = Length(v);
    if (!(length > kMinLength)) return {0.0f, 0.0f, 0.0f, 0.0f};
    if (length == INFINITY) {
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
                            const RmGraphicsState* pGraphics) {
    item.lights[1] = GetItemLight(lights.pUnk10, viewIndex);
    item.lights[0] = GetItemLight(lights.pUnk18, viewIndex);
    item.lights[2] = GetItemLight(lights.pUnk20, viewIndex);
    item.lights[3] = GetItemLight(lights.pUnk28, viewIndex);
    item.unkC0 = GetItemLight(lights.pUnk30, viewIndex);
    if (lights.pBlended == nullptr) return;

    EnvItemLight blended = GetItemLight(lights.pBlended, viewIndex);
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
    nn::util::CopyMemory(object.block.GetCpuAddress() + object.block.GetLayout()->pMembers[0].offset, &block,
                         sizeof(block));
    object.block.FlushCurrentCopy();
}

// ---- Phase 0's end ----------------------------------------------------------------------------------------------------

void UpdateToneCurve(EnvCa8View& object, u32 viewIndex) {
    if (object.flags != EnvCa8View::Flags_On) return;
    auto* pRecords = reinterpret_cast<EnvCa8ViewRecord*>(object.pRecords);
    EnvCa8ViewRecord& record = pRecords[viewIndex < object.recordCount ? viewIndex : 0];

    const f32 exposure = std::exp2(record.unk380);
    record.exposureBlock.FlipCopy();
    nn::util::CopyMemory(record.exposureBlock.GetCpuAddress() + record.exposureBlock.GetLayout()->pMembers[0].offset,
                         &exposure, sizeof(exposure));
    record.exposureBlock.FlushCurrentCopy();

    const f32 halfRange = object.stepLog2 * static_cast<f32>(object.stepCount) * 0.5f;
    EnvToneCurveBlock block;
    block.unk00 = object.unk208;
    block.unk04 = object.unk228;
    block.unk08 = object.unk248;
    block.unk0c = object.unk268;
    block.unk10 = object.unk2a8;
    block.minLog2 = kMiddleGreyLog2 - halfRange;
    block.maxLog2 = kMiddleGreyLog2 + halfRange;
    block.rangeLog2 = block.maxLog2 - block.minLog2;
    block.inverseRangeLog2 = 1.0f / block.rangeLog2;
    block.unk24 = object.unk288 + kMiddleGreyLog2;
    block.unk28 = object.unk2c8;
    block.unk2c = object.unk2cc;
    const f32 low = object.unk2c8 + kToneCurveMargin;
    const f32 high = object.unk2cc - kToneCurveMargin;
    block.unk30 = low > 0.0f ? 0.0f : low;
    block.unk34 = high < 0.0f ? 0.0f : high;
    record.toneCurveBlock.FlipCopy();
    nn::util::CopyMemory(record.toneCurveBlock.GetCpuAddress() + record.toneCurveBlock.GetLayout()->pMembers[0].offset,
                         &block, sizeof(block));
    record.toneCurveBlock.FlushCurrentCopy();
}

}  // namespace gsys
