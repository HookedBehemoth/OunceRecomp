#include <algorithm>
#include <cmath>

#include "gsys/gsys_DofSettings.h"
#include "gsys/gsys_EnvLightGather.h"
#include "gsys/gsys_LocalShadow.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_SceneJobs.h"
#include "gsys/gsys_SceneShadingAnalyzer.h"
#include "gsys/gsys_Ssao.h"
#include "gsys/gsys_Water.h"
#include "gsys/gsys_WhiteBalance.h"
#include "gsys/gsys_WorldEnv.h"

namespace gsys {

// ---- The parts' steps ------------------------------------------------------------------------------------------------

void EnvBf8::Update(agl::env::CubeProbeCopy& probe, u8* pIsLastFrame) {
    if (frame == 0 && (probe.flags & agl::env::CubeCopyFlag::kMoves) == 0) probe.UpdateUnitPosition();
    *pIsLastFrame = frame == FrameCount - 1 ? 1 : 0;
    frame = (frame + 1) % FrameCount;
}

void EnvStars::Update(const RenderPipeline& pipeline, f32 frameStep) {
    constexpr u8 kFlag3b14Paused = 1u << 0;
    constexpr u8 kFlag3b18RunsPaused = 1u << 5;
    const bool isPaused = (pipeline.flags3b14 & kFlag3b14Paused) != 0 && (pipeline.flags3b18 & kFlag3b18RunsPaused) == 0;
    phase = std::fmod((isPaused ? 0.0f : frameStep) + phase, 1.0f / speed);
}

void EnvViewBlocks::BeginFrame(RenderPipeline& pipeline) {
    constexpr u32 kProbeUnit = 2;
    mutex.Lock();
    unk4c = 0;
    pQueue->Clear();
    pipeline.ListQueue(*pQueue);
    agl::env::CubeUnitPool& pool = pipeline.pProbes->pool;
    if (pool.unitCount > kProbeUnit) {
        agl::env::CubeUnit& unit = pool.GetUnit(kProbeUnit);
        const bool isBusy = unit.unk198 != 0 || unit.unk190 != 0;
        if ((refresh & 1) != 0 || (unit.flags & agl::env::CubeUnitFlag::kEnabled) == 0 || isBusy) {
            unit.flags &= ~agl::env::CubeUnitFlag::kClearOnCapture;
            pool.LinkRequest(unit);
            refresh = 0;
        }
    }
    mutex.Unlock();
}

void RmShadowBoxList::Update(f32 frameStep) {
    constexpr s32 kMaxFreed = 32;
    RmShadowBox* pFreed[kMaxFreed];
    s32 freedCount = 0;
    boxCount = 0;
    nn::os::LockMutex(&mutex);
    for (s32 i = 0; i < usedCount; ++i) {
        RmShadowBox& box = *ppUsed[i];
        bool isOver = false;
        if (box.state == RmShadowBox::State_FadesOut) {
            isOver = !(box.unk60 <= fadeTime);
            if (!isOver) {
                box.unk64 = std::max(box.unk64 - frameStep / fadeTime, 0.0f);
                box.unk60 += frameStep;
            }
        } else if (box.state == RmShadowBox::State_Once) {
            isOver = box.unk60 > 0.0f;
            if (!isOver) box.unk60 += 1.0f;
        }
        if (isOver) {
            if (freedCount < kMaxFreed) pFreed[freedCount++] = &box;
        } else if (boxCount < boxCapacity) {
            ppBoxes[boxCount++] = &box;
        }
    }
    for (s32 i = 0; i < freedCount; ++i) FreeBox(*pFreed[i]);
    nn::os::UnlockMutex(&mutex);
}

namespace {

// ---- The jobs --------------------------------------------------------------------------------------------------------

enum Stage : u32 {
    Stage_Begin = 0,
    Stage_Lights = 1,
    Stage_Readback = 2,
};

// Stage_Begin's jobs of the main scene
enum BeginJob : s32 {
    BeginJob_ViewValues = 1,
    BeginJob_Actors = 2,
    BeginJob_Probes = 3,
    BeginJob_Bf8 = 4,
    BeginJob_DepthOfField = 5,
    BeginJob_Stars = 6,
    BeginJob_ResolutionRatio = 8,
    BeginJob_WhiteBalance = 10,
    BeginJob_LocalShadow = 11,
    BeginJob_Ssao = 12,
    BeginJob_B08 = 13,
};
// Stage_Readback's
enum ReadbackJob : s32 {
    ReadbackJob_Shading = 2,
    ReadbackJob_LightVisibility = 3,
};
// The second scene's
enum SecondBeginJob : s32 {
    SecondBeginJob_Actors = 1,
    SecondBeginJob_LocalShadow = 2,
};
constexpr s32 kLightsJob = 1;
constexpr s32 kSecondReadbackJob = 0;

constexpr u64 kRenderFlagProbeAtScene = 1ull << 18;

template <typename T>
T& GetRecord(T* pRecords, u32 count, u32 index) {
    return pRecords[index < count ? index : 0];
}

void UpdateViewValues(RmScene& scene, RenderPipeline& pipeline) {
    for (s32 view = 0; view < pipeline.viewCount; ++view) {
        const u32 index = static_cast<u32>(view);
        const RmCascadeRecord& cascades = GetRecord(scene.pCascades->pRecords, scene.pCascades->count, index);
        u8& flags = GetRecord(scene.pBd8->pEntries, scene.pBd8->count, index).pTexture->flags;
        flags = static_cast<u8>((flags & ~1u) | ((cascades.flags7338 & RmCascadeRecord::Flag7338_Unk3) != 0 ? 1u : 0u));
        const f32 base = GetRecord(scene.pB78->pRecords, scene.pB78->recordCount, index).unk00;
        GetRecord(pipeline.pViews, static_cast<u32>(pipeline.viewCount), index).occluder.depthFloor = scene.unkEcc + base;
    }
}

bool IsSame(const nn::util::Float4& a, const nn::util::Float4& b) {
    return a.x == b.x && a.y == b.y && a.z == b.z && a.w == b.w;
}

/// The probe is captured again when the light changed
void TellLightChanges(RmScene& scene) {
    const EnvLightState* pLight = scene.pUnkA20;
    if (pLight == nullptr) return;
    const nn::util::Float4 color = {pLight->color.x, pLight->color.y, pLight->color.z, pLight->colorW};
    const bool isSame = IsSame(scene.knownColor, color) && IsSame(scene.knownUnk150, pLight->unk150) &&
                        scene.knownIntensity == pLight->intensity;
    if (isSame) return;
    scene.knownColor = color;
    scene.knownUnk150 = pLight->unk150;
    scene.knownIntensity = pLight->intensity;
    scene.pViewBlocks->refresh = 1;
}

void UpdateProbes(RmScene& scene, RenderPipeline& pipeline) {
    constexpr u16 kHolderFlags = ViewCameraHolder::Flag_Unk0 | ViewCameraHolder::Flag_Unk1;
    constexpr nn::util::Float3 kDefaultPosition = {0.0f, 1.7f, 0.0f};
    const ViewCameraHolder* pHolder = scene.pItems->pCameraHolder;
    if (pHolder != nullptr && (pHolder->flags88 & kHolderFlags) == kHolderFlags) {
        const bool isAtScene = (scene.renderFlags & kRenderFlagProbeAtScene) != 0;
        const nn::util::Float3 position = isAtScene ? scene.pB78->pRecords->unk1c : kDefaultPosition;
        scene.pCubeProbe->Update({position.x, position.y, position.z});
    }
    TellLightChanges(scene);
    scene.pViewBlocks->BeginFrame(pipeline);
    pipeline.pProbes->SetSystemTexture(SystemTextureSlot::kUnk16, GetSystemTextures().pSlot16);
}

void UpdateStars(RmScene& scene, const RenderPipeline& pipeline, f32 frameStep) {
    const ModelSceneEnvParam* pParam = scene.pEnvParamResource->pParam;
    const f32& scale = agl::utl::GetInheritedValue(pParam, &ModelSceneEnvParam::starScale, &ModelSceneEnvParam::ownStarScale,
                                                   EnvParamTypeId);
    const nn::util::Float4& color = agl::utl::GetInheritedValue(pParam, &ModelSceneEnvParam::starColor,
                                                                &ModelSceneEnvParam::ownStarColor, EnvParamTypeId);
    EnvStars& stars = *scene.pStars;
    if ((stars.flags & EnvStars::Flag_Own) == 0) {
        stars.scale = scale;
        stars.color = color;
    }
    stars.Update(pipeline, frameStep);
}

/// The target's height to 900 lines, at least 1
void UpdateResolutionRatio(RmScene& scene, const RenderPipeline& pipeline) {
    constexpr f32 kBaseHeight = 900.0f;
    const f32* pRect = pipeline.pPassConfig->pEntries[0].scissor;
    const f32 height = pRect[3] - pRect[1];
    const f32 ratio = height > kBaseHeight ? height * (1.0f / kBaseHeight) : 1.0f;
    SetParamLocked(&scene, scene.pParams978, "p_dynamic_resolution_ratio", ratio);
}

void UpdateWhiteBalance(RmScene& scene) {
    scene.pWhiteBalance->Update();
    for (s32 i = 0; i < 3; ++i) {
        const nn::util::Float3& row = scene.pWhiteBalance->rows[i];
        scene.pB98->rows[i] = {row.x, row.y, row.z, 0.0f};
    }
}

void RunBeginJob(RmScene& scene, RenderPipeline& pipeline, s32 job, const SceneJobGlobals& globals) {
    switch (job) {
    case BeginJob_ViewValues:
        UpdateViewValues(scene, pipeline);
        break;
    case BeginJob_Actors:
        scene.pBe8->Update(*scene.pWaterVolumes, *scene.pBa0, globals.actors);
        scene.pBa0->UpdateFrame(*globals.pPlayer->pScene->pBe8, globals.pPlayer->time, globals.actors);
        scene.pWaterVolumes->UpdateFrame(pipeline.clockStep, *scene.pBe8, *scene.pShadowBoxes, *globals.actors.pModels,
                                         *globals.pPhysics);
        scene.pShadowBoxes->Update(pipeline.clockStep);
        break;
    case BeginJob_Probes:
        UpdateProbes(scene, pipeline);
        break;
    case BeginJob_Bf8:
        if (pipeline.clockStep > 0.0f) scene.pBf8->Update(*globals.pGraphics->pScene->pCubeProbe, globals.pIsLastOfEight);
        break;
    case BeginJob_DepthOfField:
        scene.pDofSettings->Update(*globals.pVfxGsys);
        break;
    case BeginJob_Stars:
        UpdateStars(scene, pipeline, globals.pFrameTimer->unk18);
        break;
    case BeginJob_ResolutionRatio:
        UpdateResolutionRatio(scene, pipeline);
        break;
    case BeginJob_WhiteBalance:
        UpdateWhiteBalance(scene);
        break;
    case BeginJob_LocalShadow:
        scene.pLocalShadow->BeginFrame(pipeline, scene.lights.pMain);
        break;
    case BeginJob_Ssao:
        if (scene.pSsao != nullptr) scene.pSsao->UpdateBlur();
        break;
    case BeginJob_B08:
        scene.pB08->count = 0;
        scene.pB08->pQueue->Clear();
        pipeline.ListQueue(*scene.pB08->pQueue);
        break;
    default:
        break;
    }
}

void UpdateShading(RmScene& scene, const RenderPipeline& pipeline, const SceneJobGlobals& globals) {
    const ViewCameraHolder* pHolder = pipeline.pViews->pCameraHolder;
    const u32 flags = pHolder != nullptr ? pHolder->flags88 & 1u : 0;
    SceneShadingAnalyzer& analyzer = *scene.pShadingAnalyzer;
    analyzer.unk37c = scene.unkDe4;
    analyzer.Update(flags, *globals.pPlayer);
    scene.lightDirectionBlend = analyzer.averageC.mean;
}

void RunMainJob(RmScene& scene, RenderPipeline& pipeline, u32 stage, s32 job, const SceneJobGlobals& globals) {
    if (stage == Stage_Begin) RunBeginJob(scene, pipeline, job, globals);
    if (stage == Stage_Lights && job == kLightsJob) scene.pBa0->WriteLights(0, *scene.pLocalShadow);
    if (stage == Stage_Readback) {
        if (job == ReadbackJob_Shading) UpdateShading(scene, pipeline, globals);
        if (job == ReadbackJob_LightVisibility) scene.pLocalShadow->ReadLightVisibility();
    }
}

void RunSecondJob(RmScene& scene, RenderPipeline& pipeline, u32 stage, s32 job, const SceneJobGlobals& globals) {
    if (stage == Stage_Begin) {
        if (job == SecondBeginJob_Actors) {
            scene.pSecondBa0->UpdateFrame(*globals.pPlayer->pScene->pBe8, globals.pPlayer->time, globals.actors);
        }
        if (job == SecondBeginJob_LocalShadow) scene.pSecondLocalShadow->BeginFrame(pipeline, scene.pSecondLight);
    }
    if (stage == Stage_Lights && job == kLightsJob) scene.pSecondBa0->WriteLights(0, *scene.pSecondLocalShadow);
    if (stage == Stage_Readback && job == kSecondReadbackJob) scene.pSecondLocalShadow->ReadLightVisibility();
}

}  // namespace

bool RunSceneFrameJob(RmScene& scene, const FrameJobEvent& event, const SceneJobGlobals& globals) {
    if (event.listenerId == kMainSceneListener) RunMainJob(scene, *event.pPipeline, event.stage, event.index, globals);
    if (event.listenerId == kSecondSceneListener) RunSecondJob(scene, *event.pPipeline, event.stage, event.index, globals);
    return true;
}

}  // namespace gsys
