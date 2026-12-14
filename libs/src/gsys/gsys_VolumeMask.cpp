#include "gsys/gsys_VolumeMask.h"
#include "nn/util/util_MinMax.h"

#include "agl/agl_DrawRecord.h"
#include "agl/agl_RecordTexture.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_GameScene.h"
#include "gsys/gsys_Env.h"

namespace gsys {

namespace {

/// The camera of a view (its first part)
struct Camera {
    u8 reserved000[0x108] = {};
    nn::util::MatrixRowMajor4x3f viewMatrix{};     // +0x108
    u8 reserved138[0x1a8 - 0x138] = {};
    nn::util::MatrixRowMajor4x4f projection{};     // +0x1a8
    u8 reserved1e8[0x228 - 0x1e8] = {};
    f32 nearDistance = 0.0f;                       // +0x228
    f32 farDistance = 0.0f;                        // +0x22c
};
static_assert(NN_OFFSETOF(Camera, viewMatrix) == 0x108);
static_assert(NN_OFFSETOF(Camera, projection) == 0x1a8);
static_assert(NN_OFFSETOF(Camera, nearDistance) == 0x228);

void SetShadow(VolumeMaskView& mask, SunShadow& shadow) {
    const s32 used = shadow.cascadeCount;
    SunShadowTarget& target = shadow.target;
    mask.cascadeCount = used;
    mask.pShadowTexture = static_cast<const agl::TextureSamplerData*>(target.pSampledView);
    if ((target.thirdTextureBound & 1) != 0) {
        mask.cascadeCount = nn::util::Max(target.cascadeCountThird, used);
        mask.pShadowTexture = &target.quarterDepthView;
    } else if (target.secondTextureBound == 1) {
        mask.cascadeCount = nn::util::Max(target.cascadeCountCopy, used);
        mask.pShadowTexture = &target.halfDepthView;
    }
    for (s32 i = 0; i < VolumeMaskView::MaxCascades; ++i) {
        mask.distances[i] = i < used && i < mask.cascadeCount ? shadow.pCascadeNear[i] : 0.0f;
        if (i < used) mask.matrices[i] = shadow.GetRecord(i).texMatrix;
    }
}

const agl::TextureSamplerData& GetDepth(const RenderPassConfigEntry& entry) {
    if ((entry.flags8 & RenderPassConfigEntry::Flag8_QuarterDepth) != 0) return entry.depthBuffer.quarterLinearDepth;
    if ((entry.flags8 & RenderPassConfigEntry::Flag8_ReducedDepth) != 0) return entry.depthBuffer.reducedLinearDepth;
    return entry.depthBuffer.linearDepth;
}

}  // namespace

void DrawVolumeMask(const ViewItemRenderer& items, agl::DrawHolder& holder, RmViewRecord& view, RenderPassConfig& config,
                    SunShadowModule& shadows) {
    VolumeMask* pObject = items.pObject90;
    if (pObject == nullptr || items.pOptions->object90Free != 1 || pObject->isOn != 1) return;
    const u32 slot = view.viewSlot;
    RenderPassConfigEntry& entry = config.GetEntry(slot);
    VolumeMaskView& mask = pObject->GetView(slot);
    const agl::RenderTarget& target = *entry.targetBuffer.GetRenderTargetColor(0);
    mask.width = target.GetWidth();
    mask.height = target.GetHeight();
    const Camera& camera = *reinterpret_cast<const Camera* const&>(view.pCameras);
    SetVolumeMaskCamera(camera.nearDistance, camera.farDistance, pObject, slot, &camera.projection, &camera.viewMatrix);
    SetShadow(mask, shadows.pShadows[slot < shadows.shadowCount ? slot : 0u]);
    DrawVolumeMaskModels(pObject, holder, slot);
    pObject->Draw(holder, slot, GetDepth(entry));
}

void VolumeMask::Draw(agl::DrawHolder& holder, u32 viewSlot, const agl::TextureSamplerData& depth) {
    if (isOn != 1 || GetView(viewSlot).isOn != 1) return;
    AllocateTextures(holder, viewSlot);
    CopyDepth(holder, viewSlot, depth);
    ReduceDepth(holder, viewSlot);
    for (s32 i = 0; i < layerCount; ++i) {
        if (pLayers[i].isOn != 1) continue;
        if (raymarches == 1) {
            RaymarchLayer(holder, viewSlot, static_cast<u32>(i));
        } else {
            DrawLayer(holder, viewSlot, static_cast<u32>(i));
        }
        ResolveLayer(holder, viewSlot, static_cast<u32>(i));
    }
    // (the engine then formats each drawn layer's debug names, "%d : mask", "%d : raw" and "%d : depth", into a
    // buffer it drops)
    if ((isOn & 1) != 0 && GetView(viewSlot).isOn == 1 && (keepsTextures & 1) != 0) return;
    FreeTextures(viewSlot);
}

void VolumeMask::AllocateTextures(agl::DrawHolder& holder, u32 viewSlot) {
    VolumeMaskView& view = GetView(viewSlot);
    for (agl::GPUMemAddress& zcull : view.levelZcull) zcull = agl::GPUMemAddress();
    for (s32 i = 0; i < layerCount; ++i) {
        const VolumeMaskLayer& layer = pLayers[i];
        if (layer.isOn != 1) continue;
        const u32 index = static_cast<u32>(i);
        agl::DynamicTextureDesc desc;
        desc.pName = "volume mask - layer";
        desc.format = static_cast<agl::TextureFormat>(layerFormat);
        desc.width = nn::util::Max<u32>(view.width >> layer.level, 1);
        desc.height = nn::util::Max<u32>(view.height >> layer.level, 1);
        agl::DynamicTexture*& pTexture = view.GetLayerTexture(index);
        agl::record::FreeTexture(pTexture);
        pTexture = &agl::record::AllocateTexture(holder, desc, engine::TexturePlace::VolumeMaskLayer);
        view.GetLayerSampler(index).Show(*view.GetLayerTexture(index));

        agl::DynamicTexture*& pDepth = view.pLevelDepths[layer.level];
        if (pDepth != nullptr) continue;
        agl::GPUMemAddress& zcull = view.levelZcull[layer.level];
        desc.pName = "volume mask - depth";
        desc.format = agl::TextureFormat::D32_Float;
        desc.pExtra = raymarches != 0 ? nullptr : &zcull;
        pDepth = &agl::record::AllocateTexture(holder, desc, engine::TexturePlace::VolumeMaskDepth);
        if (raymarches == 1) {
            zcull.offset = 0;
            zcull.pPool = nullptr;
            zcull.pBlock = nullptr;
        }
    }
    if (shadowLevel == 0) return;

    const agl::TextureSamplerData& shadow = *view.pShadowTexture;
    agl::DynamicTextureDesc desc;
    desc.pName = "volume mask - shadow";
    desc.format = agl::TextureFormat::D32_Float;
    desc.type = view.cascadeCount != 0 ? agl::DynamicTextureShape::Type_2dArray : agl::DynamicTextureShape::Type_2d;
    desc.width = shadow.shape.GetLevelWidth(shadowLevel);
    desc.height = shadow.shape.GetLevelHeight(shadowLevel);
    desc.depth = static_cast<u32>(view.cascadeCount);
    agl::record::FreeTexture(view.pShadowCopy);
    view.pShadowCopy = &agl::record::AllocateTexture(holder, desc, engine::TexturePlace::VolumeMaskShadow);
    view.shadowSampler.Show(*view.pShadowCopy);
    view.shadowSampler.SetCompare(shadow.desc.compareFunc);
}

void VolumeMask::FreeTextures(u32 viewSlot) {
    VolumeMaskView& view = GetView(viewSlot);
    for (s32 i = 0; i < layerCount; ++i) {
        agl::record::FreeTexture(view.GetLayerTexture(static_cast<u32>(i)));
        const u8 level = pLayers[i].level;
        agl::record::FreeTexture(view.pLevelDepths[level]);
        agl::GPUMemAddress& zcull = view.levelZcull[pLayers[i].level];
        zcull.offset = 0;
        zcull.pPool = nullptr;
        zcull.pBlock = nullptr;
    }
    agl::record::FreeTexture(view.pShadowCopy);
}

}  // namespace gsys
