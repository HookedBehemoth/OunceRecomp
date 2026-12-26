// What the shadow module sets of a view before it is drawn: the cascades' and the static depth shadow's camera views, the
// projection shadows' textures

#include "gsys/gsys_DrawList.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_ModelUnit.h"
#include "gsys/gsys_ModelViews.h"
#include "gsys/gsys_RenderQueue.h"
#include "gsys/gsys_ShadowPrepass.h"
#include "gsys/gsys_ShapeCull.h"
#include "gsys/gsys_SunShadow.h"
#include "gsys/gsys_View.h"
#include "nn/util/util_Math.h"

namespace gsys {

namespace {

/// The slot of cascade k for the view: view + stride * k, or slot 0 past the count or when the stride is at most
/// the view
s64 GetCascadeSlot(u32 view, s32 stride, u32 count, u32 k) {
    if (k >= count || static_cast<u32>(stride) <= view) return 0;
    return static_cast<s64>(view) + static_cast<s32>(static_cast<u32>(stride) * k);
}

bool HasNaN(const nn::util::MatrixRowMajor4x4f& m) {
    for (const auto& row : m.m)
        for (const f32 x : row)
            if (nn::util::math::isnan(x)) return true;
    return false;
}

}  // namespace

void SunShadowModule::BindCascadeCameras(RmViewRecord& element) {
    const DepthShadowParam& param = *pParam;
    if (param.createDepthShadow != 1 || param.depthShadow != 1 || (param.maskedLightShadowOnly & 1) != 0) return;
    const u32 view = element.viewSlot;
    if ((viewEnable & (1u << (view & 31))) == 0) return;

    SunShadow& shadow = pShadows[view < shadowCount ? view : 0];
    shadow.FitCascades();
    const s32 count = shadow.cascadeCount;
    for (s32 k = 0; k < count; ++k) {
        sead::DirectCamera& camera = pCameras[GetCascadeSlot(view, cameraStride, cameraCount, static_cast<u32>(k))];
        camera.setByMatrix(shadow.GetRecord(k).planesView);
        camera.updateDirectMatrix();

        sead::DirectProjection& projection =
            pProjections[GetCascadeSlot(view, projectionStride, projectionCount, static_cast<u32>(k))];
        const ShadowCascadeRecord& record = shadow.GetRecord(k);
        if (!HasNaN(record.planesProj)) projection.SetDirectMatrix(record.planesProj, sead::DeviceRotation::kNone);

        SetCameraView(element, kCascadeCameraViewBase + static_cast<u32>(k), camera.getViewMatrix(),
                      sead::ProjectionRoot::Of(projection), camera.getViewMatrix(), &NoCameraViewUserData);
    }
}

void SunShadowModule::MeasureStaticCasters(const RmViewRecord& view) {
    constexpr u32 kStaticShadowMask = 1u << 4;
    staticShadowBox.SetUndef();
    const RenderQueue& queue = view.pQueues[ShapeQueue::kShadow];
    for (s32 i = 0; i < queue.recordCount; ++i) {
        const ShapeListRecord& record = *queue.ppRecords[i];
        if ((record.mask & kStaticShadowMask) == 0) continue;
        const ShapeListItem& item = *record.pItem;
        const auto extendBySphere = [this](const f32* pSphere) {
            staticShadowBox.Extend({pSphere[0] - pSphere[3], pSphere[1] - pSphere[3], pSphere[2] - pSphere[3]});
            staticShadowBox.Extend({pSphere[3] + pSphere[0], pSphere[3] + pSphere[1], pSphere[3] + pSphere[2]});
        };
        if (const ModelInstanceSet* pInstances = item.pModel->pInstanceSet) {
            for (s32 k = 0; k < pInstances->count; ++k) extendBySphere(pInstances->ppInstances[k]->pWorldSphere);
            continue;
        }
        const s32 partCount = item.GetPartCount(0);
        if (partCount > 1) {
            sead::BoundBox3f part;
            part.SetUndef();
            for (s32 k = 0; k < partCount; ++k) {
                if (!item.GetPartBox(0, k, &part.min.x)) continue;
                staticShadowBox.Extend(part.min);
                staticShadowBox.Extend(part.max);
            }
        } else {
            f32 sphere[4];
            ShapeItemSphere(item, sphere);
            extendBySphere(sphere);
        }
    }
}

void SunShadowModule::BindStaticShadow(RmViewRecord& view) {
    if ((view.flags54dc & RmViewRecord::Flag54dc_StaticDepthShadow) == 0) return;
    if (!NN_UTIL_HAS_ANY(flags, SunShadowModuleFlag::StaticDepthShadow) || pParam->staticDepthShadow != 1) return;
    if (NN_UTIL_HAS_ANY(flags, SunShadowModuleFlag::StaticShadowEachFrame)) staticShadowFlags |= 1;
    if ((staticShadowFlags & 3) == 0) return;

    if (pStaticLightSource != nullptr) {
        const auto& light = *reinterpret_cast<const SunLight*>(pStaticLightSource);
        staticShadowDraw.direction = light.pDirections[view.viewSlot < light.directionCount ? view.viewSlot : 0];
    }
    if (NN_UTIL_HAS_ANY(flags, SunShadowModuleFlag::StaticShadowOfCasters)) MeasureStaticCasters(view);
    if (staticShadowBox.IsUndef()) return;
    staticShadowDraw.box = staticShadowBox;
    staticShadowDraw.FitToBox();
    SetCameraView(view, StaticShadowCameraView, staticShadowDraw.camera.view,
                  sead::ProjectionRoot::Of(staticShadowDraw.projection), staticShadowDraw.camera.view,
                  &NoCameraViewUserData);
}

void SunShadowModule::BindProjectionTextures(RmViewRecord& view) const {
    constexpr s32 kFirstProjectionShadowSlot = 7;
    const s32 count = projectionShadowCount;
    for (s32 i = 0; i < count; ++i) {
        const u32 texture = static_cast<u32>(i) < ProjectionShadowTextures::Count ? static_cast<u32>(i) : 0;
        if (pProjectionShadows[i].pProjector == nullptr || pProjectionTextures->pTextures[texture] == nullptr) continue;
        view.SetTexture(kFirstProjectionShadowSlot + i, &pProjectionShadows[i].sampler);
    }
}

void SunShadowModule::BindViewSlots(RmViewRecord& view) {
    BindCascadeCameras(view);
    BindStaticShadow(view);
    BindProjectionTextures(view);
    if (pParam->shadowPrePass == 1 && pLightReceiver != nullptr && (pLightReceiver->flags & 1) != 0) {
        static_cast<scene::ReceiverWithMode*>(pLightReceiver)->BindView(view.viewSlot, view.pCameras[0].frustum);
    }
}

}  // namespace gsys
