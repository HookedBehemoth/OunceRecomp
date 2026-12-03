#include "gsys/gsys_VolumeMask.h"

#include <algorithm>

#include "agl/agl_DrawRecord.h"
#include "agl/agl_RecordTexture.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_Env.h"

namespace gsys {

namespace {

constexpr s32 kMaxCascades = 4;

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

/// A view's record of the mask (its first part)
struct MaskView {
    u8 reserved000[0x2c] = {};
    u32 width = 0;                                  // +0x02c
    u32 height = 0;                                 // +0x030
    u8 reserved034[0xb0 - 0x34] = {};
    void* pShadowTexture = nullptr;                 // +0x0b0
    nn::util::MatrixRowMajor4x4f matrices[kMaxCascades]{};   // +0x0b8
    f32 distances[kMaxCascades] = {};               // +0x1b8
    s32 cascadeCount = 0;                           // +0x1c8
    u8 reserved1cc[0x790 - 0x1cc] = {};
};
static_assert(NN_OFFSETOF(MaskView, width) == 0x2c);
static_assert(NN_OFFSETOF(MaskView, pShadowTexture) == 0xb0);
static_assert(NN_OFFSETOF(MaskView, matrices) == 0xb8);
static_assert(NN_OFFSETOF(MaskView, distances) == 0x1b8);
static_assert(NN_OFFSETOF(MaskView, cascadeCount) == 0x1c8);
static_assert(sizeof(MaskView) == 0x790);

/// The mask's object (its first part)
struct Mask {
    u8 reserved000[0x220] = {};
    u32 viewCount = 0;            // +0x220
    u8 reserved224[4] = {};
    MaskView* pViews = nullptr;   // +0x228

    MaskView& GetView(u32 view) const { return pViews[view < viewCount ? view : 0u]; }
};
static_assert(NN_OFFSETOF(Mask, pViews) == 0x228);

void SetShadow(MaskView& mask, SunShadow& shadow) {
    const s32 used = shadow.cascadeCount;
    SunShadowTarget& target = shadow.target;
    mask.cascadeCount = used;
    mask.pShadowTexture = target.pSampledView;
    if ((target.thirdTextureBound & 1) != 0) {
        mask.cascadeCount = std::max(target.cascadeCountThird, used);
        mask.pShadowTexture = target.thirdTexture;
    } else if (target.secondTextureBound == 1) {
        mask.cascadeCount = std::max(target.cascadeCountCopy, used);
        mask.pShadowTexture = target.secondTexture;
    }
    for (s32 i = 0; i < kMaxCascades; ++i) {
        mask.distances[i] = i < used && i < mask.cascadeCount ? shadow.pCascadeNear[i] : 0.0f;
        if (i < used) mask.matrices[i] = shadow.GetRecord(i).texMatrix;
    }
}

void* GetDepth(RenderPassConfigEntry& entry) {
    if ((entry.flags8 & RenderPassConfigEntry::Flag8_QuarterDepth) != 0) return entry.depthBuffer.quarterLinearDepth;
    if ((entry.flags8 & RenderPassConfigEntry::Flag8_ReducedDepth) != 0) return entry.depthBuffer.reducedLinearDepth;
    return entry.depthBuffer.linearDepth;
}

}  // namespace

void DrawVolumeMask(const ViewItemRenderer& items, agl::DrawHolder& holder, RmViewRecord& view, RenderPassConfig& config,
                    SunShadowModule& shadows) {
    ViewItemObject90* pObject = items.pObject90;
    if (pObject == nullptr || items.pOptions->object90Free != 1 || pObject->isOn != 1) return;
    const u32 slot = view.viewSlot;
    RenderPassConfigEntry& entry = config.GetEntry(slot);
    MaskView& mask = reinterpret_cast<Mask&>(*pObject).GetView(slot);
    auto& target = reinterpret_cast<agl::RenderTarget&>(const_cast<RenderChannelObject&>(*entry.channels[0]));
    mask.width = agl::record::GetShown(target).GetWidth();
    mask.height = agl::record::GetShown(target).GetHeight();
    const Camera& camera = *reinterpret_cast<const Camera* const&>(reinterpret_cast<const agl::record::ViewTargets&>(view).pOptions);
    const engine::Calls& calls = engine::GetCalls();
    calls.volume_mask_camera_set(camera.nearDistance, camera.farDistance, pObject, slot, &camera.projection, &camera.viewMatrix);
    SetShadow(mask, shadows.pShadows[slot < shadows.shadowCount ? slot : 0u]);
    calls.volume_mask_models_draw(pObject, &holder, slot);
    calls.volume_mask_draw(pObject, &holder, slot, GetDepth(entry));
}

}  // namespace gsys
