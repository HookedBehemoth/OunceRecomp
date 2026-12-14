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
    mask.pShadowTexture = target.pSampledView;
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
        if (drawsCascades == 1) {
            DrawLayerCascades(holder, viewSlot, static_cast<u32>(i));
        } else {
            DrawLayerMarch(holder, viewSlot, static_cast<u32>(i));
        }
        ResolveLayer(holder, viewSlot, static_cast<u32>(i));
    }
    // (the engine then formats each drawn layer's debug names, "%d : mask", "%d : raw" and "%d : depth", into a
    // buffer it drops)
    if ((isOn & 1) != 0 && GetView(viewSlot).isOn == 1 && (keepsTextures & 1) != 0) return;
    FreeTextures(viewSlot);
}

}  // namespace gsys
