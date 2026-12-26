// The sun shadow's pass (per view) and its cascade callback: the cascades' jobs are the view's passes 1..4
#include <limits>

#include "gsys/gsys_PassKeyDraw.h"
#include "gsys/gsys_PassJobs.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_SunShadow.h"

namespace gsys {

namespace {

constexpr u64 kWholeQueue = 0xffffffff00000000ull;   // start 0, count -1
constexpr u32 kSystemTextureMode = 2;
constexpr s32 kDepthTexture2DSlot = 0;   // the depth map of a 2D texture
constexpr s32 kDepthTextureSlot = 1;     // else
constexpr s32 kSecondTextureSlot = 2;
constexpr s32 kThirdTextureSlot = 3;
constexpr s32 kEntryTextureBase = 0x1e;  // the other shadow entries' depth maps: 0x1e + their slot
constexpr u16 kEntryTextureSlotMax = 0xd;
constexpr s32 kMinEntryMapSize = 0x20;

/// f32 to s32, saturating, NaN 0 (the engine's conversion)
s32 ToS32(f32 value) {
    if (value != value) return 0;
    if (value >= 2147483648.0f) return std::numeric_limits<s32>::max();
    if (value < -2147483648.0f) return std::numeric_limits<s32>::min();
    return static_cast<s32>(value);
}

/// A shadow entry's map size from the view's scale: at least 32, rounded up to 8
s32 EntryMapSize(f32 scale, s32 size) {
    s32 n = ToS32(scale * static_cast<f32>(size));
    n = n > kMinEntryMapSize ? n : kMinEntryMapSize;
    return static_cast<s32>((static_cast<u32>(n) + 7u) & 0x7ffffff8u);   // (wraps at the saturated maximum)
}

/// The texture type of the shadow's sampled view (its texture's halfword +0x4a)
u16 SampledViewType(const SunShadow& shadow) {
    return shadow.target.pSampledView->shape.type;
}

}  // namespace

void SunShadowModule::CallCascadeJobs(ShadowCascadeArg* pArg) {
    const u32 core = GetCoreIndex(s_CoreIndexSlot);
    const u32 cascade = static_cast<u32>(pArg->cascade);
    if (((static_cast<u32>(cascadeEnable) >> (cascade & 31)) & 1u) == 0) return;
    const ShadowPassSlot& slot = pPassSlots[core < passSlotCount ? core : 0u];
    CallPassJobs(*slot.pView, *reinterpret_cast<agl::DrawHolder*>(pArg->pHolder), cascade + 1);
}

void SunShadowModule::DrawPass(agl::JobHolder* pHolder, RmViewRecord& view) {
    RenderQueue* pQueues = view.pQueues;

    // The other shadow entries drawn into the view
    if (pParam->maskedLight == 1) {
        const s32 referenceWidth = pParam->baseResoWidth, referenceHeight = pParam->baseResoHeight;
        const u32 core = GetCoreIndex(s_CoreIndexSlot);
        ShadowPassSlot& slot = pPassSlots[core < passSlotCount ? core : 0u];
        slot.pQueues = pQueues;
        slot.range = kWholeQueue;
        slot.pView = &view;
        slot.isEntry = 1;
        const s32 entryCount = static_cast<s32>(shadowEntryCount);
        if (entryCount >= 1) {
            const f32 invWidth = 1.0f / static_cast<f32>(referenceWidth);
            const f32 invHeight = 1.0f / static_cast<f32>(referenceHeight);
            for (u32 j = 0; j != static_cast<u32>(entryCount); j++) {
                const ShadowEntry& entry = pShadowEntries[j < shadowEntryCount ? j : 0u];
                ShadowEntryObject* pObject = entry.pObject;
                if (pObject == nullptr) continue;
                const u32 viewBit = 1u << (view.viewSlot & 31);
                if (static_cast<s32>(viewBit & pObject->viewMask) <= 0) continue;
                slot.kind = static_cast<ShadowPassSlot::Kind>(j + nn::util::ToUnderlying(ShadowPassSlot::Kind::EntryBase));

                // The map size: the view's extent over the reference size (at most 1), the larger axis
                const RmViewViewport& viewport = *view.pViewport;
                const f32* pArea = viewport.GetPhysicalArea();
                f32 scaleX = invWidth * (pArea[2] - pArea[0]);
                f32 scaleY = invHeight * (pArea[3] - pArea[1]);
                scaleX = scaleX > 1.0f ? 1.0f : scaleX;
                scaleY = scaleY > 1.0f ? 1.0f : scaleY;
                const f32 scale = scaleX > scaleY ? scaleX : scaleY;
                SunShadow& shadow = entry.pShadows[entry.shadowCount > view.viewSlot ? view.viewSlot : 0u];
                shadow.target.mapWidth = EntryMapSize(scale, pObject->mapWidth);
                shadow.target.mapHeight = EntryMapSize(scale, pObject->mapHeight);

                AllocateSunShadowTarget(&shadow.target, pHolder, shadow.GetClampedCascadeCount(), shadow.mipLevels);
                shadow.DrawCascades(pHolder);
                if (pObject->GetKind() != ShadowEntryObject::GetBoundKind()) continue;
                if (pObject->textureSlot > kEntryTextureSlotMax) continue;
                view.SetTexture(kEntryTextureBase + pObject->textureSlot, shadow.target.pSampledView);
            }
        }
    }

    // The sun shadow
    if (pParam->createDepthShadow != 1 || pParam->depthShadow != 1 || (pParam->maskedLightShadowOnly & 1u) != 0) return;
    const u32 v = view.viewSlot;
    if (((viewEnable >> (v & 31)) & 1u) == 0) return;
    SunShadow* pShadow;
    if ((overrideEnable & 1u) != 0 && static_cast<s32>(v) == overrideMaskView) {
        const s32 o = overrideShadowView;
        pShadow = shadowCount <= static_cast<u32>(o) ? pShadows : pShadows + o;
    } else {
        pShadow = shadowCount <= v ? pShadows : pShadows + v;
    }
    SunShadow& shadow = *pShadow;
    const u16 sampledType = SampledViewType(shadow);
    const s32 depthSlot = sampledType == agl::DynamicTextureShape::Type_2d ? kDepthTexture2DSlot : kDepthTextureSlot;
    if (pShadow != pShadows + (shadowCount > v ? v : 0u)) {
        // Another view's shadow: its depth map only
        const s32 o = overrideShadowView;
        if (o < 0 || static_cast<s32>(shadowCount) <= o) return;
        view.SetTexture(depthSlot, shadow.target.pSampledView);
        return;
    }

    const u32 core = GetCoreIndex(s_CoreIndexSlot);
    ShadowPassSlot& slot = pPassSlots[core < passSlotCount ? core : 0u];
    slot.kind = ShadowPassSlot::Kind::SunShadow;
    slot.pView = &view;
    slot.isEntry = 0;
    slot.pQueues = pQueues;
    slot.range = kWholeQueue;
    WritePassSystemTextureTable(&view, kSystemTextureMode);
    if (shadow.target.pDepthArray == nullptr)
        AllocateSunShadowTarget(&shadow.target, pHolder, shadow.GetClampedCascadeCount(), shadow.mipLevels);
    shadow.DrawCascades(pHolder);

    view.SetTexture(depthSlot, shadow.target.pSampledView);
    if (depthSlot == kDepthTexture2DSlot || (view.viewFlags & RmViewRecord::ViewFlag_KeepTextures) != 0) return;
    if ((shadow.target.secondTextureBound & 1u) != 0) {
        view.SetTexture(kSecondTextureSlot, &shadow.target.halfDepthView);
        if (shadow.target.thirdTextureBound != 1) return;
    } else if ((shadow.target.thirdTextureBound & 1u) == 0) {
        return;
    }
    view.SetTexture(kThirdTextureSlot, &shadow.target.quarterDepthView);
}

}  // namespace gsys
