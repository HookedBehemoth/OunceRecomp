#include "agl/agl_OcclusionDepth.h"
#include "nn/util/util_MinMax.h"

#include "gsys/gsys_DofSettings.h"
#include "gsys/gsys_LightProbePoints.h"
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
    if (NN_UTIL_HAS_ANY(flags, ItemValueFlag::On)) {
        values.unk00 = unk28;
        if (NN_UTIL_HAS_ANY(flags, ItemValueFlag::Unk5)) values.unk04 = NN_UTIL_HAS_ANY(flags, ItemValueFlag::Unk7) ? 2.0f : 1.0f;
        values.unk08 = unk2c;
        values.unk0c = unk30;
        values.unk10 = NN_UTIL_HAS_ANY(flags, ItemValueFlag::Unk10 | ItemValueFlag::Unk12) ? 0.0f : 1.0f;
        values.unk14 = NN_UTIL_HAS_ANY(flags, ItemValueFlag::Unk9 | ItemValueFlag::Unk12) ? 0.0f : 1.0f;
        values.unk18 = NN_UTIL_HAS_ANY(flags, ItemValueFlag::Unk12 | ItemValueFlag::Unk14) ? kOff : unk38;
        values.unk20 = NN_UTIL_HAS_ANY(flags, ItemValueFlag::Unk11 | ItemValueFlag::Unk12 | ItemValueFlag::Unk13) ? kFar : unk34;
        values.invUnk20 = 1.0f / values.unk20;
        values.unk2c = NN_UTIL_HAS_ANY(flags, ItemValueFlag::Unk1) && NN_UTIL_HAS_ANY(flags, ItemValueFlag::Unk4) ? unk40 : 0.0f;
        const bool hasUnk2 = NN_UTIL_HAS_ANY(flags, ItemValueFlag::Unk2);
        const bool hasUnk3 = NN_UTIL_HAS_ANY(flags, ItemValueFlag::Unk3);
        values.unk38 = hasUnk2 && !hasUnk3 ? unk3c : kOff;
        values.unk3c = hasUnk2 && hasUnk3 ? unk3c : kOff;
    }
    *pValues = values;
}

namespace {

constexpr s32 kLocalShadowLightJobs = 5;

// The second scene's
enum class SecondViewJob : u32 {
    LightBlocks = 0,
    LocalShadowLights = 1,
};

RmItem& GetItem(RmScene& scene, u32 viewIndex) { return scene.pItems[viewIndex < scene.itemCount ? viewIndex : 0]; }

/// How much larger a 1920 x 1080 picture is than the view's target, in the direction where it is more
f32 CalcViewScale(const RenderPipeline& pipeline, u32 viewIndex) {
    const f32* pRect = pipeline.pPassConfig->GetEntry(viewIndex).targetBuffer.GetPhysicalArea();
    const f32 scaleX = 1920.0f / (pRect[2] - pRect[0]);
    const f32 scaleY = 1080.0f / (pRect[3] - pRect[1]);
    return nn::util::Max(scaleX, scaleY);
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
    cascades.records[cascades.recordIndex].fovyChange = cascades.fovyChange;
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

void RunMainViewJob(RmScene& scene, RenderPipeline& pipeline, RmViewRecord& view, ViewJob job) {
    const u32 viewIndex = view.viewSlot;
    RenderViewCamera& camera = view.pCameras[0];
    switch (job) {
    case ViewJob::Requests:
        for (ViewRequestSet* pSet : scene.pC40->pSets) pSet->UpdateView(camera.viewMatrix, camera.frustum.projection, viewIndex);
        break;
    case ViewJob::GridObjects:
        scene.pAf8->UpdateView(viewIndex, camera.frustum);
        break;
    case ViewJob::OccluderThreshold: {
        const s32 threshold = NN_UTIL_HAS_ANY(scene.renderFlags, EnvRenderFlag::NoOccluderThreshold) ? 0
            : scene.occluderThreshold * 3;
        for (u32 i = 0; i < 3; ++i) view.GetCamera(i).occluderIndexThreshold = threshold;
        break;
    }
    case ViewJob::PostScales:
        if (EnvPost1a48* pPost = pipeline.viewHelper.pBloom) {
            EnvPost1a48::View& postView = pPost->pViews[viewIndex < pPost->viewCount ? viewIndex : 0];
            const f32 scale = CalcViewScale(pipeline, viewIndex);
            postView.scaleX = scale;
            postView.scaleY = scale;
        }
        break;
    case ViewJob::SunOcclusion:
        scene.pSunOcclusion->UpdateView(viewIndex, camera.frustum, scene.pSkySource->sunDirection);
        break;
    case ViewJob::DepthOfField:
        if (EnvA58* pPost = pipeline.viewHelper.pDof) {
            const f32 scale = CalcViewScale(pipeline, viewIndex);
            pPost->viewScaleX = scale;
            pPost->viewScaleY = scale;
        }
        scene.pDofSettings->UpdateView(viewIndex, UpdateDofFovy(scene, pipeline, camera.frustum.fovy));
        break;
    case ViewJob::SystemTextures:
        WriteViewSystemSlotsEnv(*scene.pSlotSource, scene, pipeline.pProbes, view, *scene.pWaterSurface, *agl::s_pPrimitiveTextures);
        break;
    case ViewJob::Cascades: {
        RmCascadeOwner& cascades = *scene.pCascades;
        WriteCascadeRecord(cascades.pRecords[viewIndex < cascades.count ? viewIndex : 0]);
        break;
    }
    case ViewJob::WaterVolumes:
        BuildWaterVolumeViewList(*scene.pWaterVolumes, viewIndex, camera.frustum);
        break;
    case ViewJob::ItemCamera:
        GetItem(scene, viewIndex).pCamera->Update(pipeline.pObject3308->frame & 3, camera.viewMatrix, camera.frustum.projection);
        break;
    case ViewJob::LightBlocks:
        SetLightBlocks(view, *scene.pBa0);
        break;
    case ViewJob::ScreenSpaceShadow:
        scene.pScreenSpaceShadow->UpdateView(scene.lights.pMain->direction, camera.frustum);
        break;
    case ViewJob::LightProbeView:
        scene.pLightProbePoints->SetView(camera.frustum, agl::GetGraphicsDepthMode());
        break;
    case ViewJob::ShadowBoxes:
        CopyShadowBoxes(*scene.pShadowBoxes, viewIndex);
        break;
    case ViewJob::Ssao:
        if (scene.pSsao != nullptr) scene.pSsao->UpdateView(camera.frustum, viewIndex);
        break;
    case ViewJob::LocalShadowCasters:
        scene.pLocalShadow->UpdateCasterView(view, viewIndex == 0, scene.lights.pStaticShadow->direction);
        break;
    case ViewJob::ItemValues:
        if (scene.pC20 != nullptr) scene.pC20->WriteValues(&GetItem(scene, viewIndex).c20Values);
        break;
    default:
        if (job >= ViewJob::LocalShadowLightsFirst && job <= ViewJob::LocalShadowLightsLast) {
            const u32 first = nn::util::ToUnderlying(ViewJob::LocalShadowLightsFirst);
            scene.pLocalShadow->UpdateLightViews(static_cast<s32>(nn::util::ToUnderlying(job) - first), kLocalShadowLightJobs);
        }
        break;
    }
}

void RunSecondViewJob(RmScene& scene, RmViewRecord& view, SecondViewJob job) {
    if (job == SecondViewJob::LightBlocks) SetLightBlocks(view, *scene.pSecondBa0);
    if (job == SecondViewJob::LocalShadowLights) scene.pSecondLocalShadow->UpdateLightViews(0, 1);
}

}  // namespace

bool RunSceneViewJob(RmScene& scene, const ViewJobEvent& event) {
    if (event.stage != 0) return true;
    if (event.listenerId == kMainSceneListener) RunMainViewJob(scene, *event.pPipeline, *event.pView, static_cast<ViewJob>(event.index));
    if (event.listenerId == kSecondSceneListener) RunSecondViewJob(scene, *event.pView, static_cast<SecondViewJob>(event.index));
    return true;
}

}  // namespace gsys
