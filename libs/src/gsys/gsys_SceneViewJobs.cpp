#include <algorithm>

#include "gsys/gsys_DofSettings.h"
#include "gsys/gsys_LocalShadow.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_SceneJobs.h"
#include "gsys/gsys_ScreenSpaceShadow.h"
#include "gsys/gsys_Ssao.h"
#include "gsys/gsys_ViewSteps.h"
#include "gsys/gsys_Water.h"
#include "gsys/gsys_WorldEnv.h"

namespace gsys {

void EnvC20::WriteValues(RmItemC20Values* pValues) const {
    constexpr f32 kOff = 0.001f;
    constexpr f32 kFar = 1000.0f;
    RmItemC20Values values;
    if ((flags & Flag_On) != 0) {
        values.unk00 = unk28;
        if ((flags & Flag_Unk5) != 0) values.unk04 = (flags & Flag_Unk7) != 0 ? 2.0f : 1.0f;
        values.unk08 = unk2c;
        values.unk0c = unk30;
        values.unk10 = (flags & (Flag_Unk10 | Flag_Unk12)) != 0 ? 0.0f : 1.0f;
        values.unk14 = (flags & (Flag_Unk9 | Flag_Unk12)) != 0 ? 0.0f : 1.0f;
        values.unk18 = (flags & (Flag_Unk12 | Flag_Unk14)) != 0 ? kOff : unk38;
        values.unk20 = (flags & (Flag_Unk11 | Flag_Unk12 | Flag_Unk13)) != 0 ? kFar : unk34;
        values.invUnk20 = 1.0f / values.unk20;
        values.unk2c = (flags & Flag_Unk1) != 0 && (flags & Flag_Unk4) != 0 ? unk40 : 0.0f;
        const bool hasUnk2 = (flags & Flag_Unk2) != 0;
        const bool hasUnk3 = (flags & Flag_Unk3) != 0;
        values.unk38 = hasUnk2 && !hasUnk3 ? unk3c : kOff;
        values.unk3c = hasUnk2 && hasUnk3 ? unk3c : kOff;
    }
    *pValues = values;
}

namespace {

// A view's jobs of the main scene
enum ViewJob : u32 {
    ViewJob_Requests = 0,
    ViewJob_Af8 = 1,
    ViewJob_CameraUnk2e8 = 2,
    ViewJob_PostScales = 3,
    ViewJob_SunOcclusion = 5,
    ViewJob_DepthOfField = 6,
    ViewJob_SystemTextures = 7,
    ViewJob_Cascades = 8,
    ViewJob_WaterVolumes = 9,
    ViewJob_ItemCamera = 11,
    ViewJob_LightBlocks = 12,
    ViewJob_ScreenSpaceShadow = 13,
    ViewJob_GpuCullCamera = 14,
    ViewJob_ShadowBoxes = 15,
    ViewJob_Ssao = 16,
    ViewJob_LocalShadowCasters = 17,
    ViewJob_LocalShadowLightsFirst = 18,   // five jobs share the lights
    ViewJob_LocalShadowLightsLast = 22,
    ViewJob_C20 = 23,
};
constexpr s32 kLocalShadowLightJobs = 5;

// The second scene's
enum SecondViewJob : u32 {
    SecondViewJob_LightBlocks = 0,
    SecondViewJob_LocalShadowLights = 1,
};

constexpr u64 kRenderFlagNoUnk2e8 = 1ull << 17;

RmItem& GetItem(RmScene& scene, u32 viewIndex) { return scene.pItems[viewIndex < scene.itemCount ? viewIndex : 0]; }

/// How much larger a 1920 x 1080 picture is than the view's target, in the direction where it is more
f32 CalcViewScale(const RenderPipeline& pipeline, u32 viewIndex) {
    const f32* pRect = pipeline.pPassConfig->GetEntry(viewIndex).scissor;
    const f32 scaleX = 1920.0f / (pRect[2] - pRect[0]);
    const f32 scaleY = 1080.0f / (pRect[3] - pRect[1]);
    return std::max(scaleX, scaleY);
}

/// Moves the value by the step towards the target; true: it is there
bool ChaseValue(f32* pValue, f32 target, f32 step) {
    const f32 value = *pValue;
    if (value < target) {
        const f32 next = value + step;
        if (next < target && next >= value) {
            *pValue = next;
            return false;
        }
        *pValue = target;
    } else if (value > target) {
        const f32 next = value - step;
        if (next > target && next <= value) {
            *pValue = next;
            return false;
        }
        *pValue = target;
    }
    return true;
}

/// The angle the depth of field is made with: a fixed one, the camera's, or on the way from that to this
f32 UpdateDofFovy(RmScene& scene, const RenderPipeline& pipeline, f32 cameraFovy) {
    constexpr f32 kDefaultFovy = 0.87266463f;   // 50 degrees
    constexpr f32 kBlendFrames = 60.0f;
    if ((scene.defaultDofFovy & 1) != 0) return kDefaultFovy;
    if (scene.blendsDofFovy != 1) return cameraFovy;
    if (ChaseValue(&scene.dofFovyBlend, 1.0f, pipeline.clockStep * (1.0f / kBlendFrames))) scene.blendsDofFovy = 0;
    return kDefaultFovy + scene.dofFovyBlend * (cameraFovy - kDefaultFovy);
}

/// The cascades' next record
void WriteCascadeRecord(RmCascadeRecord& cascades) {
    cascades.recordIndex = static_cast<u8>(1 - cascades.recordIndex);
    cascades.records[cascades.recordIndex].mode = cascades.unk737c & 3;
    cascades.records[cascades.recordIndex].value = cascades.unk7378;
}

/// The frame's shadow boxes, as many as the view has room for
void CopyShadowBoxes(RmShadowBoxList& list, u32 viewIndex) {
    RmShadowBoxList::View& view = list.pViews[viewIndex < list.viewCount ? viewIndex : 0];
    view.boxCount = 0;
    for (s32 i = 0; i < list.boxCount; ++i) {
        if (view.boxCount < view.boxCapacity) view.ppBoxes[view.boxCount++] = list.ppBoxes[i];
    }
}

void SetLightBlocks(RmViewRecord& view, EnvBa0& lights) {
    view.pBlocks538[0] = &lights.elementBlock;
    view.smallBlock.pBoundingData = &lights.boundsBlock;
}

void RunMainViewJob(RmScene& scene, RenderPipeline& pipeline, RmViewRecord& view, u32 job) {
    const u32 viewIndex = view.viewSlot;
    RenderViewCamera& camera = view.pCameras[0];
    switch (job) {
    case ViewJob_Requests:
        for (ViewRequestSet* pSet : scene.pC40->pSets) pSet->UpdateView(camera.viewMatrix, camera.frustum.projection, viewIndex);
        break;
    case ViewJob_Af8:
        scene.pAf8->UpdateView(viewIndex, camera.frustum);
        break;
    case ViewJob_CameraUnk2e8: {
        const u32 value = (scene.renderFlags & kRenderFlagNoUnk2e8) != 0 ? 0 : static_cast<u32>(scene.cameraUnk2e8 * 3);
        for (u32 i = 0; i < 3; ++i) view.GetCamera(i).unk2e8 = value;
        break;
    }
    case ViewJob_PostScales:
        if (EnvPost1a48* pPost = pipeline.viewHelper.pPost60) {
            EnvPost1a48::View& postView = pPost->pViews[viewIndex < pPost->viewCount ? viewIndex : 0];
            const f32 scale = CalcViewScale(pipeline, viewIndex);
            postView.scaleX = scale;
            postView.scaleY = scale;
        }
        break;
    case ViewJob_SunOcclusion:
        scene.pSunOcclusion->UpdateView(viewIndex, camera.frustum, scene.pSkySource->sunDirection);
        break;
    case ViewJob_DepthOfField:
        if (EnvA58* pPost = pipeline.viewHelper.pPost70) {
            const f32 scale = CalcViewScale(pipeline, viewIndex);
            pPost->viewScaleX = scale;
            pPost->viewScaleY = scale;
        }
        scene.pDofSettings->UpdateView(viewIndex, UpdateDofFovy(scene, pipeline, camera.frustum.fovy));
        break;
    case ViewJob_SystemTextures:
        WriteViewSystemSlotsEnv(*scene.pSlotSource, scene, pipeline.pProbes, view, *scene.pWaterSurface, GetSystemTextures());
        break;
    case ViewJob_Cascades: {
        RmCascadeOwner& cascades = *scene.pCascades;
        WriteCascadeRecord(cascades.pRecords[viewIndex < cascades.count ? viewIndex : 0]);
        break;
    }
    case ViewJob_WaterVolumes:
        BuildWaterVolumeViewList(*scene.pWaterVolumes, viewIndex, camera.frustum);
        break;
    case ViewJob_ItemCamera:
        GetItem(scene, viewIndex).pCamera->Update(pipeline.pObject3308->frame & 3, camera.viewMatrix, camera.frustum.projection);
        break;
    case ViewJob_LightBlocks:
        SetLightBlocks(view, *scene.pBa0);
        break;
    case ViewJob_ScreenSpaceShadow:
        scene.pScreenSpaceShadow->UpdateView(scene.lights.pMain->direction, camera.frustum);
        break;
    case ViewJob_GpuCullCamera:
        scene.pGpuCullCamera->Update(camera.frustum, agl::GetGraphicsDepthMode());
        break;
    case ViewJob_ShadowBoxes:
        CopyShadowBoxes(*scene.pShadowBoxes, viewIndex);
        break;
    case ViewJob_Ssao:
        if (scene.pSsao != nullptr) scene.pSsao->UpdateView(camera.frustum, viewIndex);
        break;
    case ViewJob_LocalShadowCasters:
        scene.pLocalShadow->UpdateCasterView(view, viewIndex == 0, scene.lights.pUnk38->direction);
        break;
    case ViewJob_C20:
        if (scene.pC20 != nullptr) scene.pC20->WriteValues(&GetItem(scene, viewIndex).c20Values);
        break;
    default:
        if (job >= ViewJob_LocalShadowLightsFirst && job <= ViewJob_LocalShadowLightsLast) {
            scene.pLocalShadow->UpdateLightViews(static_cast<s32>(job - ViewJob_LocalShadowLightsFirst), kLocalShadowLightJobs);
        }
        break;
    }
}

void RunSecondViewJob(RmScene& scene, RmViewRecord& view, u32 job) {
    if (job == SecondViewJob_LightBlocks) SetLightBlocks(view, *scene.pSecondBa0);
    if (job == SecondViewJob_LocalShadowLights) scene.pSecondLocalShadow->UpdateLightViews(0, 1);
}

}  // namespace

bool RunSceneViewJob(RmScene& scene, const ViewJobEvent& event) {
    if (event.stage != 0) return true;
    if (event.listenerId == kMainSceneListener) RunMainViewJob(scene, *event.pPipeline, *event.pView, event.index);
    if (event.listenerId == kSecondSceneListener) RunSecondViewJob(scene, *event.pView, event.index);
    return true;
}

}  // namespace gsys
